#pragma once

#include <Arduino.h>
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

//================FREERTOS TASK CONFIG================
static constexpr BaseType_t  APP_TASK_CORE         = 1;
static constexpr uint32_t    RFID_TASK_STACK_SIZE  = 4096;
static constexpr UBaseType_t RFID_TASK_PRIORITY    = 2;
static constexpr uint32_t    SPOT_TASK_STACK_SIZE  = 8192;
static constexpr UBaseType_t SPOT_TASK_PRIORITY    = 1;
static constexpr uint32_t    GATE_TASK_STACK_SIZE  = 16384;
static constexpr UBaseType_t GATE_TASK_PRIORITY    = 1;
