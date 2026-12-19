#include "RC522Manager.h"

#include <Arduino.h>
#include <string.h>

RC522Manager::RC522Manager(uint32_t interReaderDelayMs, bool multiplexAntenna)
    : interReaderDelayMs_(interReaderDelayMs), multiplexAntenna_(multiplexAntenna) {}

bool RC522Manager::addReader(RC522Reader *reader) {
  if (reader == nullptr || count_ >= MAX_READERS) {
    return false;
  }
  for (size_t i = 0; i < count_; ++i) {
    if (readers_[i] == reader) {
      return false;
    }
  }
  readers_[count_++] = reader;
  if (multiplexAntenna_ && reader->isReady()) {
    reader->hardware().setAntennaOn(false);
  }
  return true;
}

void RC522Manager::clear() {
  for (size_t i = 0; i < count_; ++i) {
    readers_[i] = nullptr;
  }
  count_ = 0;
  nextIndex_ = 0;
  pollCursor_ = 0;
  lastScanMs_ = 0;
  hasScanned_ = false;
}

RC522Reader *RC522Manager::getReader(size_t index) const {
  if (index >= count_) {
    return nullptr;
  }
  return readers_[index];
}

RC522Reader *RC522Manager::findReader(const char *readerId) const {
  if (readerId == nullptr) {
    return nullptr;
  }
  for (size_t i = 0; i < count_; ++i) {
    if (readers_[i] != nullptr && strcmp(readers_[i]->getReaderId(), readerId) == 0) {
      return readers_[i];
    }
  }
  return nullptr;
}

void RC522Manager::setMultiplexAntenna(bool enable) {
  multiplexAntenna_ = enable;
  for (size_t i = 0; i < count_; ++i) {
    if (readers_[i] != nullptr && readers_[i]->isReady()) {
      readers_[i]->hardware().setAntennaOn(!enable);
    }
  }
}

void RC522Manager::setCallback(RC522EventCallback cb, void *userData) {
  callback_ = cb;
  callbackUserData_ = userData;
}

RC522Reader *RC522Manager::update() {
  if (count_ == 0) {
    return nullptr;
  }

  const uint32_t now = millis();
  if (hasScanned_ && static_cast<uint32_t>(now - lastScanMs_) < interReaderDelayMs_) {
    return nullptr;
  }

  RC522Reader *reader = readers_[nextIndex_];
  nextIndex_ = (nextIndex_ + 1) % count_;
  lastScanMs_ = now;
  hasScanned_ = true;

  if (reader == nullptr) {
    return nullptr;
  }

  if (multiplexAntenna_ && reader->isReady()) {
    reader->hardware().setAntennaOn(true);
    delayMicroseconds(500);
  }

  const bool emitted = reader->sampleNow();

  if (multiplexAntenna_ && reader->isReady()) {
    reader->hardware().setAntennaOn(false);
  }

  if (emitted) {
    if (callback_ != nullptr) {
      const uint8_t tickEvents = reader->getLastTickEventCount();
      if (tickEvents > 0) {
        for (uint8_t i = 0; i < tickEvents; ++i) {
          RC522CardEvent ev;
          if (reader->peekRecentEvent(i, ev)) {
            callback_(ev, callbackUserData_);
          }
        }
      } else {
        callback_(reader->getLastEvent(), callbackUserData_);
      }
    }
    return reader;
  }

  return nullptr;
}

bool RC522Manager::pollEvent(RC522CardEvent &out) {
  if (count_ == 0) {
    return false;
  }
  for (size_t offset = 0; offset < count_; ++offset) {
    const size_t idx = (pollCursor_ + offset) % count_;
    if (readers_[idx] != nullptr && readers_[idx]->pollEvent(out)) {
      pollCursor_ = (idx + 1) % count_;
      return true;
    }
  }
  return false;
}
