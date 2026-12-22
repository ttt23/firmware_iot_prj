#pragma once

#include <Print.h>
#include <stddef.h>
#include <stdint.h>
#include "OV7670Diag.h"
#include "OV7670Processor.h"
#include "OV7670Regs.h"
#include "OV7670Types.h"
#include "esp_camera.h"

/**
 * @brief High-level hardware wrapper for OV7670 (No-FIFO) on ESP32-S3.
 *
 * Wraps Espressif's `esp_camera` driver (LCD_CAM + GDMA) and adds:
 *  - Verified OV7670 tuning (1x output drive, PLL/CLKRC per resolution, YUYV, 50/60Hz banding)
 *  - PSRAM-safe JPEG & BMP capture bypassing `frame2jpg()`'s 128 KB truncation bug
 *  - Optional multi-frame motion-aware temporal denoise and RGB565 phase repair
 *  - Clean lifecycle management (`begin`, `end`, `reinit`, `warmup`, `flushFrames`)
 *  - Runtime image/clock/orientation tuning & SCCB hardware diagnostics
 */
class OV7670Camera {
 public:
  OV7670Camera() = default;
  ~OV7670Camera();

  OV7670Camera(const OV7670Camera &) = delete;
  OV7670Camera &operator=(const OV7670Camera &) = delete;

  // --------------------------------------------------------------------------
  // Lifecycle
  // --------------------------------------------------------------------------
  OV7670Error begin(const OV7670Config &config = OV7670Config{});
  void end();
  OV7670Error reinit(uint8_t maxRetries = 3, uint32_t retryDelayMs = 300);
  bool isReady() const;

  uint32_t warmup(uint32_t durationMs);
  uint32_t flushFrames(uint8_t count);

  // --------------------------------------------------------------------------
  // Image Capture
  // --------------------------------------------------------------------------
  OV7670Error captureJpeg(OV7670Image &outImage,
                          const OV7670CaptureOptions &opts = OV7670CaptureOptions{});
  OV7670Error captureBmp(OV7670Image &outImage,
                         const OV7670CaptureOptions &opts = OV7670CaptureOptions{});

  camera_fb_t *captureRaw();
  void returnRaw(camera_fb_t *fb);

  // --------------------------------------------------------------------------
  // Runtime Tuning
  // --------------------------------------------------------------------------
  OV7670Error setFrameSize(framesize_t frameSize);
  OV7670Error setJpegQuality(uint8_t quality);
  OV7670Error setClock(uint8_t pllSel, uint8_t clkrcDiv);
  OV7670Error setOutputDrive(uint8_t driveLevel);
  OV7670Error setXclkDrive(uint8_t capLevel);
  OV7670Error setGainCeiling(uint8_t com9Value);
  OV7670Error setEdgeEnhancement(uint8_t edgeFactor);
  OV7670Error setMainsFrequency(bool is50Hz);
  OV7670Error setUvSwap(bool enable);
  OV7670Error setMirrorFlip(bool hmirror, bool vflip);
  OV7670Error setRotation(OV7670Rotation rotation);
  OV7670Rotation getRotation() const { return config_.tuning.rotation; }
  OV7670Error setBrightness(int8_t level);
  OV7670Error setContrast(int8_t level);
  OV7670Error setSaturation(int8_t level);
  OV7670Error setTestPattern(uint8_t mode);

  // --------------------------------------------------------------------------
  // Register Access, Status, Diagnostics & Logging
  // --------------------------------------------------------------------------
  uint8_t readReg(uint8_t reg) const;
  void writeReg(uint8_t reg, uint8_t val);
  void updateReg(uint8_t reg, uint8_t mask, uint8_t val);

  OV7670Timing readTiming() const;
  OV7670Status getStatus() const;
  OV7670Error getLastError() const { return lastError_; }
  const OV7670Config &getConfig() const { return config_; }

  void setLogStream(Print *stream, OV7670LogLevel level = OV7670LogLevel::Info);
  void dumpRegisters(Print &out) const;
  void diagnoseHardware(Print &out);
  uint32_t measureVsyncHz(uint32_t windowMs = 1000) const;

 private:
  OV7670Error beginInternal_(const OV7670Config &config, bool resetStats);
  bool validateConfig_(const OV7670Config &config);
  void applyTuning_();
  void applyBandingFilter_();
  uint8_t resolveClkrc_(framesize_t fs, int8_t clkrcDiv) const;
  OV7670Error captureProcessed_(OV7670Image &outImage,
                                OV7670ImageFormat targetFormat,
                                const OV7670CaptureOptions &opts);
  void log_(OV7670LogLevel level, const char *fmt, ...) const;

  OV7670Config config_;
  bool hasConfig_ = false;
  bool driverInitialized_ = false;
  bool ready_ = false;

  uint16_t sensorPid_ = 0;
  uint8_t sccbAddr_ = 0;
  framesize_t activeFrameSize_ = FRAMESIZE_INVALID;
  pixformat_t activePixelFormat_ = PIXFORMAT_YUV422;
  uint8_t activeFbCount_ = 2;
  camera_grab_mode_t activeGrabMode_ = CAMERA_GRAB_LATEST;
  uint8_t testPattern_ = 0;

  uint32_t captureCount_ = 0;
  uint32_t failedCount_ = 0;
  uint32_t glitchFrames_ = 0;
  uint32_t repairedFrames_ = 0;
  OV7670Error lastError_ = OV7670Error::Ok;

  Print *logStream_ = nullptr;
  OV7670LogLevel logLevel_ = OV7670LogLevel::Info;

  OV7670Processor processor_;
};
