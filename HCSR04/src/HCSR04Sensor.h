#pragma once

#include <stdint.h>
#include "HCSR04Types.h"

/**
 * @brief Low-level hardware driver for a single HC-SR04 ultrasonic sensor.
 */
class HCSR04Sensor {
 public:
  static constexpr uint8_t MAX_MEDIAN_SAMPLES = 9;

  HCSR04Sensor() = default;

  HCSR04Error begin(const HCSR04SensorConfig &config);
  void end();
  bool isReady() const { return ready_; }

  HCSR04Reading readOnce();
  HCSR04Reading readMedian(uint8_t samples = 3, uint16_t gapMs = 50);

  void setMaxDistanceCm(float maxCm);
  void setTemperatureC(float tempC);

  const HCSR04SensorConfig &getConfig() const { return config_; }
  uint32_t getTimeoutUs() const { return timeoutUs_; }

 private:
  void updateTiming_();

  HCSR04SensorConfig config_;
  bool ready_ = false;
  float speedOfSoundMps_ = 346.45f;
  uint32_t timeoutUs_ = 8000;
};
