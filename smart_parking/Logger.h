#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <stdarg.h>
#include <stdio.h>

#define LOG_LEVEL_NONE  0
#define LOG_LEVEL_ERROR 1
#define LOG_LEVEL_WARN  2
#define LOG_LEVEL_INFO  3
#define LOG_LEVEL_DEBUG 4

#ifndef LOG_LEVEL
#define LOG_LEVEL LOG_LEVEL_DEBUG
#endif

#ifndef LOG_BUFFER_SIZE
#define LOG_BUFFER_SIZE 256
#endif

#ifndef LOG_MUTEX_TIMEOUT_MS
#define LOG_MUTEX_TIMEOUT_MS 200
#endif

namespace logger_detail {

/**
 * @brief Single shared Serial mutex instance across translation units.
 */
inline SemaphoreHandle_t &serialMutex() {
  static SemaphoreHandle_t mtx = nullptr;
  return mtx;
}

}  // namespace logger_detail

/**
 * @brief Initialize the Serial mutex for FreeRTOS multi-task logging.
 * @return true if mutex is ready, false if creation failed.
 */
inline bool loggerInit() {
  SemaphoreHandle_t &mtx = logger_detail::serialMutex();
  if (mtx == nullptr) {
    mtx = xSemaphoreCreateMutex();
  }
  return mtx != nullptr;
}

inline void logPrintf(char levelChar, const char *tag, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

/**
 * @brief Format and print a timestamped log line safely across FreeRTOS tasks.
 */
inline void logPrintf(char levelChar, const char *tag, const char *fmt, ...) {
  if (xPortInIsrContext()) {
    return;
  }

  char msgBuf[LOG_BUFFER_SIZE];
  va_list args;
  va_start(args, fmt);
  vsnprintf(msgBuf, sizeof(msgBuf), fmt, args);
  va_end(args);

  const unsigned long nowMs = static_cast<unsigned long>(millis());
  const char *safeTag = (tag != nullptr) ? tag : "LOG";

  SemaphoreHandle_t mtx = logger_detail::serialMutex();
  if (mtx == nullptr) {
    Serial.printf("[%9lu ms][%c][%-4s] %s\n", nowMs, levelChar, safeTag, msgBuf);
    return;
  }

  if (xSemaphoreTake(mtx, pdMS_TO_TICKS(LOG_MUTEX_TIMEOUT_MS)) == pdTRUE) {
    Serial.printf("[%9lu ms][%c][%-4s] %s\n", nowMs, levelChar, safeTag, msgBuf);
    xSemaphoreGive(mtx);
  }
}

#if LOG_LEVEL >= LOG_LEVEL_ERROR
#define LOG_E(tag, fmt, ...) logPrintf('E', tag, fmt, ##__VA_ARGS__)
#else
#define LOG_E(tag, fmt, ...) ((void)0)
#endif

#if LOG_LEVEL >= LOG_LEVEL_WARN
#define LOG_W(tag, fmt, ...) logPrintf('W', tag, fmt, ##__VA_ARGS__)
#else
#define LOG_W(tag, fmt, ...) ((void)0)
#endif

#if LOG_LEVEL >= LOG_LEVEL_INFO
#define LOG_I(tag, fmt, ...) logPrintf('I', tag, fmt, ##__VA_ARGS__)
#else
#define LOG_I(tag, fmt, ...) ((void)0)
#endif

#if LOG_LEVEL >= LOG_LEVEL_DEBUG
#define LOG_D(tag, fmt, ...) logPrintf('D', tag, fmt, ##__VA_ARGS__)
#else
#define LOG_D(tag, fmt, ...) ((void)0)
#endif
