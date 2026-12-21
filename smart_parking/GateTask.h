#pragma once

/**
 * @brief Initialize shared SPI bus and both RC522 readers (IN / OUT).
 */
bool initRfid();

/**
 * @brief FreeRTOS task polling RC522 readers and dispatching CardTapped events to gate queues.
 */
void rfidScanTask(void* pvParameters);

/**
 * @brief FreeRTOS task handling vehicle entry events (capture photo + POST /sessions/in).
 */
void gateInTask(void* pvParameters);

/**
 * @brief FreeRTOS task handling vehicle exit events (capture photo + POST /sessions/out).
 */
void gateOutTask(void* pvParameters);
