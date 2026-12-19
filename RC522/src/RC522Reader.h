#pragma once

#include <stddef.h>
#include <stdint.h>
#include "RC522Hardware.h"
#include "RC522Types.h"

/**
 * @brief Non-blocking RFID reader controller with card-presence FSM,
 *        hold suppression, cooldown filtering, and automatic self-recovery.
 */
class RC522Reader {
 public:
  static constexpr size_t EVENT_QUEUE_SIZE = 4;

  RC522Reader() = default;

  RC522Error begin(const RC522ReaderConfig &config);
  void end();
  void reset();
  RC522Error reinit();

  bool isReady() const { return hw_.isReady(); }
  bool isHealthy() const { return healthy_; }
  bool isCardPresent() const { return cardPresent_; }

  /**
   * @brief Non-blocking periodic poll gated by `config.pollIntervalMs`.
   * @return true if at least one event was emitted on this call.
   */
  bool update();

  /**
   * @brief Perform one immediate poll + FSM evaluation step.
   *        Used by RC522Manager for deterministic round-robin scheduling.
   * @return true if at least one event was emitted on this call.
   */
  bool sampleNow();

  bool pollEvent(RC522CardEvent &out);
  bool hasPendingEvents() const { return eventCount_ > 0; }
  size_t pendingEventCount() const { return eventCount_; }
  const RC522CardEvent &getLastEvent() const { return lastEvent_; }
  uint8_t getLastTickEventCount() const { return lastTickEventCount_; }
  bool peekRecentEvent(size_t chronologicalIndex, RC522CardEvent &out) const;

  const char *getReaderId() const { return readerIdBuf_; }
  const RC522Uid &getCurrentUid() const { return currentUid_; }
  RC522Status getStatus() const;

  void setAntennaGain(RC522RxGain gain);
  void setCooldowns(uint32_t sameCardCooldownMs, uint32_t globalCooldownMs);
  void setCallback(RC522EventCallback cb, void *userData = nullptr);

  RC522Hardware &hardware() { return hw_; }
  const RC522Hardware &hardware() const { return hw_; }

 private:
  void clearEvents_();
  void pushEvent_(const RC522CardEvent &event);
  void emitEvent_(RC522EventType type, const RC522Uid &uid, uint32_t now);
  bool isCooldownBlocked_(const RC522Uid &uid, uint32_t now) const;
  bool attemptRecovery_(uint32_t now);

  RC522Hardware hw_;
  RC522ReaderConfig config_;
  char readerIdBuf_[RC522CardEvent::MAX_READER_ID_LEN] = {};

  bool initialized_ = false;
  bool healthy_ = false;
  bool cardPresent_ = false;
  bool hasPolled_ = false;
  bool hasLastTapped_ = false;
  bool hasAttemptedRecovery_ = false;

  RC522Uid currentUid_;
  RC522Uid lastTappedUid_;
  RC522CardEvent lastEvent_;
  RC522CardEvent events_[EVENT_QUEUE_SIZE] = {};
  size_t eventHead_ = 0;
  size_t eventTail_ = 0;
  size_t eventCount_ = 0;
  uint8_t lastTickEventCount_ = 0;

  uint32_t lastPollMs_ = 0;
  uint32_t lastSeenMs_ = 0;
  uint32_t lastTappedMs_ = 0;
  uint32_t lastHealthCheckMs_ = 0;
  uint32_t lastRecoveryAttemptMs_ = 0;

  uint8_t consecutiveErrors_ = 0;
  uint32_t totalPolls_ = 0;
  uint32_t tapCount_ = 0;
  uint32_t suppressedCount_ = 0;
  uint32_t hardwareErrorCount_ = 0;
  uint32_t recoveryCount_ = 0;

  RC522EventCallback callback_ = nullptr;
  void *callbackUserData_ = nullptr;
};
