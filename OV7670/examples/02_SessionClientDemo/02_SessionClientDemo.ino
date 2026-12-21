// ============================================================================
// 02_SessionClientDemo - Minh hoa ghep OV7670Camera vao client gui POST /sessions/in
//
// Cach dung qua Serial Monitor (115200 baud, Newline):
//   <card_id>  : chup va gui voi card_id moi (vd: CARD001)
//   s          : chup va gui voi card_id hien tai
//   status     : xem trang thai Wi-Fi / Camera / Bo nho
//   init       : khoi tao lai camera
//   help       : in huong dan
// ============================================================================
#include <Arduino.h>
#include <HTTPClient.h>
#include <OV7670Camera.h>
#include <WiFi.h>

const char *WIFI_SSID = "YOUR_WIFI_SSID";
const char *WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

const char *SERVER_HOST = "192.168.1.100";
constexpr uint16_t SERVER_PORT = 8080;
const char *SERVER_PATH = "/sessions/in";

constexpr uint32_t HTTP_CONNECT_TIMEOUT_MS = 5000;
constexpr uint32_t HTTP_RESPONSE_TIMEOUT_MS = 30000;

OV7670Camera camera;
static String g_cardId = "CARD001";
static uint32_t g_sendCount = 0;

static String urlEncode(const String &s) {
  static const char *hex = "0123456789ABCDEF";
  String out;
  out.reserve(s.length() * 3);
  for (size_t i = 0; i < s.length(); ++i) {
    const char c = s[i];
    if (isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += c;
    } else {
      out += '%';
      out += hex[(static_cast<uint8_t>(c) >> 4) & 0x0F];
      out += hex[static_cast<uint8_t>(c) & 0x0F];
    }
  }
  return out;
}

static bool ensureWiFi(uint32_t timeoutMs) {
  if (WiFi.status() == WL_CONNECTED) {
    return true;
  }
  Serial.printf("[WIFI] Connecting to '%s'...\n", WIFI_SSID);
  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  const uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < timeoutMs) {
    delay(200);
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[WIFI] Connection timeout.");
    return false;
  }
  Serial.printf("[WIFI] Connected, IP: %s\n", WiFi.localIP().toString().c_str());
  return true;
}

static bool postImage(const uint8_t *jpg, size_t len, const String &cardId) {
  if (!ensureWiFi(15000)) {
    return false;
  }

  const String url = String("http://") + SERVER_HOST + ":" + SERVER_PORT +
                     SERVER_PATH + "?card_id=" + urlEncode(cardId);
  Serial.printf("[HTTP] POST %s (%u bytes)\n", url.c_str(), static_cast<unsigned>(len));

  HTTPClient http;
  http.setConnectTimeout(HTTP_CONNECT_TIMEOUT_MS);
  http.setTimeout(HTTP_RESPONSE_TIMEOUT_MS);
  http.setReuse(false);
  if (!http.begin(url)) {
    Serial.println("[HTTP] http.begin() failed.");
    return false;
  }

  http.addHeader("Content-Type", "image/jpeg");
  http.addHeader("Connection", "close");

  const int status = http.POST(const_cast<uint8_t *>(jpg), len);
  if (status < 0) {
    Serial.printf("[HTTP] POST error: %d (%s)\n", status, HTTPClient::errorToString(status).c_str());
    http.end();
    return false;
  }

  const String body = http.getString();
  Serial.printf("[HTTP] Response %d: %s\n", status, body.c_str());
  http.end();
  return status == 200;
}

static void captureAndSend(const String &cardId) {
  ++g_sendCount;
  Serial.printf("\n[RUN] #%lu | card_id=%s\n", static_cast<unsigned long>(g_sendCount), cardId.c_str());

  if (!camera.isReady()) {
    const OV7670Error reErr = camera.reinit(3, 300);
    if (reErr != OV7670Error::Ok) {
      Serial.printf("[RUN] Camera unavailable: %s\n", ov7670ErrorToString(reErr));
      return;
    }
  }

  OV7670Image jpg;
  OV7670CaptureOptions opts;
  opts.denoiseFrames = 1;  // Fast single-frame capture for gate entrance

  const OV7670Error capErr = camera.captureJpeg(jpg, opts);
  if (capErr != OV7670Error::Ok) {
    Serial.printf("[RUN] Capture failed: %s\n", ov7670ErrorToString(capErr));
    return;
  }

  Serial.printf("[CAP] %ux%u JPEG, %u bytes (cap %lums, enc %lums)\n",
                jpg.width, jpg.height, static_cast<unsigned>(jpg.len),
                static_cast<unsigned long>(jpg.meta.captureMs),
                static_cast<unsigned long>(jpg.meta.encodeMs));

  const bool ok = postImage(jpg.data, jpg.len, cardId);
  Serial.printf("[RUN] %s | Free PSRAM: %u bytes\n",
                ok ? "SUCCESS" : "FAILED",
                static_cast<unsigned>(ESP.getFreePsram()));
  // jpg destructor frees PSRAM buffer automatically on return
}

static void printStatus() {
  const OV7670Status st = camera.getStatus();
  Serial.printf("[STAT] WiFi=%s (%s) | Camera=%s (%s) | Captures=%lu | FreePSRAM=%u\n",
                WiFi.status() == WL_CONNECTED ? "OK" : "DOWN",
                WiFi.localIP().toString().c_str(),
                st.ready ? "READY" : ov7670ErrorToString(st.lastError),
                ov7670FrameSizeName(st.frameSize),
                static_cast<unsigned long>(st.captureCount),
                static_cast<unsigned>(ESP.getFreePsram()));
}

static void printHelp() {
  Serial.println("Commands: <card_id> | s (capture & send) | status | init | help");
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== OV7670Camera 02_SessionClientDemo ===");

  OV7670Config cfg;
  cfg.pins = OV7670PinConfig::esp32s3Default();
  cfg.frameSize = FRAMESIZE_VGA;
  cfg.pixelFormat = PIXFORMAT_YUV422;
  cfg.jpegQuality = 90;
  cfg.logStream = &Serial;
  cfg.logLevel = OV7670LogLevel::Info;

  if (camera.begin(cfg) != OV7670Error::Ok) {
    camera.reinit(2, 300);
  }

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  ensureWiFi(15000);
  printHelp();
}

void loop() {
  static String line;
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r') {
      continue;
    }
    if (c != '\n') {
      if (line.length() < 64) {
        line += c;
      }
      continue;
    }
    line.trim();
    if (line.length() > 0) {
      if (line.equalsIgnoreCase("help")) {
        printHelp();
      } else if (line.equalsIgnoreCase("status")) {
        printStatus();
      } else if (line.equalsIgnoreCase("init")) {
        Serial.printf("Reinit: %s\n", ov7670ErrorToString(camera.reinit(3, 300)));
      } else if (line.equalsIgnoreCase("s")) {
        captureAndSend(g_cardId);
      } else {
        g_cardId = line;
        captureAndSend(g_cardId);
      }
    }
    line = "";
  }
  delay(5);
}
