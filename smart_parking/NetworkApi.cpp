#include "NetworkApi.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <ctype.h>
#include <cstring>
#include <stdio.h>
#include "Config.h"
#include "Logger.h"

namespace {

bool urlEncodeInto(const char* src, char* dst, size_t dstSize) {
  static const char* HEX_DIGITS = "0123456789ABCDEF";
  if (src == nullptr || dst == nullptr || dstSize == 0) {
    return false;
  }

  size_t out = 0;
  for (size_t i = 0; src[i] != '\0'; ++i) {
    const unsigned char c = static_cast<unsigned char>(src[i]);
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      if (out + 1 >= dstSize) {
        return false;
      }
      dst[out++] = static_cast<char>(c);
    } else {
      if (out + 3 >= dstSize) {
        return false;
      }
      dst[out++] = '%';
      dst[out++] = HEX_DIGITS[(c >> 4) & 0x0F];
      dst[out++] = HEX_DIGITS[c & 0x0F];
    }
  }
  dst[out] = '\0';
  return true;
}

const char* mapKnownBackendCode(const char* rawCode) {
  static constexpr const char* KNOWN_CODES[] = {
    "SUCCESS",
    "LICENSE_PLATE_NOT_RECOGNIZED",
    "LICENSE_PLATE_NOT_MATCH",
    "CARD_NOT_FOUND",
    "BODY_NOT_FOUND",
    "CARD_ID_EXISTS",
    "LICENSE_PLATE_EXISTS",
    "INVALID_LICENSE_PLATE",
    "LICENSE_PLATE_NOT_FOUND",
    "INVALID_SPOT_STATE",
    "SERVER_ERROR"
  };

  if (rawCode == nullptr || rawCode[0] == '\0') {
    return "UNKNOWN";
  }
  for (const char* known : KNOWN_CODES) {
    if (strcmp(rawCode, known) == 0) {
      return known;  // Tra ve hang chuoi tinh, khong tro vao JsonDocument cuc bo
    }
  }
  return "UNKNOWN";
}

const char* parseBackendCode(int httpStatus, const String& body) {
  if (httpStatus == 422) {
    return "VALIDATION_ERROR";  // FastAPI tra {"detail": [...]}, khong co truong "code"
  }

  JsonDocument filter;
  filter["code"] = true;

  JsonDocument doc;
  const DeserializationError err =
      deserializeJson(doc, body, DeserializationOption::Filter(filter));
  if (err) {
    LOG_W("HTTP", "Khong parse duoc JSON response (%s): %.80s", err.c_str(), body.c_str());
    return "UNKNOWN";
  }

  return mapKnownBackendCode(doc["code"].as<const char*>());
}

}  // namespace

void initWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  LOG_I("WIFI", "Dang ket noi WiFi '%s'...", WIFI_SSID);
  const uint32_t startMs = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startMs < WIFI_CONNECT_TIMEOUT_MS) {
    delay(200);
  }

  if (WiFi.status() == WL_CONNECTED) {
    LOG_I("WIFI", "Da ket noi WiFi, IP: %s", WiFi.localIP().toString().c_str());
  } else {
    LOG_W("WIFI", "Het thoi gian cho ket noi WiFi, se tu thu lai khi dong bo");
  }
}

bool postBackendServer(GateAction action,
                       const char* cardId,
                       const uint8_t* jpgData,
                       size_t jpgLen,
                       BackendResponse& outResp) {
  outResp = BackendResponse{};  // Reset sach du lieu cu truoc moi lan goi

  if (jpgData == nullptr || jpgLen == 0 || cardId == nullptr || cardId[0] == '\0') {
    LOG_E("HTTP", "Tham so khong hop le cho postBackendServer");
    return false;
  }

  if (WiFi.status() != WL_CONNECTED) {
    LOG_W("HTTP", "Bo qua POST backend vi chua co WiFi");
    return false;
  }

  const char* path = (action == GateAction::In) ? "/sessions/in" : "/sessions/out";

  char encodedCardId[97];  // card_id toi da 32 ky tu -> URL-encode toi da 96 ky tu + '\0'
  if (!urlEncodeInto(cardId, encodedCardId, sizeof(encodedCardId))) {
    LOG_E("HTTP", "card_id qua dai de URL-encode: %.32s", cardId);
    return false;
  }

  char url[192];
  const int urlLen = snprintf(url, sizeof(url), "http://%s:%u%s?card_id=%s",
                              BACKEND_HOST,
                              static_cast<unsigned>(BACKEND_PORT),
                              path,
                              encodedCardId);
  if (urlLen <= 0 || static_cast<size_t>(urlLen) >= sizeof(url)) {
    LOG_E("HTTP", "URL vuot qua kich thuoc buffer");
    return false;
  }

  HTTPClient http;
  http.setConnectTimeout(BACKEND_CONNECT_TIMEOUT_MS);
  http.setTimeout(BACKEND_RESPONSE_TIMEOUT_MS);
  http.setReuse(false);

  if (!http.begin(url)) {
    LOG_E("HTTP", "http.begin that bai cho %s", url);
    return false;
  }

  http.addHeader("Content-Type", "image/jpeg");
  http.addHeader("Connection", "close");

  LOG_I("HTTP", "Bat dau POST %s (%u bytes)", url, static_cast<unsigned>(jpgLen));

  const int status = http.POST(const_cast<uint8_t*>(jpgData), jpgLen);
  outResp.status = status;

  if (status <= 0) {
    http.end();
    LOG_W("HTTP", "POST %s -> loi %d (%s)",
          url, status, HTTPClient::errorToString(status).c_str());
    return false;
  }

  const String body = http.getString();
  http.end();

  outResp.code = parseBackendCode(status, body);

  if (status >= 200 && status < 300) {
    LOG_I("HTTP", "POST %s -> HTTP %d, code=%s (%u bytes)",
          url, outResp.status, outResp.code, static_cast<unsigned>(jpgLen));
  } else {
    LOG_W("HTTP", "POST %s -> HTTP %d, code=%s (%.80s)",
          url, outResp.status, outResp.code, body.c_str());
  }
  return true;
}

bool postSpotState(const char* spotId, int8_t backendState) {
  if (spotId == nullptr || spotId[0] == '\0') {
    return false;
  }
  if (backendState != 0 && backendState != 1) {
    return false;
  }

  const char* action = (backendState == 1) ? "in" : "out";

  if (WiFi.status() != WL_CONNECTED) {
    LOG_W("HTTP", "Bo qua POST /spots/%s/%s vi chua co WiFi", spotId, action);
    return false;
  }

  char url[128];
  snprintf(url, sizeof(url), "http://%s:%u/spots/%s/%s",
           BACKEND_HOST, static_cast<unsigned>(BACKEND_PORT), spotId, action);

  HTTPClient http;
  http.setConnectTimeout(SPOT_HTTP_CONNECT_TIMEOUT_MS);
  http.setTimeout(SPOT_HTTP_TIMEOUT_MS);
  http.setReuse(false);

  if (!http.begin(url)) {
    LOG_E("HTTP", "http.begin that bai cho %s", url);
    return false;
  }

  http.addHeader("Connection", "close");

  const int status = http.POST(static_cast<uint8_t*>(nullptr), 0);
  if (status >= 200 && status < 300) {
    http.end();
    LOG_I("HTTP", "POST %s -> HTTP %d", url, status);
    return true;
  }

  if (status > 0) {
    const String body = http.getString();
    LOG_W("HTTP", "POST %s -> HTTP %d (%.80s)",
          url, status, body.c_str());
  } else {
    LOG_W("HTTP", "POST %s -> loi %d (%s)",
          url, status, HTTPClient::errorToString(status).c_str());
  }
  http.end();
  return false;
}
