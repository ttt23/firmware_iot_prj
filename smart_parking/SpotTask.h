#pragma once

/**
 * @brief Initialize all HC-SR04 parking spot sensors and register them with SpotManager.
 */
bool initSpots();

/**
 * @brief FreeRTOS task polling HC-SR04 sensors round-robin and syncing changes to backend.
 */
void spotTask(void* pvParameters);
