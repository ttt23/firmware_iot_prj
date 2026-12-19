// ============================================================================
// 03_MultiSpotBackendDemo - Quet tuan tu 3 cam bien HC-SR04 (A1, A2, A3)
//                           va gui PATCH /spots/{id} len backend khi doi trang thai
//
// So do chan an toan tren ESP32-S3 N16R8 (khong trung OV7670 GPIO 4..17 & PSRAM 26..37):
//   - A1: TRIG=GPIO 1,  ECHO=GPIO 2
//   - A2: TRIG=GPIO 38, ECHO=GPIO 39
//   - A3: TRIG=GPIO 40, ECHO=GPIO 41
//
// Lenh qua Serial Monitor (115200 baud, Newline):
//   status  : in trang thai va khoang cach ca 3 vi tri
//   sync    : gui lai trang thai hien tai cua ca 3 vi tri len backend
// ============================================================================
#include <Arduino.h>
#include <HCSR04.h>
#include <HTTPClient.h>
#include <WiFi.h>

const char *WIFI_SSID = "YOUR_WIFI_SSID";
const char *WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

const char *SERVER_HOST = "192.168.1.100";
constexpr uint16_t SERVER_PORT = 5000;

constexpr float SPOT_THRESHOLD_CM = 15.0f;
constexpr float SPOT_HYSTERESIS_CM = 1.5f;
constexpr float MAX_DISTANCE_CM = 100.0f;

struct SpotPinMap {
  const char *id;
  int trigPin;
  int echoPin;
};

constexpr SpotPinMap SPOT_MAPS[] = {
    {"A1", 1, 2},
    {"A2", 38, 39},
    {"A3", 40, 41},
};
constexpr size_t NUM_SPOTS = sizeof(SPOT_MAPS) / sizeof(SPOT_MAPS[0]);

HCSR04Spot g_spots[NUM_SPOTS];
HCSR04SpotManager g_manager(60);  // Quet cach nhau 60 ms de tranh giao thoa song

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
    Serial.println("[WIFI] Connection failed.");
    return false;
  }
  Serial.printf("[WIFI] Connected, IP: %s\n", WiFi.localIP().toString().c_str());
  return true;
}

static bool patchSpotState(const char *spotId, int8_t backendState) {
  if (backendState < 0) {
    return false;
  }
  if (!ensureWiFi(5000)) {
    return false;
  }

  const String url = String("http://") + SERVER_HOST + ":" + SERVER_PORT + "/spots/" + spotId;
  const String payload = String("{\"state\":") + backendState + "}";

  HTTPClient http;
  http.setConnectTimeout(3000);
  http.setTimeout(5000);
  http.setReuse(false);
  if (!http.begin(url)) {
    Serial.printf("[HTTP] http.begin failed for %s\n", url.c_str());
    return false;
  }

  http.addHeader("Content-Type", "application/json");
  http.addHeader("Connection", "close");
  const int status = http.PATCH(payload);
  const String body = (status > 0) ? http.getString() : "";
  http.end();

  if (status != 200) {
    Serial.printf("[HTTP] PATCH %s %s -> HTTP %d (%s)\n",
                  url.c_str(), payload.c_str(), status,
                  status < 0 ? HTTPClient::errorToString(status).c_str() : body.c_str());
    return false;
  }

  Serial.printf("[HTTP] PATCH %s %s -> OK\n", spotId, payload.c_str());
  return true;
}

static void printAllStatus() {
  Serial.printf("[STAT] Empty=%u, Occupied=%u, Unknown=%u\n",
                static_cast<unsigned>(g_manager.getEmptyCount()),
                static_cast<unsigned>(g_manager.getOccupiedCount()),
                static_cast<unsigned>(g_manager.getUnknownCount()));
  for (size_t i = 0; i < g_manager.count(); ++i) {
    const HCSR04SpotStatus st = g_manager.getSpot(i)->getStatus();
    Serial.printf("  - %s: %s (state=%d) | dist=%.1f cm | reads=%lu (timeout=%lu, err=%lu)\n",
                  st.spotId,
                  hcsr04SpotStateToString(st.state),
                  hcsr04SpotStateToBackend(st.state),
                  st.filteredDistanceCm,
                  static_cast<unsigned long>(st.totalReads),
                  static_cast<unsigned long>(st.timeoutReads),
                  static_cast<unsigned long>(st.errorReads));
  }
}

static void syncAllSpots() {
  for (size_t i = 0; i < g_manager.count(); ++i) {
    HCSR04Spot *s = g_manager.getSpot(i);
    if (s != nullptr && s->toBackendState() >= 0) {
      patchSpotState(s->getSpotId(), s->toBackendState());
    }
  }
}

static void handleSerial() {
  static String line;
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r') {
      continue;
    }
    if (c != '\n') {
      if (line.length() < 32) {
        line += c;
      }
      continue;
    }
    line.trim();
    if (line.equalsIgnoreCase("status")) {
      printAllStatus();
    } else if (line.equalsIgnoreCase("sync")) {
      syncAllSpots();
    }
    line = "";
  }
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== HCSR04 03_MultiSpotBackendDemo ===");

  for (size_t i = 0; i < NUM_SPOTS; ++i) {
    HCSR04SpotConfig cfg;
    cfg.spotId = SPOT_MAPS[i].id;
    cfg.sensor.trigPin = SPOT_MAPS[i].trigPin;
    cfg.sensor.echoPin = SPOT_MAPS[i].echoPin;
    cfg.sensor.maxDistanceCm = MAX_DISTANCE_CM;
    cfg.thresholdCm = SPOT_THRESHOLD_CM;
    cfg.hysteresisCm = SPOT_HYSTERESIS_CM;
    cfg.medianWindow = 3;
    cfg.confirmCount = 3;
    cfg.debounceMs = 400;
    cfg.treatTimeoutAsEmpty = true;
    cfg.fastInitialLock = true;
    cfg.emitInitialEvent = true;  // Gui trang thai lan dau len server ngay khi khoi dong

    const HCSR04Error err = g_spots[i].begin(cfg);
    if (err != HCSR04Error::Ok) {
      Serial.printf("[INIT] Spot %s failed: %s\n", cfg.spotId, hcsr04ErrorToString(err));
    } else {
      g_manager.addSpot(&g_spots[i]);
      Serial.printf("[INIT] Spot %s ready (TRIG=%d, ECHO=%d)\n",
                    cfg.spotId, cfg.sensor.trigPin, cfg.sensor.echoPin);
    }
  }

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  ensureWiFi(15000);
  Serial.println("Serial commands: status | sync");
}

void loop() {
  handleSerial();

  // Quet lan luot tung cam bien (non-blocking), tra ve o nao vua doi trang thai
  HCSR04Spot *changed = g_manager.update();
  if (changed != nullptr) {
    Serial.printf("[SPOT] %s changed: %s -> %s (%.1f cm)\n",
                  changed->getSpotId(),
                  hcsr04SpotStateToString(changed->getPreviousState()),
                  hcsr04SpotStateToString(changed->getState()),
                  changed->getLastDistanceCm());
    patchSpotState(changed->getSpotId(), changed->toBackendState());
  }

  delay(5);
}
