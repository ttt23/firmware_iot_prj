// ============================================================================
// 02_SingleSpotDetect - Nhan dien 1 vi tri do xe mini voi nguong 15 cm
//
// Co san:
//   - Threshold: 15.0 cm (> 15.0 cm -> EMPTY, <= 15.0 cm -> OCCUPIED)
//   - Hysteresis: 1.5 cm (chong nhap nhay quanh moc 15 cm)
//   - Debounce: 3 mau lien tiep va on dinh >= 400 ms
//   - Timeout = EMPTY (treatTimeoutAsEmpty = true)
// ============================================================================
#include <Arduino.h>
#include <HCSR04.h>

constexpr int PIN_TRIG = 1;
constexpr int PIN_ECHO = 2;

HCSR04Spot spotA1;

static void onSpotChanged(const char *spotId,
                          HCSR04SpotState newState,
                          HCSR04SpotState oldState,
                          float distanceCm,
                          void * /*userData*/) {
  Serial.printf("[EVENT] Spot %s: %s -> %s (filtered=%.1f cm, backend state=%d)\n",
                spotId,
                hcsr04SpotStateToString(oldState),
                hcsr04SpotStateToString(newState),
                distanceCm,
                hcsr04SpotStateToBackend(newState));
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== HCSR04 02_SingleSpotDetect ===");

  HCSR04SpotConfig cfg;
  cfg.spotId = "A1";
  cfg.sensor.trigPin = PIN_TRIG;
  cfg.sensor.echoPin = PIN_ECHO;
  cfg.sensor.maxDistanceCm = 100.0f;
  cfg.thresholdCm = 15.0f;
  cfg.hysteresisCm = 1.5f;
  cfg.medianWindow = 3;
  cfg.confirmCount = 3;
  cfg.debounceMs = 400;
  cfg.treatTimeoutAsEmpty = true;
  cfg.fastInitialLock = true;
  cfg.emitInitialEvent = true;

  spotA1.setCallback(onSpotChanged);
  const HCSR04Error err = spotA1.begin(cfg);
  if (err != HCSR04Error::Ok) {
    Serial.printf("[INIT] Failed: %s\n", hcsr04ErrorToString(err));
    while (true) {
      delay(1000);
    }
  }
  Serial.println("[INIT] Spot A1 ready (threshold=15.0 cm, hysteresis=1.5 cm).");
}

void loop() {
  static uint32_t lastPrintMs = 0;

  // Non-blocking poll (do dinh ky moi 60 ms)
  spotA1.update();

  if (millis() - lastPrintMs >= 1000) {
    lastPrintMs = millis();
    const HCSR04SpotStatus st = spotA1.getStatus();
    Serial.printf("[STAT] %s: %s (backend=%d) | raw=%.1f cm, filtered=%.1f cm | err=%s\n",
                  st.spotId,
                  hcsr04SpotStateToString(st.state),
                  hcsr04SpotStateToBackend(st.state),
                  st.lastRawDistanceCm,
                  st.filteredDistanceCm,
                  hcsr04ErrorToString(st.lastError));
  }

  delay(5);
}
