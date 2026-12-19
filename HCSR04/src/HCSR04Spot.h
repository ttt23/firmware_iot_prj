#pragma once

#include <stdint.h>
#include "HCSR04Sensor.h"
#include "HCSR04Types.h"

/**
 * @brief Parking spot occupancy detector built on top of HCSR04Sensor.
 *
 * Adds rolling median filtering, hysteresis around the occupancy threshold,
 * confirm-count + time debounce, timeout-as-empty policy, and change events.
 */
class HCSR04Spot {
 public:
  static constexpr uint8_t MAX_MEDIAN_WINDOW = 9;

  HCSR04Spot() = default;

  HCSR04Error begin(const HCSR04SpotConfig &config);
  void end();
  void reset();
  bool isReady() const { return sensor_.isReady(); }

  /**
   * @brief Non-blocking periodic poll gated by `config.sampleIntervalMs`.
   * @return true if spot state transitioned on this call.
   */
  bool update();

  /**
   * @brief Take one immediate sample and evaluate occupancy state machine.
   *        Used by HCSR04SpotManager to control round-robin timing.
   * @return true if spot state transitioned on this call.
   */
  bool sampleNow();

  const char *getSpotId() const { return config_.spotId; }
  HCSR04SpotState getState() const { return state_; }
  HCSR04SpotState getPreviousState() const { return previousState_; }
  bool isEmpty() const { return state_ == HCSR04SpotState::Empty; }
  bool isOccupied() const { return state_ == HCSR04SpotState::Occupied; }
  int8_t toBackendState() const { return hcsr04SpotStateToBackend(state_); }

  float getLastDistanceCm() const { return filteredDistanceCm_; }
  HCSR04SpotStatus getStatus() const;

  HCSR04Error setThresholdCm(float thresholdCm, float hysteresisCm = -1.0f);
  void setDebounce(uint8_t confirmCount, uint32_t debounceMs);
  void setCallback(HCSR04SpotCallback cb, void *userData = nullptr);

  HCSR04Sensor &sensor() { return sensor_; }
  const HCSR04Sensor &sensor() const { return sensor_; }

 private:
  void pushSample_(float cm);
  float computeMedian_() const;
  void fireCallback_();

  HCSR04Sensor sensor_;
  HCSR04SpotConfig config_;

  HCSR04SpotState state_ = HCSR04SpotState::Unknown;
  HCSR04SpotState previousState_ = HCSR04SpotState::Unknown;
  HCSR04SpotState pendingState_ = HCSR04SpotState::Unknown;
  uint8_t pendingCount_ = 0;
  uint32_t pendingSinceMs_ = 0;

  float window_[MAX_MEDIAN_WINDOW] = {};
  uint8_t windowCapacity_ = 3;
  uint8_t windowCount_ = 0;
  uint8_t windowHead_ = 0;

  float lastRawDistanceCm_ = -1.0f;
  float filteredDistanceCm_ = -1.0f;
  HCSR04Error lastError_ = HCSR04Error::NotInitialized;

  uint32_t totalReads_ = 0;
  uint32_t validReads_ = 0;
  uint32_t timeoutReads_ = 0;
  uint32_t errorReads_ = 0;
  uint32_t stateChangeCount_ = 0;
  uint32_t lastUpdateMs_ = 0;
  bool hasSampled_ = false;

  HCSR04SpotCallback callback_ = nullptr;
  void *callbackUserData_ = nullptr;
};
