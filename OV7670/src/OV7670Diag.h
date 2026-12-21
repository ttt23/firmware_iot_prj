#pragma once

#include <Print.h>
#include <stdint.h>
#include "OV7670Types.h"

/**
 * @brief Optional hardware & SCCB diagnostics for OV7670 on ESP32-S3.
 */
class OV7670Diag {
 public:
  /**
   * @brief Run full SCCB & parallel signal wiring diagnostics.
   *
   * Note: Expects the camera driver (`esp_camera_deinit`) to already be stopped
   * so XCLK, SIOD/SIOC, and parallel pins can be probed safely.
   */
  static void diagnoseSccb(const OV7670PinConfig &pins, int xclkFreqHz, Print &out);

  /**
   * @brief Dump OV7670 registers 0x00..0xC9 as a formatted hex table.
   */
  static void dumpRegisters(uint8_t sccbAddr, Print &out);

  /**
   * @brief Count rising edges on VSYNC over `windowMs` to measure real sensor FPS.
   */
  static uint32_t measureVsyncHz(int vsyncPin, uint32_t windowMs = 1000);
};
