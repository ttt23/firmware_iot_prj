#pragma once

#include <stddef.h>
#include <stdint.h>
#include "HCSR04Spot.h"

/**
 * @brief Round-robin scheduler for multiple HC-SR04 parking spot detectors.
 *
 * Polls one sensor per `interSensorDelayMs` (default 60 ms) so ultrasonic pulses
 * never overlap or interfere (crosstalk) across adjacent spots.
 */
class HCSR04SpotManager {
 public:
  static constexpr size_t MAX_SPOTS = 16;

  explicit HCSR04SpotManager(uint32_t interSensorDelayMs = 60);

  bool addSpot(HCSR04Spot *spot);
  void clear();

  size_t count() const { return count_; }
  HCSR04Spot *getSpot(size_t index) const;
  HCSR04Spot *findSpot(const char *spotId) const;

  void setInterSensorDelayMs(uint32_t delayMs) { interSensorDelayMs_ = delayMs; }
  uint32_t getInterSensorDelayMs() const { return interSensorDelayMs_; }

  void setCallback(HCSR04SpotCallback cb, void *userData = nullptr);

  /**
   * @brief Poll next sensor in round-robin order if `interSensorDelayMs` has elapsed.
   * @return Pointer to the HCSR04Spot whose state changed on this tick, or nullptr.
   */
  HCSR04Spot *update();

  size_t getEmptyCount() const;
  size_t getOccupiedCount() const;
  size_t getUnknownCount() const;

 private:
  HCSR04Spot *spots_[MAX_SPOTS] = {};
  size_t count_ = 0;
  size_t nextIndex_ = 0;
  uint32_t interSensorDelayMs_ = 60;
  uint32_t lastScanMs_ = 0;
  bool hasScanned_ = false;

  HCSR04SpotCallback callback_ = nullptr;
  void *callbackUserData_ = nullptr;
};
