#include "FeedbackModule.h"

#include <Arduino.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "Config.h"
#include "Logger.h"

namespace {

SemaphoreHandle_t  s_feedbackMutex  = nullptr;
esp_timer_handle_t s_feedbackTimer  = nullptr;

bool            s_buzzerEnabled    = BUZZER_ENABLED_DEFAULT;
bool            s_ledEnabled       = LED_ENABLED_DEFAULT;
bool            s_active           = false;
bool            s_pinHigh          = false;
bool            s_waitingGap       = false;
bool            s_hasPending       = false;
FeedbackPattern s_currentPattern   = FeedbackPattern::BootReady;
FeedbackPattern s_pendingPattern   = FeedbackPattern::BootReady;
uint8_t         s_remainingPulses  = 0;
uint16_t        s_onMs             = 0;
uint16_t        s_offMs            = 0;

struct PatternSpec {
  uint8_t  pulses;
  uint16_t onMs;
  uint16_t offMs;
};

PatternSpec specForPattern(FeedbackPattern pattern) {
  switch (pattern) {
    case FeedbackPattern::BootReady:
      return {1, FEEDBACK_BOOT_ON_MS, 0};
    case FeedbackPattern::CardTapped:
      return {1, FEEDBACK_CARD_TAP_ON_MS, 0};
    case FeedbackPattern::Success:
      return {FEEDBACK_SUCCESS_BEEPS, FEEDBACK_SUCCESS_ON_MS, FEEDBACK_SUCCESS_OFF_MS};
    case FeedbackPattern::Fail:
    default:
      return {1, FEEDBACK_FAIL_ON_MS, 0};
  }
}

bool anyOutputEnabledLocked() {
  const bool buzzerActive = (BUZZER_PIN >= 0) && s_buzzerEnabled;
  const bool ledActive    = (LED_PIN >= 0 && LED_PIN != BUZZER_PIN) && s_ledEnabled;
  return buzzerActive || ledActive;
}

void writeOutputsLocked(bool high) {
  if (BUZZER_PIN >= 0) {
    digitalWrite(BUZZER_PIN, (high && s_buzzerEnabled) ? HIGH : LOW);
  }
  if (LED_PIN >= 0 && LED_PIN != BUZZER_PIN) {
    digitalWrite(LED_PIN, (high && s_ledEnabled) ? HIGH : LOW);
  }
}

void resetStateLocked() {
  writeOutputsLocked(false);
  s_active          = false;
  s_pinHigh         = false;
  s_waitingGap      = false;
  s_remainingPulses = 0;
  s_onMs            = 0;
  s_offMs           = 0;
}

void stopTimerLocked() {
  if (s_feedbackTimer != nullptr) {
    esp_timer_stop(s_feedbackTimer);
  }
}

void startPatternLocked(FeedbackPattern pattern) {
  const PatternSpec spec = specForPattern(pattern);
  if (!anyOutputEnabledLocked() || spec.pulses == 0 || spec.onMs == 0) {
    resetStateLocked();
    s_hasPending = false;
    return;
  }

  s_currentPattern  = pattern;
  s_active          = true;
  s_waitingGap      = false;
  s_pinHigh         = true;
  s_remainingPulses = spec.pulses;
  s_onMs            = spec.onMs;
  s_offMs           = spec.offMs;

  writeOutputsLocked(true);

  const uint64_t onUs = static_cast<uint64_t>(s_onMs) * 1000ULL;
  if (s_feedbackTimer == nullptr || esp_timer_start_once(s_feedbackTimer, onUs) != ESP_OK) {
    resetStateLocked();
  }
}

void onFeedbackTimer(void* /*arg*/) {
  const bool locked =
      (s_feedbackMutex != nullptr && xSemaphoreTake(s_feedbackMutex, portMAX_DELAY) == pdTRUE);

  if (s_waitingGap) {
    s_waitingGap = false;
    if (s_hasPending) {
      const FeedbackPattern next = s_pendingPattern;
      s_hasPending               = false;
      startPatternLocked(next);
    } else {
      resetStateLocked();
    }
  } else if (s_pinHigh) {
    writeOutputsLocked(false);
    s_pinHigh = false;
    if (s_remainingPulses > 0) {
      --s_remainingPulses;
    }

    if (s_remainingPulses > 0 && anyOutputEnabledLocked()) {
      const uint16_t offMs = (s_offMs > 0) ? s_offMs : 1U;
      const uint64_t offUs = static_cast<uint64_t>(offMs) * 1000ULL;
      if (s_feedbackTimer == nullptr || esp_timer_start_once(s_feedbackTimer, offUs) != ESP_OK) {
        resetStateLocked();
        s_hasPending = false;
      }
    } else if (s_hasPending && anyOutputEnabledLocked()) {
      s_waitingGap         = true;
      const uint64_t gapUs = static_cast<uint64_t>(FEEDBACK_INTER_PATTERN_GAP_MS) * 1000ULL;
      if (s_feedbackTimer == nullptr || esp_timer_start_once(s_feedbackTimer, gapUs) != ESP_OK) {
        const FeedbackPattern next = s_pendingPattern;
        s_hasPending               = false;
        s_waitingGap               = false;
        startPatternLocked(next);
      }
    } else {
      resetStateLocked();
      s_hasPending = false;
    }
  } else {
    if (!anyOutputEnabledLocked() || s_remainingPulses == 0) {
      resetStateLocked();
      s_hasPending = false;
    } else {
      writeOutputsLocked(true);
      s_pinHigh = true;
      const uint64_t onUs = static_cast<uint64_t>(s_onMs) * 1000ULL;
      if (s_feedbackTimer == nullptr || esp_timer_start_once(s_feedbackTimer, onUs) != ESP_OK) {
        resetStateLocked();
        s_hasPending = false;
      }
    }
  }

  if (locked) {
    xSemaphoreGive(s_feedbackMutex);
  }
}

}  // namespace

bool initFeedback() {
  if (s_feedbackMutex == nullptr) {
    s_feedbackMutex = xSemaphoreCreateMutex();
    if (s_feedbackMutex == nullptr) {
      LOG_E("FDBK", "Khong tao duoc feedbackMutex");
      return false;
    }
  }

  if (BUZZER_PIN >= 0) {
    pinMode(BUZZER_PIN, OUTPUT);
    digitalWrite(BUZZER_PIN, LOW);
  }
  if (LED_PIN >= 0 && LED_PIN != BUZZER_PIN) {
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LOW);
  }

  if (s_feedbackTimer == nullptr) {
    esp_timer_create_args_t timerArgs = {};
    timerArgs.callback                = &onFeedbackTimer;
    timerArgs.arg                     = nullptr;
    timerArgs.dispatch_method         = ESP_TIMER_TASK;
    timerArgs.name                    = "feedback_tmr";

    const esp_err_t err = esp_timer_create(&timerArgs, &s_feedbackTimer);
    if (err != ESP_OK) {
      s_feedbackTimer = nullptr;
      LOG_E("FDBK", "LOI esp_timer_create cho Feedback: %s", esp_err_to_name(err));
      return false;
    }
  }

  if (LED_PIN >= 0 && LED_PIN != BUZZER_PIN) {
    LOG_I("FDBK", "Buzzer (GPIO %d) + LED (GPIO %d) san sang (Active-High)", BUZZER_PIN, LED_PIN);
  } else {
    LOG_I("FDBK", "Buzzer + LED dung chung GPIO %d san sang (Active-High, qua NPN)", BUZZER_PIN);
  }
  return true;
}

void playFeedback(FeedbackPattern pattern) {
  if (s_feedbackMutex == nullptr) {
    return;
  }

  if (xSemaphoreTake(s_feedbackMutex, portMAX_DELAY) != pdTRUE) {
    return;
  }

  const bool isResultPattern =
      (pattern == FeedbackPattern::Success || pattern == FeedbackPattern::Fail);
  if (s_active && s_currentPattern == FeedbackPattern::CardTapped && isResultPattern) {
    s_hasPending     = true;
    s_pendingPattern = pattern;
    xSemaphoreGive(s_feedbackMutex);
    return;
  }

  stopTimerLocked();
  s_hasPending = false;
  s_waitingGap = false;
  startPatternLocked(pattern);

  xSemaphoreGive(s_feedbackMutex);
}

void setBuzzerEnabled(bool enabled) {
  if (s_feedbackMutex == nullptr) {
    s_buzzerEnabled = enabled;
    return;
  }
  if (xSemaphoreTake(s_feedbackMutex, portMAX_DELAY) == pdTRUE) {
    s_buzzerEnabled = enabled;
    if (!enabled && BUZZER_PIN >= 0) {
      digitalWrite(BUZZER_PIN, LOW);
    }
    if (!anyOutputEnabledLocked()) {
      stopTimerLocked();
      resetStateLocked();
      s_hasPending = false;
    }
    xSemaphoreGive(s_feedbackMutex);
  }
}

void setLedEnabled(bool enabled) {
  if (s_feedbackMutex == nullptr) {
    s_ledEnabled = enabled;
    return;
  }
  if (xSemaphoreTake(s_feedbackMutex, portMAX_DELAY) == pdTRUE) {
    s_ledEnabled = enabled;
    if (!enabled && LED_PIN >= 0 && LED_PIN != BUZZER_PIN) {
      digitalWrite(LED_PIN, LOW);
    }
    if (!anyOutputEnabledLocked()) {
      stopTimerLocked();
      resetStateLocked();
      s_hasPending = false;
    }
    xSemaphoreGive(s_feedbackMutex);
  }
}

bool isBuzzerEnabled() {
  if (s_feedbackMutex == nullptr) {
    return s_buzzerEnabled;
  }
  bool enabled = s_buzzerEnabled;
  if (xSemaphoreTake(s_feedbackMutex, portMAX_DELAY) == pdTRUE) {
    enabled = s_buzzerEnabled;
    xSemaphoreGive(s_feedbackMutex);
  }
  return enabled;
}

bool isLedEnabled() {
  if (s_feedbackMutex == nullptr) {
    return s_ledEnabled;
  }
  bool enabled = s_ledEnabled;
  if (xSemaphoreTake(s_feedbackMutex, portMAX_DELAY) == pdTRUE) {
    enabled = s_ledEnabled;
    xSemaphoreGive(s_feedbackMutex);
  }
  return enabled;
}
