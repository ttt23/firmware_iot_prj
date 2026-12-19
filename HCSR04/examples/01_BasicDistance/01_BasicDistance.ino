// ============================================================================
// 01_BasicDistance - Do khoang cach HC-SR04 (doc don va loc trung vi)
//
// Luu y phan cung:
//   Neu dung HC-SR04 loai 5V, lắp cau phan ap (1 kOhm noi tiep + 2 kOhm xuong GND)
//   tren chan ECHO de ha xuong ~3.3V truoc khi noi vao GPIO ESP32-S3.
// ============================================================================
#include <Arduino.h>
#include <HCSR04.h>

constexpr int PIN_TRIG = 1;
constexpr int PIN_ECHO = 2;
HCSR04Sensor sensor;

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== HCSR04 01_BasicDistance ===");

  HCSR04SensorConfig cfg;
  cfg.trigPin = PIN_TRIG;
  cfg.echoPin = PIN_ECHO;
  cfg.maxDistanceCm = 300.0f;  // Tam test rong 300 cm (~22.5 ms timeout)
  cfg.temperatureC = 25.0f;

  const HCSR04Error err = sensor.begin(cfg);
  if (err != HCSR04Error::Ok) {
    Serial.printf("[INIT] Failed: %s\n", hcsr04ErrorToString(err));
    while (true) {
      delay(1000);
    }
  }
  Serial.printf("[INIT] Ready (TRIG=%d, ECHO=%d, timeout=%lu us)\n",
                PIN_TRIG, PIN_ECHO, static_cast<unsigned long>(sensor.getTimeoutUs()));
}

void loop() {
  const HCSR04Reading single = sensor.readOnce();
  delay(60);
  const HCSR04Reading median = sensor.readMedian(5, 50);

  Serial.printf("Single: %s (%.1f cm, %lu us) | Median(5): %s (%.1f cm)\n",
                hcsr04ErrorToString(single.error),
                single.distanceCm,
                static_cast<unsigned long>(single.echoUs),
                hcsr04ErrorToString(median.error),
                median.distanceCm);

  if (single.error == HCSR04Error::NoResponse) {
    Serial.println("  [HINT] ECHO khong len HIGH: kiem tra nguon 5V (khong cap 3.3V cho HC-SR04 thuong), "
                   "chan TRIG/ECHO (co bi doi nguoc?), hoac thu tu dien tro phan ap.");
  }

  delay(400);
}
