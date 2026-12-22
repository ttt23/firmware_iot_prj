#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "CameraModule.h"
#include "Config.h"
#include "FeedbackModule.h"
#include "GateTask.h"
#include "Logger.h"
#include "NetworkApi.h"
#include "ServoModule.h"
#include "SharedState.h"
#include "SpotTask.h"

void setup() {
  Serial.begin(115200);
  delay(500);
  if (!loggerInit()) {
    Serial.println("[WARN] Khong tao duoc Serial mutex, fallback in truc tiep.");
  }

  LOG_I("SYS", "Khoi dong smart_parking...");

  if (!initSharedState()) {
    LOG_E("SYS", "Khoi tao SharedState that bai");
    return;
  }

  initFeedback();
  initSpots();
  initRfid();
  initCamera();
  initServo();
  initWiFi();

  if (xTaskCreatePinnedToCore(
          rfidScanTask, "rfidScanTask", RFID_TASK_STACK_SIZE, nullptr, RFID_TASK_PRIORITY, nullptr, APP_TASK_CORE) != pdPASS) {
    LOG_E("SYS", "Khong tao duoc rfidScanTask");
  }
  if (xTaskCreatePinnedToCore(
          spotTask, "spotTask", SPOT_TASK_STACK_SIZE, nullptr, SPOT_TASK_PRIORITY, nullptr, APP_TASK_CORE) != pdPASS) {
    LOG_E("SYS", "Khong tao duoc spotTask");
  }
  if (xTaskCreatePinnedToCore(
          gateInTask, "gateInTask", GATE_TASK_STACK_SIZE, nullptr, GATE_TASK_PRIORITY, nullptr, APP_TASK_CORE) != pdPASS) {
    LOG_E("SYS", "Khong tao duoc gateInTask");
  }
  if (xTaskCreatePinnedToCore(
          gateOutTask, "gateOutTask", GATE_TASK_STACK_SIZE, nullptr, GATE_TASK_PRIORITY, nullptr, APP_TASK_CORE) != pdPASS) {
    LOG_E("SYS", "Khong tao duoc gateOutTask");
  }

  LOG_I("SYS", "Da khoi chay 4 task tren Core %d: rfidScanTask, spotTask, gateInTask, gateOutTask",
        static_cast<int>(APP_TASK_CORE));
  playFeedback(FeedbackPattern::BootReady);
}

void loop() {
  vTaskDelete(NULL);
}
