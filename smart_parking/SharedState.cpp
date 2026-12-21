#include "SharedState.h"

#include "Config.h"
#include "Logger.h"
#include "RC522.h"

QueueHandle_t gateInQueue  = nullptr;
QueueHandle_t gateOutQueue = nullptr;

SemaphoreHandle_t cameraMutex = nullptr;
SemaphoreHandle_t slotMutex   = nullptr;

int emptySlots = TOTAL_SLOTS;

bool initSharedState() {
  emptySlots = TOTAL_SLOTS;

  if (slotMutex == nullptr) {
    slotMutex = xSemaphoreCreateMutex();
  }
  if (slotMutex == nullptr) {
    LOG_E("SLOT", "Khong tao duoc slotMutex");
    return false;
  }

  if (cameraMutex == nullptr) {
    cameraMutex = xSemaphoreCreateMutex();
  }
  if (cameraMutex == nullptr) {
    LOG_E("CAM", "Khong tao duoc cameraMutex");
    return false;
  }

  if (gateInQueue == nullptr) {
    gateInQueue = xQueueCreate(GATE_QUEUE_LEN, sizeof(RC522CardEvent));
  }
  if (gateOutQueue == nullptr) {
    gateOutQueue = xQueueCreate(GATE_QUEUE_LEN, sizeof(RC522CardEvent));
  }
  if (gateInQueue == nullptr || gateOutQueue == nullptr) {
    LOG_E("SYS", "Khong tao duoc gateInQueue / gateOutQueue");
    return false;
  }

  return true;
}
