#include "ServoModule.h"

#include <Arduino.h>
#include <driver/ledc.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "Config.h"
#include "Logger.h"

namespace {

enum class ServoPhase : uint8_t {
  Released = 0,  // Da dong va ngat xung PWM (khong rung, khong nong)
  Open,          // Dang giu mo, cho het thoi gian giu
  Closing,       // Dang quay ve vi tri dong, cho on dinh roi ngat xung
};

SemaphoreHandle_t  s_servoMutex     = nullptr;
esp_timer_handle_t s_servoTimer     = nullptr;
bool               s_servoReady     = false;
ServoPhase         s_servoPhase     = ServoPhase::Released;
uint32_t           s_servoOpenCount = 0;

uint32_t servoAngleToDuty(int angle) {
  if (angle < 0) angle = 0;
  if (angle > 180) angle = 180;
  const uint32_t pulseUs =
      SERVO_MIN_PULSE_US +
      static_cast<uint32_t>(angle) * (SERVO_MAX_PULSE_US - SERVO_MIN_PULSE_US) / 180U;
  const uint32_t maxDuty = (1UL << SERVO_LEDC_RESOLUTION);
  return static_cast<uint32_t>((static_cast<uint64_t>(pulseUs) * maxDuty) / SERVO_PERIOD_US);
}

void servoWriteDutyRaw(uint32_t duty) {
  ledc_set_duty(SERVO_LEDC_MODE, SERVO_LEDC_CHANNEL, duty);
  ledc_update_duty(SERVO_LEDC_MODE, SERVO_LEDC_CHANNEL);
}

void servoRestartTimerLocked(uint32_t delayMs) {
  if (s_servoTimer == nullptr) {
    return;
  }
  esp_timer_stop(s_servoTimer);
  esp_timer_start_once(s_servoTimer, static_cast<uint64_t>(delayMs) * 1000ULL);
}

void onServoTimer(void* /*arg*/) {
  const bool locked =
      (s_servoMutex != nullptr && xSemaphoreTake(s_servoMutex, portMAX_DELAY) == pdTRUE);

  if (s_servoPhase == ServoPhase::Open) {
    servoWriteDutyRaw(servoAngleToDuty(SERVO_CLOSED_ANGLE));
    s_servoPhase = ServoPhase::Closing;
    servoRestartTimerLocked(SERVO_SETTLE_MS);
  } else if (s_servoPhase == ServoPhase::Closing) {
    servoWriteDutyRaw(0);
    s_servoPhase = ServoPhase::Released;
  }

  if (locked) {
    xSemaphoreGive(s_servoMutex);
  }
}

}  // namespace

bool initServo() {
  if (s_servoMutex == nullptr) {
    s_servoMutex = xSemaphoreCreateMutex();
    if (s_servoMutex == nullptr) {
      LOG_E("SERV", "Khong tao duoc servoMutex");
      return false;
    }
  }

  ledc_timer_config_t timerCfg = {};
  timerCfg.speed_mode          = SERVO_LEDC_MODE;
  timerCfg.duty_resolution     = SERVO_LEDC_RESOLUTION;
  timerCfg.timer_num           = SERVO_LEDC_TIMER;
  timerCfg.freq_hz             = SERVO_PWM_FREQ_HZ;
  timerCfg.clk_cfg             = LEDC_AUTO_CLK;
  esp_err_t err                = ledc_timer_config(&timerCfg);
  if (err != ESP_OK) {
    LOG_E("SERV", "LOI ledc_timer_config (TIMER_1, 50 Hz): %s", esp_err_to_name(err));
    return false;
  }

  ledc_channel_config_t chCfg = {};
  chCfg.gpio_num              = SERVO_PIN;
  chCfg.speed_mode            = SERVO_LEDC_MODE;
  chCfg.channel               = SERVO_LEDC_CHANNEL;
  chCfg.intr_type             = LEDC_INTR_DISABLE;
  chCfg.timer_sel             = SERVO_LEDC_TIMER;
  chCfg.duty                  = servoAngleToDuty(SERVO_CLOSED_ANGLE);
  chCfg.hpoint                = 0;
  err                         = ledc_channel_config(&chCfg);
  if (err != ESP_OK) {
    LOG_E("SERV", "LOI ledc_channel_config (GPIO %d, CHANNEL_2): %s",
          SERVO_PIN, esp_err_to_name(err));
    return false;
  }

  if (s_servoTimer == nullptr) {
    esp_timer_create_args_t timerArgs = {};
    timerArgs.callback                = &onServoTimer;
    timerArgs.arg                     = nullptr;
    timerArgs.dispatch_method         = ESP_TIMER_TASK;
    timerArgs.name                    = "servo_tmr";
    err                               = esp_timer_create(&timerArgs, &s_servoTimer);
    if (err != ESP_OK) {
      s_servoTimer = nullptr;
      LOG_E("SERV", "LOI esp_timer_create cho Servo: %s", esp_err_to_name(err));
      return false;
    }
  }

  s_servoReady = true;
  if (xSemaphoreTake(s_servoMutex, portMAX_DELAY) == pdTRUE) {
    s_servoPhase = ServoPhase::Closing;
    servoRestartTimerLocked(SERVO_SETTLE_MS);
    xSemaphoreGive(s_servoMutex);
  }

  LOG_I("SERV",
        "Servo thanh chan san sang (GPIO %d, 50 Hz, TIMER_1/CH_2) | dong=%d do, mo=%d do, giu=%lu ms",
        SERVO_PIN, SERVO_CLOSED_ANGLE, SERVO_OPEN_ANGLE,
        static_cast<unsigned long>(SERVO_OPEN_HOLD_MS));
  return true;
}

void openGateBarrier(const char* reason) {
  if (!s_servoReady) {
    LOG_W("SERV", "Bo qua mo thanh chan (%s): servo chua khoi tao", reason ? reason : "N/A");
    return;
  }

  uint32_t openCount = 0;
  bool     extended  = false;
  if (s_servoMutex != nullptr && xSemaphoreTake(s_servoMutex, portMAX_DELAY) == pdTRUE) {
    extended = (s_servoPhase == ServoPhase::Open);
    servoWriteDutyRaw(servoAngleToDuty(SERVO_OPEN_ANGLE));
    s_servoPhase = ServoPhase::Open;
    servoRestartTimerLocked(SERVO_OPEN_HOLD_MS);
    openCount = ++s_servoOpenCount;
    xSemaphoreGive(s_servoMutex);
  }

  LOG_I("SERV", "%s thanh chan (%s) -> %d do, tu dong dong sau %lu ms | lan mo #%lu",
        extended ? "Gia han MO" : "MO",
        reason ? reason : "N/A",
        SERVO_OPEN_ANGLE,
        static_cast<unsigned long>(SERVO_OPEN_HOLD_MS),
        static_cast<unsigned long>(openCount));
}

void closeGateBarrierNow(const char* reason) {
  if (!s_servoReady) {
    return;
  }

  if (s_servoMutex != nullptr && xSemaphoreTake(s_servoMutex, portMAX_DELAY) == pdTRUE) {
    servoWriteDutyRaw(servoAngleToDuty(SERVO_CLOSED_ANGLE));
    s_servoPhase = ServoPhase::Closing;
    servoRestartTimerLocked(SERVO_SETTLE_MS);
    xSemaphoreGive(s_servoMutex);
  }

  LOG_I("SERV", "DONG thanh chan ngay (%s) -> %d do",
        reason ? reason : "N/A", SERVO_CLOSED_ANGLE);
}
