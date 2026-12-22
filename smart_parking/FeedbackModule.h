#pragma once

#include <stdint.h>

enum class FeedbackPattern : uint8_t {
  BootReady = 0,
  CardTapped,
  Success,
  Fail,
};

/**
 * @brief Initialize buzzer/LED GPIO pins (LOW) and the non-blocking esp_timer.
 */
bool initFeedback();

/**
 * @brief Play a buzzer + LED feedback pattern without blocking the calling task.
 *        If Success/Fail arrives while CardTapped is still playing, it is queued
 *        and starts automatically after CardTapped finishes + inter-pattern gap.
 */
void playFeedback(FeedbackPattern pattern);

void setBuzzerEnabled(bool enabled);
void setLedEnabled(bool enabled);
bool isBuzzerEnabled();
bool isLedEnabled();
