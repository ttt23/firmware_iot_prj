// ============================================================================
// 04_MultiSpotSerial - Quet tuan tu 3 cam bien HC-SR04 (A1, A2, A3) va in
//                      trang thai dang "A1: free, A2: occupied, A3: free" ra Serial
//
// Khong dung Wi-Fi / HTTP. Moi cam bien dung 1 cap GPIO TRIG/ECHO rieng
// (khong noi chung chan ECHO truc tiep).
//
// So do chan an toan tren ESP32-S3 N16R8 (khong trung OV7670 GPIO 4..17 & PSRAM 26..37):
//   - A1: TRIG=GPIO 1,  ECHO=GPIO 2
//   - A2: TRIG=GPIO 38, ECHO=GPIO 39
//   - A3: TRIG=GPIO 40, ECHO=GPIO 41
//
// Lenh qua Serial Monitor (115200 baud, Newline):
//   detail  (hoac d) : in chi tiet khoang cach (cm) va ma loi tung cam bien
// ============================================================================
#include <Arduino.h>
#include <HCSR04.h>

constexpr float SPOT_THRESHOLD_CM = 15.0f;
constexpr float SPOT_HYSTERESIS_CM = 1.5f;
constexpr float MAX_DISTANCE_CM = 100.0f;
constexpr uint32_t PRINT_INTERVAL_MS = 1000;

struct SpotPinMap {
  const char *id;
  int trigPin;
  int echoPin;
};

constexpr SpotPinMap SPOT_MAPS[] = {
    {"A1", 1, 2},
    {"A2", 1, 38},
    {"A3", 1, 39},
};
constexpr size_t NUM_SPOTS = sizeof(SPOT_MAPS) / sizeof(SPOT_MAPS[0]);

HCSR04Spot g_spots[NUM_SPOTS];
HCSR04SpotManager g_manager(60);  // Quet cach nhau 60 ms tranh giao thoa song sieu am

static const char *spotLabel(HCSR04SpotState state) {
  switch (state) {
    case HCSR04SpotState::Empty:    return "free";
    case HCSR04SpotState::Occupied: return "occupied";
    case HCSR04SpotState::Unknown:
    default:                        return "unknown";
  }
}

static void printSummaryLine() {
  for (size_t i = 0; i < g_manager.count(); ++i) {
    HCSR04Spot *s = g_manager.getSpot(i);
    if (s == nullptr) {
      continue;
    }
    if (i > 0) {
      Serial.print(", ");
    }
    Serial.printf("%s: %s", s->getSpotId(), spotLabel(s->getState()));
  }
  Serial.println();
}

static void printDetailedStatus() {
  Serial.println("--- Chi tiet 3 vi tri ---");
  for (size_t i = 0; i < g_manager.count(); ++i) {
    HCSR04Spot *s = g_manager.getSpot(i);
    if (s == nullptr) {
      continue;
    }
    const HCSR04SpotStatus st = s->getStatus();
    Serial.printf("  %s: %-8s | raw=%.1f cm, filtered=%.1f cm | err=%s | reads=%lu (timeout=%lu, err=%lu)\n",
                  st.spotId,
                  spotLabel(st.state),
                  st.lastRawDistanceCm,
                  st.filteredDistanceCm,
                  hcsr04ErrorToString(st.lastError),
                  static_cast<unsigned long>(st.totalReads),
                  static_cast<unsigned long>(st.timeoutReads),
                  static_cast<unsigned long>(st.errorReads));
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
    if (line.equalsIgnoreCase("detail") || line.equalsIgnoreCase("d")) {
      printDetailedStatus();
    }
    line = "";
  }
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== HCSR04 04_MultiSpotSerial ===");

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
    cfg.emitInitialEvent = true;

    const HCSR04Error err = g_spots[i].begin(cfg);
    if (err != HCSR04Error::Ok) {
      Serial.printf("[INIT] %s error: %s\n", cfg.spotId, hcsr04ErrorToString(err));
    } else {
      g_manager.addSpot(&g_spots[i]);
      Serial.printf("[INIT] %s ready (TRIG=%d, ECHO=%d)\n",
                    cfg.spotId, cfg.sensor.trigPin, cfg.sensor.echoPin);
    }
  }

  Serial.println("Go 'detail' hoac 'd' de xem khoang cach chi tiet tung cam bien.");
}

void loop() {
  static uint32_t lastPrintMs = 0;

  handleSerial();

  HCSR04Spot *changed = g_manager.update();
  if (changed != nullptr) {
    printSummaryLine();
    lastPrintMs = millis();
  } else if (millis() - lastPrintMs >= PRINT_INTERVAL_MS) {
    lastPrintMs = millis();
    printSummaryLine();
  }

  delay(5);
}
