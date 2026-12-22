#pragma once

#include <Arduino.h>
#include <driver/ledc.h>
#include <freertos/FreeRTOS.h>
#include <stdint.h>

//================WIFI & BACKEND API CONFIG===========
static constexpr const char* WIFI_SSID = "Hong Son 5G";
static constexpr const char* WIFI_PASSWORD = "16082000";
static constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 10000;

static constexpr const char* BACKEND_HOST = "192.168.1.97";
static constexpr uint16_t BACKEND_PORT = 5000;
static constexpr uint32_t BACKEND_CONNECT_TIMEOUT_MS = 5000;
static constexpr uint32_t BACKEND_RESPONSE_TIMEOUT_MS = 20000;  // Du thoi gian cho server chay OCR

//================SPOT HTTP & RETRY CONFIG============
static constexpr uint32_t SPOT_HTTP_CONNECT_TIMEOUT_MS = 2500;
static constexpr uint32_t SPOT_HTTP_TIMEOUT_MS = 3000;
static constexpr uint32_t SPOT_SYNC_RETRY_INTERVAL_MS = 5000;

//================HCSR04 SPOT CONFIG==================
struct SpotPinMapping {
  const char* spotId;
  int trigPin;
  int echoPin;
};

static constexpr SpotPinMapping SPOT_PIN_MAPPING[] = {
  {"A1", 1, 2},
  {"A2", 1, 38},
  {"A3", 1, 39},
};
static constexpr int NUM_SPOTS = sizeof(SPOT_PIN_MAPPING) / sizeof(SPOT_PIN_MAPPING[0]);
static constexpr int TOTAL_SLOTS = NUM_SPOTS;

//================RC522 RFID CONFIG===================
static constexpr int RFID_SCK_PIN        = 18;
static constexpr int RFID_MOSI_PIN       = 21;
static constexpr int RFID_MISO_PIN       = 42;
static constexpr int RFID_RST_SHARED_PIN = 48;

static constexpr uint32_t RFID_SPI_FREQ_HZ              = 4000000UL;
static constexpr uint32_t RFID_INTER_READER_DELAY_MS    = 25;
static constexpr bool     RFID_MULTIPLEX_ANTENNA        = true;  // Bat vi 2 module dat gan nhau (< 15 cm)
static constexpr uint32_t RFID_CARD_REMOVE_TIMEOUT_MS   = 300;
static constexpr uint32_t RFID_SAME_CARD_COOLDOWN_MS    = 2000;
static constexpr uint32_t RFID_GLOBAL_COOLDOWN_MS       = 300;
static constexpr uint32_t RFID_HEALTH_CHECK_INTERVAL_MS = 3000;

static constexpr UBaseType_t GATE_QUEUE_LEN = 4;

struct RfidPinMapping {
  const char* readerId;
  int csPin;
};

static constexpr RfidPinMapping RFID_PIN_MAPPING[] = {
  {"IN",  47},
  {"OUT", 3},
};
static constexpr int NUM_RFID_READERS = sizeof(RFID_PIN_MAPPING) / sizeof(RFID_PIN_MAPPING[0]);

//================OV7670 CAMERA CONFIG================
static constexpr uint8_t  CAMERA_JPEG_QUALITY     = 90;
static constexpr uint8_t  CAMERA_DENOISE_FRAMES   = 1;
static constexpr uint16_t CAMERA_WARMUP_MS        = 1500;
static constexpr uint32_t CAMERA_MUTEX_TIMEOUT_MS = 3000;

//================BUZZER & LED FEEDBACK CONFIG========
// Active High: GPIO 46 la strapping pin ESP32-S3, giu LOW khi nghi/boot.
// LED mac song song chung GPIO 46 qua Transistor NPN -> dat LED_PIN = -1.
// Neu muon tach rieng chan LED (vd GPIO 41), doi LED_PIN sang so chan tuong ung.
static constexpr int  BUZZER_PIN             = 46;
static constexpr int  LED_PIN                = -1;
static constexpr bool BUZZER_ENABLED_DEFAULT = true;
static constexpr bool LED_ENABLED_DEFAULT    = true;

static constexpr uint16_t FEEDBACK_BOOT_ON_MS           = 80;
static constexpr uint16_t FEEDBACK_CARD_TAP_ON_MS       = 120;
static constexpr uint8_t  FEEDBACK_SUCCESS_BEEPS        = 2;
static constexpr uint16_t FEEDBACK_SUCCESS_ON_MS        = 100;
static constexpr uint16_t FEEDBACK_SUCCESS_OFF_MS       = 100;
static constexpr uint16_t FEEDBACK_FAIL_ON_MS           = 700;
static constexpr uint16_t FEEDBACK_INTER_PATTERN_GAP_MS = 150;

//================SERVO BARRIER CONFIG================
// Dung LEDC_TIMER_1 / LEDC_CHANNEL_2 de khong dung LEDC_TIMER_0 / CHANNEL_0 (XCLK OV7670).
static constexpr int              SERVO_PIN             = 40;
static constexpr ledc_mode_t      SERVO_LEDC_MODE       = LEDC_LOW_SPEED_MODE;
static constexpr ledc_timer_t     SERVO_LEDC_TIMER      = LEDC_TIMER_1;
static constexpr ledc_channel_t   SERVO_LEDC_CHANNEL    = LEDC_CHANNEL_2;
static constexpr ledc_timer_bit_t SERVO_LEDC_RESOLUTION = LEDC_TIMER_14_BIT;
static constexpr uint32_t         SERVO_PWM_FREQ_HZ     = 50;
static constexpr uint32_t         SERVO_PERIOD_US       = 1000000UL / SERVO_PWM_FREQ_HZ;
static constexpr uint32_t         SERVO_MIN_PULSE_US    = 500;
static constexpr uint32_t         SERVO_MAX_PULSE_US    = 2400;
static constexpr int              SERVO_CLOSED_ANGLE    = 0;
static constexpr int              SERVO_OPEN_ANGLE      = 90;
static constexpr uint32_t         SERVO_OPEN_HOLD_MS    = 5000;
static constexpr uint32_t         SERVO_SETTLE_MS       = 700;

//================FREERTOS TASK CONFIG================
static constexpr BaseType_t  APP_TASK_CORE         = 1;
static constexpr uint32_t    RFID_TASK_STACK_SIZE  = 4096;
static constexpr UBaseType_t RFID_TASK_PRIORITY    = 2;
static constexpr uint32_t    SPOT_TASK_STACK_SIZE  = 8192;
static constexpr UBaseType_t SPOT_TASK_PRIORITY    = 1;
static constexpr uint32_t    GATE_TASK_STACK_SIZE  = 16384;
static constexpr UBaseType_t GATE_TASK_PRIORITY    = 1;
