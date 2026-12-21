#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

extern QueueHandle_t gateInQueue;
extern QueueHandle_t gateOutQueue;

extern SemaphoreHandle_t cameraMutex;
extern SemaphoreHandle_t slotMutex;

extern int emptySlots;

/**
 * @brief Initialize shared queues, mutexes, and emptySlots counter.
 * @return true if all RTOS synchronization primitives were created successfully.
 */
bool initSharedState();
