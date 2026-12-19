#include "HCSR04SpotManager.h"

#include <Arduino.h>
#include <string.h>

HCSR04SpotManager::HCSR04SpotManager(uint32_t interSensorDelayMs)
    : interSensorDelayMs_(interSensorDelayMs) {}

bool HCSR04SpotManager::addSpot(HCSR04Spot *spot) {
  if (spot == nullptr || count_ >= MAX_SPOTS) {
    return false;
  }
  for (size_t i = 0; i < count_; ++i) {
    if (spots_[i] == spot) {
      return false;
    }
  }
  spots_[count_++] = spot;
  return true;
}

void HCSR04SpotManager::clear() {
  for (size_t i = 0; i < count_; ++i) {
    spots_[i] = nullptr;
  }
  count_ = 0;
  nextIndex_ = 0;
  lastScanMs_ = 0;
  hasScanned_ = false;
}

HCSR04Spot *HCSR04SpotManager::getSpot(size_t index) const {
  if (index >= count_) {
    return nullptr;
  }
  return spots_[index];
}

HCSR04Spot *HCSR04SpotManager::findSpot(const char *spotId) const {
  if (spotId == nullptr) {
    return nullptr;
  }
  for (size_t i = 0; i < count_; ++i) {
    if (spots_[i] != nullptr && strcmp(spots_[i]->getSpotId(), spotId) == 0) {
      return spots_[i];
    }
  }
  return nullptr;
}

void HCSR04SpotManager::setCallback(HCSR04SpotCallback cb, void *userData) {
  callback_ = cb;
  callbackUserData_ = userData;
}

HCSR04Spot *HCSR04SpotManager::update() {
  if (count_ == 0) {
    return nullptr;
  }

  const uint32_t now = millis();
  if (hasScanned_ && static_cast<uint32_t>(now - lastScanMs_) < interSensorDelayMs_) {
    return nullptr;
  }

  HCSR04Spot *spot = spots_[nextIndex_];
  nextIndex_ = (nextIndex_ + 1) % count_;
  lastScanMs_ = now;
  hasScanned_ = true;

  if (spot == nullptr || !spot->isReady()) {
    return nullptr;
  }

  if (spot->sampleNow()) {
    if (callback_ != nullptr) {
      callback_(spot->getSpotId(),
                spot->getState(),
                spot->getPreviousState(),
                spot->getLastDistanceCm(),
                callbackUserData_);
    }
    return spot;
  }

  return nullptr;
}

size_t HCSR04SpotManager::getEmptyCount() const {
  size_t total = 0;
  for (size_t i = 0; i < count_; ++i) {
    if (spots_[i] != nullptr && spots_[i]->isEmpty()) {
      ++total;
    }
  }
  return total;
}

size_t HCSR04SpotManager::getOccupiedCount() const {
  size_t total = 0;
  for (size_t i = 0; i < count_; ++i) {
    if (spots_[i] != nullptr && spots_[i]->isOccupied()) {
      ++total;
    }
  }
  return total;
}

size_t HCSR04SpotManager::getUnknownCount() const {
  size_t total = 0;
  for (size_t i = 0; i < count_; ++i) {
    if (spots_[i] != nullptr && spots_[i]->getState() == HCSR04SpotState::Unknown) {
      ++total;
    }
  }
  return total;
}
