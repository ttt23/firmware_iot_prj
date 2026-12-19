#include "RC522Reader.h"

#include <Arduino.h>
#include <string.h>

const char *rc522EventTypeToString(RC522EventType type) {
  switch (type) {
    case RC522EventType::CardTapped:        return "CARD_TAPPED";
    case RC522EventType::CardRemoved:       return "CARD_REMOVED";
    case RC522EventType::HardwareRecovered: return "HARDWARE_RECOVERED";
    case RC522EventType::None:
    default:                                return "NONE";
  }
}

RC522Error RC522Reader::begin(const RC522ReaderConfig &config) {
  config_ = config;
  memset(readerIdBuf_, 0, sizeof(readerIdBuf_));
  if (config.readerId != nullptr) {
    strncpy(readerIdBuf_, config.readerId, sizeof(readerIdBuf_) - 1);
  }
  config_.readerId = readerIdBuf_;

  reset();

  const RC522Error err = hw_.begin(config_.hardware);
  if (err == RC522Error::InvalidPin || err == RC522Error::InvalidConfig) {
    initialized_ = false;
    healthy_ = false;
    return err;
  }

  initialized_ = true;
  healthy_ = (err == RC522Error::Ok);
  lastHealthCheckMs_ = millis();
  return err;
}

void RC522Reader::end() {
  hw_.end();
  initialized_ = false;
  healthy_ = false;
  reset();
}

void RC522Reader::reset() {
  cardPresent_ = false;
  hasPolled_ = false;
  hasLastTapped_ = false;
  hasAttemptedRecovery_ = false;
  currentUid_.clear();
  lastTappedUid_.clear();
  lastEvent_ = RC522CardEvent{};
  clearEvents_();
  lastTickEventCount_ = 0;

  lastPollMs_ = 0;
  lastSeenMs_ = 0;
  lastTappedMs_ = 0;
  lastHealthCheckMs_ = 0;
  lastRecoveryAttemptMs_ = 0;

  consecutiveErrors_ = 0;
  totalPolls_ = 0;
  tapCount_ = 0;
  suppressedCount_ = 0;
  hardwareErrorCount_ = 0;
  recoveryCount_ = 0;
}

RC522Error RC522Reader::reinit() {
  if (!initialized_) {
    return RC522Error::NotInitialized;
  }
  cardPresent_ = false;
  currentUid_.clear();
  consecutiveErrors_ = 0;

  const RC522Error err = hw_.reinit();
  healthy_ = (err == RC522Error::Ok);
  lastHealthCheckMs_ = millis();
  return err;
}

bool RC522Reader::update() {
  if (!initialized_) {
    return false;
  }
  const uint32_t now = millis();
  if (hasPolled_ && static_cast<uint32_t>(now - lastPollMs_) < config_.pollIntervalMs) {
    return false;
  }
  return sampleNow();
}

bool RC522Reader::sampleNow() {
  if (!initialized_) {
    return false;
  }

  lastTickEventCount_ = 0;
  const uint32_t now = millis();
  lastPollMs_ = now;
  hasPolled_ = true;

  if (!hw_.isReady()) {
    const uint32_t retryIntervalMs =
        (config_.healthCheckIntervalMs > 0) ? config_.healthCheckIntervalMs : 1000UL;
    if (!hasAttemptedRecovery_ ||
        static_cast<uint32_t>(now - lastRecoveryAttemptMs_) >= retryIntervalMs) {
      return attemptRecovery_(now);
    }
    return false;
  }

  ++totalPolls_;

  RC522Uid uid;
  const RC522Error err = hw_.pollCardOnce(uid, true);

  if (err == RC522Error::HardwareFault ||
      err == RC522Error::ChipNotDetected ||
      err == RC522Error::BufferOverflow) {
    ++hardwareErrorCount_;
    if (consecutiveErrors_ < 255) {
      ++consecutiveErrors_;
    }
    healthy_ = false;
    if (config_.maxConsecutiveErrors > 0 &&
        consecutiveErrors_ >= config_.maxConsecutiveErrors) {
      return attemptRecovery_(now);
    }
    return false;
  }

  consecutiveErrors_ = 0;
  healthy_ = true;

  bool emitted = false;

  if (err == RC522Error::Ok) {
    lastSeenMs_ = now;

    if (!cardPresent_) {
      cardPresent_ = true;
      currentUid_ = uid;

      if (isCooldownBlocked_(uid, now)) {
        ++suppressedCount_;
      } else {
        lastTappedUid_ = uid;
        lastTappedMs_ = now;
        hasLastTapped_ = true;
        ++tapCount_;
        emitEvent_(RC522EventType::CardTapped, uid, now);
        emitted = true;
      }
    } else if (!uid.equals(currentUid_)) {
      if (config_.emitRemoveEvent) {
        emitEvent_(RC522EventType::CardRemoved, currentUid_, now);
        emitted = true;
      }

      currentUid_ = uid;

      if (isCooldownBlocked_(uid, now)) {
        ++suppressedCount_;
      } else {
        lastTappedUid_ = uid;
        lastTappedMs_ = now;
        hasLastTapped_ = true;
        ++tapCount_;
        emitEvent_(RC522EventType::CardTapped, uid, now);
        emitted = true;
      }
    }
  } else {
    if (cardPresent_ &&
        static_cast<uint32_t>(now - lastSeenMs_) >= config_.cardRemoveTimeoutMs) {
      if (config_.emitRemoveEvent) {
        emitEvent_(RC522EventType::CardRemoved, currentUid_, now);
        emitted = true;
      }
      cardPresent_ = false;
      currentUid_.clear();
    }

    if (!cardPresent_ &&
        config_.healthCheckIntervalMs > 0 &&
        static_cast<uint32_t>(now - lastHealthCheckMs_) >= config_.healthCheckIntervalMs) {
      lastHealthCheckMs_ = now;
      if (!hw_.checkHealth()) {
        ++hardwareErrorCount_;
        healthy_ = false;
        if (attemptRecovery_(now)) {
          emitted = true;
        }
      }
    }
  }

  return emitted;
}

bool RC522Reader::pollEvent(RC522CardEvent &out) {
  if (eventCount_ == 0) {
    return false;
  }
  out = events_[eventHead_];
  eventHead_ = (eventHead_ + 1) % EVENT_QUEUE_SIZE;
  --eventCount_;
  return true;
}

bool RC522Reader::peekRecentEvent(size_t chronologicalIndex, RC522CardEvent &out) const {
  if (chronologicalIndex >= lastTickEventCount_ || chronologicalIndex >= eventCount_) {
    return false;
  }
  const size_t offsetFromTail = lastTickEventCount_ - chronologicalIndex;
  const size_t idx = (eventTail_ + EVENT_QUEUE_SIZE - offsetFromTail) % EVENT_QUEUE_SIZE;
  out = events_[idx];
  return true;
}

RC522Status RC522Reader::getStatus() const {
  RC522Status st;
  st.readerId = readerIdBuf_;
  st.ready = hw_.isReady();
  st.healthy = healthy_;
  st.cardPresent = cardPresent_;
  st.firmwareVersion = hw_.getFirmwareVersion();
  st.lastError = hw_.getLastError();
  st.totalPolls = totalPolls_;
  st.tapCount = tapCount_;
  st.suppressedCount = suppressedCount_;
  st.hardwareErrorCount = hardwareErrorCount_;
  st.recoveryCount = recoveryCount_;
  st.lastPollMs = lastPollMs_;
  st.lastTapMs = lastTappedMs_;
  return st;
}

void RC522Reader::setAntennaGain(RC522RxGain gain) {
  config_.hardware.rxGain = gain;
  if (hw_.isReady()) {
    hw_.setAntennaGain(gain);
  }
}

void RC522Reader::setCooldowns(uint32_t sameCardCooldownMs, uint32_t globalCooldownMs) {
  config_.sameCardCooldownMs = sameCardCooldownMs;
  config_.globalCooldownMs = globalCooldownMs;
}

void RC522Reader::setCallback(RC522EventCallback cb, void *userData) {
  callback_ = cb;
  callbackUserData_ = userData;
}

void RC522Reader::clearEvents_() {
  for (size_t i = 0; i < EVENT_QUEUE_SIZE; ++i) {
    events_[i] = RC522CardEvent{};
  }
  eventHead_ = 0;
  eventTail_ = 0;
  eventCount_ = 0;
}

void RC522Reader::pushEvent_(const RC522CardEvent &event) {
  if (eventCount_ == EVENT_QUEUE_SIZE) {
    eventHead_ = (eventHead_ + 1) % EVENT_QUEUE_SIZE;
    --eventCount_;
  }
  events_[eventTail_] = event;
  eventTail_ = (eventTail_ + 1) % EVENT_QUEUE_SIZE;
  ++eventCount_;
}

void RC522Reader::emitEvent_(RC522EventType type, const RC522Uid &uid, uint32_t now) {
  RC522CardEvent ev;
  ev.type = type;
  memcpy(ev.readerId, readerIdBuf_, sizeof(ev.readerId));
  ev.uid = uid;
  ev.timestampMs = now;

  lastEvent_ = ev;
  pushEvent_(ev);
  if (lastTickEventCount_ < EVENT_QUEUE_SIZE) {
    ++lastTickEventCount_;
  }

  if (callback_ != nullptr) {
    callback_(ev, callbackUserData_);
  }
}

bool RC522Reader::isCooldownBlocked_(const RC522Uid &uid, uint32_t now) const {
  if (!hasLastTapped_) {
    return false;
  }
  const uint32_t elapsed = static_cast<uint32_t>(now - lastTappedMs_);
  if (config_.globalCooldownMs > 0 && elapsed < config_.globalCooldownMs) {
    return true;
  }
  if (config_.sameCardCooldownMs > 0 &&
      uid.equals(lastTappedUid_) &&
      elapsed < config_.sameCardCooldownMs) {
    return true;
  }
  return false;
}

bool RC522Reader::attemptRecovery_(uint32_t now) {
  lastRecoveryAttemptMs_ = now;
  hasAttemptedRecovery_ = true;
  consecutiveErrors_ = 0;
  cardPresent_ = false;
  currentUid_.clear();

  const RC522Error err = hw_.reinit();
  if (err == RC522Error::Ok) {
    healthy_ = true;
    ++recoveryCount_;
    lastHealthCheckMs_ = now;
    if (config_.emitRecoveryEvent) {
      RC522Uid emptyUid;
      emitEvent_(RC522EventType::HardwareRecovered, emptyUid, now);
      return true;
    }
    return false;
  }

  healthy_ = false;
  return false;
}
