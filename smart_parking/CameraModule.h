#pragma once

#include <OV7670Camera.h>

/**
 * @brief Initialize cameraMutex (if needed) and OV7670 hardware.
 */
bool initCamera();

/**
 * @brief Thread-safe JPEG capture guarded by cameraMutex.
 */
bool capturePhoto(OV7670Image& outImage);
