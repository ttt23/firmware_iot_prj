#pragma once

#include <stddef.h>
#include <stdint.h>
#include "RC522Reader.h"

/**
 * @brief Round-robin scheduler for multiple RC522 readers sharing an SPI bus.
 *
 * Ensures only one CS line is active at a time, and optionally multiplexes
 * RF antennas so closely placed readers do not interfere with each other.
 */
class RC522Manager {
 public:
  static constexpr size_t MAX_READERS = 4;

  explicit RC522Manager(uint32_t interReaderDelayMs = 25, bool multiplexAntenna = false);

  bool addReader(RC522Reader *reader);
  void clear();

  size_t count() const { return count_; }
  RC522Reader *getReader(size_t index) const;
  RC522Reader *findReader(const char *readerId) const;

  void setInterReaderDelayMs(uint32_t delayMs) { interReaderDelayMs_ = delayMs; }
  uint32_t getInterReaderDelayMs() const { return interReaderDelayMs_; }

  void setMultiplexAntenna(bool enable);
  bool getMultiplexAntenna() const { return multiplexAntenna_; }

  void setCallback(RC522EventCallback cb, void *userData = nullptr);

  /**
   * @brief Poll next reader in round-robin order if `interReaderDelayMs` has elapsed.
   * @return Pointer to the RC522Reader that emitted an event on this tick, or nullptr.
   */
  RC522Reader *update();

  /**
   * @brief Pop the next pending event from any registered reader.
   */
  bool pollEvent(RC522CardEvent &out);

 private:
  RC522Reader *readers_[MAX_READERS] = {};
  size_t count_ = 0;
  size_t nextIndex_ = 0;
  size_t pollCursor_ = 0;
  uint32_t interReaderDelayMs_ = 25;
  bool multiplexAntenna_ = false;
  uint32_t lastScanMs_ = 0;
  bool hasScanned_ = false;

  RC522EventCallback callback_ = nullptr;
  void *callbackUserData_ = nullptr;
};
