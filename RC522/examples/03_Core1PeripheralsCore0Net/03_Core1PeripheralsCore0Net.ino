// ============================================================================
// 03_Core1PeripheralsCore0Net - Kien truc 2 nhan ESP32-S3 cho bai do xe IoT:
//   - CORE 1 (loop): Quet ngoai vi non-blocking (HCSR04SpotManager + RC522Reader
//                    va diem chup anh OV7670 khi co the quet).
//   - CORE 0 (networkTask): Duy tri Wi-Fi, nhan su kien qua FreeRTOS Queue /
//                    SharedSpotSnapshot va gui PATCH /spots/{id}, POST /sessions/in.
//
// Lenh qua Serial Monitor (115200 baud, Newline):
//   status : in trang thai RFID va cac vi tri do xe
//   sync   : danh dau gui lai toan bo trang thai vi tri len backend
//   reinit : khoi tao lai RC522
// ============================================================================
#include <Arduino.h>
#include <HCSR04.h>
#include <HTTPClient.h>
#include <RC522.h>
#include <SPI.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

const char *WIFI_SSID = "YOUR_WIFI_SSID";
const char *WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

const char *SERVER_HOST = "192.168.1.100";
constexpr uint16_t SERVER_PORT = 5000;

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

struct SharedSpotSnapshot {
  int8_t states[NUM_SPOTS] = {-1, -1, -1};
  float distances[NUM_SPOTS] = {-1.0f, -1.0f, -1.0f};
  uint16_t dirtyMask = 0;
};

static HCSR04Spot g_spots[NUM_SPOTS];
static HCSR04SpotManager g_spotManager(60);
static RC522Reader g_rfidReader;

static portMUX_TYPE g_spotMux = portMUX_INITIALIZER_UNLOCKED;
static SharedSpotSnapshot g_spotSnapshot;
static QueueHandle_t g_rfidQueue = nullptr;
static TaskHandle_t g_netTaskHandle = nullptr;

static int findSpotIndex(const char *spotId) {
  if (spotId == nullptr) {
    return -1;
  }
  for (size_t i = 0; i < NUM_SPOTS; ++i) {
    if (strcmp(SPOT_MAPS[i].id, spotId) == 0) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

static bool ensureWiFi(uint32_t timeoutMs) {
  if (WiFi.status() == WL_CONNECTED) {
    return true;
  }
  Serial.printf("[NET/Core0] Connecting to '%s'...\n", WIFI_SSID);
  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  const uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && static_cast<uint32_t>(millis() - t0) < timeoutMs) {
    vTaskDelay(pdMS_TO_TICKS(200));
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[NET/Core0] Wi-Fi timeout.");
    return false;
  }
  Serial.printf("[NET/Core0] Wi-Fi connected, IP: %s\n", WiFi.localIP().toString().c_str());
  return true;
}

static bool patchSpotState(const char *spotId, int8_t backendState) {
  if (backendState < 0 || !ensureWiFi(5000)) {
    return false;
  }

  const String url = String("http://") + SERVER_HOST + ":" + SERVER_PORT + "/spots/" + spotId;
  const String payload = String("{\"state\":") + backendState + "}";

  HTTPClient http;
  http.setConnectTimeout(3000);
  http.setTimeout(5000);
  http.setReuse(false);
  if (!http.begin(url)) {
    return false;
  }

  http.addHeader("Content-Type", "application/json");
  http.addHeader("Connection", "close");
  const int status = http.PATCH(payload);
  http.end();

  Serial.printf("[NET/Core0] PATCH %s %s -> HTTP %d\n", spotId, payload.c_str(), status);
  return status == 200;
}

static bool postRfidSessionPlaceholder(const RC522CardEvent &ev) {
  if (!ensureWiFi(5000)) {
    return false;
  }

  // Trong he thong hoan chinh, Core 1 chup JPEG tu OV7670 khi co CardTapped
  // roi dong goi buffer JPEG + card_id gui qua Queue sang Core 0 de POST /sessions/in.
  const String url = String("http://") + SERVER_HOST + ":" + SERVER_PORT +
                     "/sessions/in?card_id=" + ev.uid.hex;

  HTTPClient http;
  http.setConnectTimeout(3000);
  http.setTimeout(10000);
  http.setReuse(false);
  if (!http.begin(url)) {
    return false;
  }

  http.addHeader("Content-Type", "application/octet-stream");
  http.addHeader("Connection", "close");
  const int status = http.POST(nullptr, 0);
  http.end();

  Serial.printf("[NET/Core0] POST /sessions/in?card_id=%s -> HTTP %d\n", ev.uid.hex, status);
  return status == 200;
}

static void networkTask(void * /*arg*/) {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  ensureWiFi(10000);

  uint32_t lastRetryMs = 0;

  while (true) {
    // 1. Xu ly su kien quet the tu Core 1
    RC522CardEvent rfidEv;
    while (g_rfidQueue != nullptr && xQueueReceive(g_rfidQueue, &rfidEv, 0) == pdTRUE) {
      if (rfidEv.type == RC522EventType::CardTapped) {
        postRfidSessionPlaceholder(rfidEv);
      }
    }

    // 2. Dong bo trang thai cac o do xe bi thay doi
    uint16_t pendingMask = 0;
    int8_t localStates[NUM_SPOTS] = {};

    portENTER_CRITICAL(&g_spotMux);
    pendingMask = g_spotSnapshot.dirtyMask;
    for (size_t i = 0; i < NUM_SPOTS; ++i) {
      localStates[i] = g_spotSnapshot.states[i];
    }
    portEXIT_CRITICAL(&g_spotMux);

    if (pendingMask != 0 && static_cast<uint32_t>(millis() - lastRetryMs) >= 500U) {
      for (size_t i = 0; i < NUM_SPOTS; ++i) {
        const uint16_t bit = static_cast<uint16_t>(1U << i);
        if ((pendingMask & bit) == 0 || localStates[i] < 0) {
          continue;
        }
        if (patchSpotState(SPOT_MAPS[i].id, localStates[i])) {
          portENTER_CRITICAL(&g_spotMux);
          // Chi xoa bit neu trang thai khong bi Core 1 ghi de trong luc dang gui HTTP
          if (g_spotSnapshot.states[i] == localStates[i]) {
            g_spotSnapshot.dirtyMask &= static_cast<uint16_t>(~bit);
          }
          portEXIT_CRITICAL(&g_spotMux);
        } else {
          lastRetryMs = millis();
          break;
        }
      }
    }

    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

static void printStatus() {
  const RC522Status rf = g_rfidReader.getStatus();
  Serial.printf("[RFID/Core1] ready=%d healthy=%d present=%d taps=%lu recov=%lu ver=0x%02X\n",
                rf.ready ? 1 : 0,
                rf.healthy ? 1 : 0,
                rf.cardPresent ? 1 : 0,
                static_cast<unsigned long>(rf.tapCount),
                static_cast<unsigned long>(rf.recoveryCount),
                rf.firmwareVersion);

  for (size_t i = 0; i < g_spotManager.count(); ++i) {
    const HCSR04SpotStatus st = g_spotManager.getSpot(i)->getStatus();
    Serial.printf("  - %s: %s (state=%d, dist=%.1f cm)\n",
                  st.spotId,
                  hcsr04SpotStateToString(st.state),
                  hcsr04SpotStateToBackend(st.state),
                  st.filteredDistanceCm);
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
      printStatus();
    } else if (line.equalsIgnoreCase("sync")) {
      portENTER_CRITICAL(&g_spotMux);
      for (size_t i = 0; i < NUM_SPOTS; ++i) {
        if (g_spotSnapshot.states[i] >= 0) {
          g_spotSnapshot.dirtyMask |= static_cast<uint16_t>(1U << i);
        }
      }
      portEXIT_CRITICAL(&g_spotMux);
      Serial.println("[CMD] Marked all known spots for resync.");
    } else if (line.equalsIgnoreCase("reinit")) {
      Serial.printf("[CMD] RC522 reinit -> %s\n", rc522ErrorToString(g_rfidReader.reinit()));
    }
    line = "";
  }
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== RC522 + HCSR04 03_Core1PeripheralsCore0Net ===");

  // 1. Khoi tao cac cam bien sieu am tren Core 1
  for (size_t i = 0; i < NUM_SPOTS; ++i) {
    HCSR04SpotConfig sc;
    sc.spotId = SPOT_MAPS[i].id;
    sc.sensor.trigPin = SPOT_MAPS[i].trigPin;
    sc.sensor.echoPin = SPOT_MAPS[i].echoPin;
    sc.sensor.maxDistanceCm = 100.0f;
    sc.thresholdCm = 15.0f;
    sc.hysteresisCm = 1.5f;
    sc.treatTimeoutAsEmpty = true;
    sc.fastInitialLock = true;
    sc.emitInitialEvent = true;

    const HCSR04Error err = g_spots[i].begin(sc);
    if (err == HCSR04Error::Ok) {
      g_spotManager.addSpot(&g_spots[i]);
    } else {
      Serial.printf("[INIT] Spot %s failed: %s\n", sc.spotId, hcsr04ErrorToString(err));
    }
  }

  // 2. Khoi tao RC522 tren Core 1
  RC522ReaderConfig rc;
  rc.readerId = "GATE1";
  rc.hardware.pins = RC522PinConfig::esp32s3Default();
  rc.hardware.spi = &SPI;
  rc.pollIntervalMs = 40;
  rc.sameCardCooldownMs = 2000;
  const RC522Error rfErr = g_rfidReader.begin(rc);
  Serial.printf("[INIT] RC522 %s (ver=0x%02X)\n",
                rc522ErrorToString(rfErr),
                g_rfidReader.getStatus().firmwareVersion);

  // 3. Tao Queue + Network Task ghim tren Core 0
  g_rfidQueue = xQueueCreate(8, sizeof(RC522CardEvent));
  xTaskCreatePinnedToCore(networkTask, "NetTask", 8192, nullptr, 1, &g_netTaskHandle, 0);
  Serial.println("Commands: status | sync | reinit");
}

void loop() {
  // === CORE 1: Ngoai vi non-blocking (HCSR04 + RC522 + OV7670) ===
  handleSerial();

  HCSR04Spot *changedSpot = g_spotManager.update();
  if (changedSpot != nullptr) {
    const int idx = findSpotIndex(changedSpot->getSpotId());
    if (idx >= 0) {
      portENTER_CRITICAL(&g_spotMux);
      g_spotSnapshot.states[idx] = changedSpot->toBackendState();
      g_spotSnapshot.distances[idx] = changedSpot->getLastDistanceCm();
      g_spotSnapshot.dirtyMask |= static_cast<uint16_t>(1U << idx);
      portEXIT_CRITICAL(&g_spotMux);
    }
    Serial.printf("[SPOT/Core1] %s -> %s (%.1f cm)\n",
                  changedSpot->getSpotId(),
                  hcsr04SpotStateToString(changedSpot->getState()),
                  changedSpot->getLastDistanceCm());
  }

  if (g_rfidReader.update()) {
    RC522CardEvent ev;
    while (g_rfidReader.pollEvent(ev)) {
      if (ev.type == RC522EventType::CardTapped) {
        Serial.printf("[RFID/Core1] TAPPED UID=%s\n", ev.uid.hex);
        // TODO: Tai day goi camera.captureJpeg(jpg) tren Core 1 neu can gui kem anh
        if (g_rfidQueue != nullptr && xQueueSend(g_rfidQueue, &ev, 0) != pdTRUE) {
          Serial.println("[RFID/Core1] Queue full, event dropped.");
        }
      }
    }
  }

  delay(5);
}
