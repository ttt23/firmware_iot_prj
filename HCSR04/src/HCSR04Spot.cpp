#include "HCSR04Spot.h"

#include <Arduino.h>

const char *hcsr04SpotStateToString(HCSR04SpotState state) {
  switch (state) {
    case HCSR04SpotState::Empty:    return "EMPTY";
    case HCSR04SpotState::Occupied: return "OCCUPIED";
    case HCSR04SpotState::Unknown:
    default:                        return "UNKNOWN";
  }
}

int8_t hcsr04SpotStateToBackend(HCSR04SpotState state) {
  switch (state) {
    case HCSR04SpotState::Empty:    return 0;
    case HCSR04SpotState::Occupied: return 1;
    case HCSR04SpotState::Unknown:
    default:                        return -1;
  }
}

HCSR04Error HCSR04Spot::begin(const HCSR04SpotConfig &config) {
  if (config.thresholdCm <= 0.0f || config.hysteresisCm < 0.0f) {
    return HCSR04Error::InvalidConfig;
  }

  const HCSR04Error sensorErr = sensor_.begin(config.sensor);
  if (sensorErr != HCSR04Error::Ok) {
    return sensorErr;
  }

  config_ = config;
  if (config_.spotId == nullptr) {
    config_.spotId = "";
  }

  if (config_.medianWindow < 1) {
    config_.medianWindow = 1;
  } else if (config_.medianWindow > MAX_MEDIAN_WINDOW) {
    config_.medianWindow = MAX_MEDIAN_WINDOW;
  }
  if (config_.confirmCount < 1) {
    config_.confirmCount = 1;
  }

  windowCapacity_ = config_.medianWindow;
  reset();
  lastError_ = HCSR04Error::Ok;
  return HCSR04Error::Ok;
}

void HCSR04Spot::end() {
  sensor_.end();
  reset();
  lastError_ = HCSR04Error::NotInitialized;
}

void HCSR04Spot::reset() {
  state_ = HCSR04SpotState::Unknown;
  previousState_ = HCSR04SpotState::Unknown;
  pendingState_ = HCSR04SpotState::Unknown;
  pendingCount_ = 0;
  pendingSinceMs_ = 0;
  windowCount_ = 0;
  windowHead_ = 0;
  lastRawDistanceCm_ = -1.0f;
  filteredDistanceCm_ = -1.0f;
  totalReads_ = 0;
  validReads_ = 0;
  timeoutReads_ = 0;
  errorReads_ = 0;
  stateChangeCount_ = 0;
  lastUpdateMs_ = 0;
  hasSampled_ = false;
}

bool HCSR04Spot::update() {
  if (!sensor_.isReady()) {
    return false;
  }
  const uint32_t now = millis();
  if (hasSampled_ && static_cast<uint32_t>(now - lastUpdateMs_) < config_.sampleIntervalMs) {
    return false;
  }
  return sampleNow();
}

bool HCSR04Spot::sampleNow() {
  if (!sensor_.isReady()) {
    lastError_ = HCSR04Error::NotInitialized;
    return false;
  }

  const HCSR04Reading reading = sensor_.readOnce();
  lastUpdateMs_ = reading.timestampMs;
  hasSampled_ = true;
  ++totalReads_;
  lastError_ = reading.error;

  if (reading.distanceCm >= 0.0f) {
    lastRawDistanceCm_ = reading.distanceCm;
  }

  if (reading.error == HCSR04Error::Ok || reading.error == HCSR04Error::TooClose) {
    pushSample_(reading.distanceCm);
    ++validReads_;
  } else if ((reading.error == HCSR04Error::Timeout || reading.error == HCSR04Error::OutOfRange) &&
             config_.treatTimeoutAsEmpty) {
    const float emptySentinel = config_.sensor.maxDistanceCm + 10.0f;
    if (reading.error == HCSR04Error::Timeout) {
      lastRawDistanceCm_ = emptySentinel;
    }
    pushSample_(emptySentinel);
    ++timeoutReads_;
  } else {
    ++errorReads_;
    return false;
  }

  filteredDistanceCm_ = computeMedian_();

  HCSR04SpotState candidate = HCSR04SpotState::Empty;
  if (state_ == HCSR04SpotState::Occupied) {
    candidate = (filteredDistanceCm_ > (config_.thresholdCm + config_.hysteresisCm))
                    ? HCSR04SpotState::Empty
                    : HCSR04SpotState::Occupied;
  } else {
    candidate = (filteredDistanceCm_ > config_.thresholdCm)
                    ? HCSR04SpotState::Empty
                    : HCSR04SpotState::Occupied;
  }

  if (state_ == HCSR04SpotState::Unknown && config_.fastInitialLock) {
    previousState_ = HCSR04SpotState::Unknown;
    state_ = candidate;
    pendingState_ = candidate;
    pendingCount_ = 0;
    if (config_.emitInitialEvent) {
      ++stateChangeCount_;
      fireCallback_();
      return true;
    }
    return false;
  }

  if (candidate == state_) {
    pendingState_ = state_;
    pendingCount_ = 0;
    return false;
  }

  const uint32_t now = lastUpdateMs_;
  if (candidate != pendingState_) {
    pendingState_ = candidate;
    pendingCount_ = 1;
    pendingSinceMs_ = now;
  } else if (pendingCount_ < 255) {
    ++pendingCount_;
  }

  if (pendingCount_ >= config_.confirmCount &&
      static_cast<uint32_t>(now - pendingSinceMs_) >= config_.debounceMs) {
    previousState_ = state_;
    state_ = candidate;
    pendingCount_ = 0;
    ++stateChangeCount_;
    fireCallback_();
    return true;
  }

  return false;
}

void HCSR04Spot::pushSample_(float cm) {
  window_[windowHead_] = cm;
  windowHead_ = static_cast<uint8_t>((windowHead_ + 1) % windowCapacity_);
  if (windowCount_ < windowCapacity_) {
    ++windowCount_;
  }
}

float HCSR04Spot::computeMedian_() const {
  if (windowCount_ == 0) {
    return -1.0f;
  }
  float sorted[MAX_MEDIAN_WINDOW];
  for (uint8_t i = 0; i < windowCount_; ++i) {
    sorted[i] = window_[i];
  }
  for (uint8_t i = 1; i < windowCount_; ++i) {
    const float key = sorted[i];
    int j = static_cast<int>(i) - 1;
    while (j >= 0 && sorted[j] > key) {
      sorted[j + 1] = sorted[j];
      --j;
    }
    sorted[j + 1] = key;
  }
  return sorted[windowCount_ / 2];
}

void HCSR04Spot::fireCallback_() {
  if (callback_ != nullptr) {
    callback_(config_.spotId, state_, previousState_, filteredDistanceCm_, callbackUserData_);
  }
}

HCSR04SpotStatus HCSR04Spot::getStatus() const {
  HCSR04SpotStatus st;
  st.spotId = config_.spotId;
  st.ready = sensor_.isReady();
  st.state = state_;
  st.previousState = previousState_;
  st.lastRawDistanceCm = lastRawDistanceCm_;
  st.filteredDistanceCm = filteredDistanceCm_;
  st.lastError = lastError_;
  st.totalReads = totalReads_;
  st.validReads = validReads_;
  st.timeoutReads = timeoutReads_;
  st.errorReads = errorReads_;
  st.stateChangeCount = stateChangeCount_;
  st.lastUpdateMs = lastUpdateMs_;
  return st;
}

HCSR04Error HCSR04Spot::setThresholdCm(float thresholdCm, float hysteresisCm) {
  if (thresholdCm <= 0.0f) {
    return HCSR04Error::InvalidConfig;
  }
  if (hysteresisCm >= 0.0f) {
    config_.hysteresisCm = hysteresisCm;
  }
  config_.thresholdCm = thresholdCm;
  return HCSR04Error::Ok;
}

void HCSR04Spot::setDebounce(uint8_t confirmCount, uint32_t debounceMs) {
  config_.confirmCount = (confirmCount >= 1) ? confirmCount : 1;
  config_.debounceMs = debounceMs;
}

void HCSR04Spot::setCallback(HCSR04SpotCallback cb, void *userData) {
  callback_ = cb;
  callbackUserData_ = userData;
}
