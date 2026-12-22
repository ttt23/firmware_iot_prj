#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <Print.h>
#include "esp_camera.h"

enum class OV7670Error : uint8_t {
  Ok = 0,
  NotInitialized,
  InvalidConfig,
  NoPsram,
  InitFailed,
  SensorNotFound,
  UnsupportedSensor,
  CaptureFailed,
  IncompleteFrame,
  OutOfMemory,
  EncodeFailed,
  UnsupportedFormat,
  InvalidArgument
};

const char *ov7670ErrorToString(OV7670Error err);
const char *ov7670FrameSizeName(framesize_t fs);

enum class OV7670LogLevel : uint8_t {
  None = 0,
  Error = 1,
  Info = 2,
  Debug = 3
};

enum class OV7670ImageFormat : uint8_t {
  None = 0,
  Jpeg,
  Bmp,
  Raw
};

enum class OV7670Rotation : uint8_t {
  Rot0   = 0,  // Khong xoay (mac dinh)
  Rot90  = 1,  // Xoay phai 90 do (CW)
  Rot180 = 2,  // Xoay 180 do
  Rot270 = 3,  // Xoay trai 90 do (CCW)
};

/**
 * @brief Pin and shared-peripheral configuration for ESP32-S3 LCD_CAM + OV7670.
 *
 * Defaults match the verified ESP32-S3 N16R8 safe pinout (avoiding GPIO 26..37
 * used by Flash/Octal PSRAM, strapping pins 0/3/45/46, USB 19/20, UART0 43/44).
 */
struct OV7670PinConfig {
  int pwdn = -1;
  int reset = -1;
  int siod = 4;
  int sioc = 5;
  int vsync = 6;
  int href = 7;
  int pclk = 15;
  int xclk = 16;
  int d0 = 8;
  int d1 = 9;
  int d2 = 10;
  int d3 = 11;
  int d4 = 12;
  int d5 = 13;
  int d6 = 14;
  int d7 = 17;

  ledc_timer_t ledcTimer = LEDC_TIMER_0;
  ledc_channel_t ledcChannel = LEDC_CHANNEL_0;
  int sccbI2cPort = 0;

  static OV7670PinConfig esp32s3Default() {
    return OV7670PinConfig{};
  }
};

/**
 * @brief Clock, signal-integrity, and ISP register defaults for OV7670.
 */
struct OV7670TuningConfig {
  int xclkFreqHz = 10000000;        // Minimum 10 MHz per OV7670 datasheet
  uint8_t pllSel = 1;               // DBLV[7:6]: 0=off, 1=x4, 2=x6, 3=x8
  int8_t clkrcDiv = -1;             // -1=auto (1 for VGA, 0 for <=QVGA); 0..63=explicit
  uint8_t outputDrive = 0;          // COM2[1:0]: 0=1x (prevents PCLK ringing on jumper wires)
  uint8_t xclkDriveCap = 0;         // ESP32 GPIO drive (0..3); 0=~5mA minimizes crosstalk to PCLK
  bool pclkInvert = false;          // COM10 bit4
  uint8_t gainCeiling = 0x28;       // COM9: 0x18=4x, 0x28=8x, 0x38=16x, 0x48=32x
  uint8_t edgeFactor = 0x08;        // EDGE (0x3F): 0..31
  bool mains50Hz = true;            // true=50Hz banding filter, false=60Hz
  bool defectPixelCorrection = true;
  bool uvSwap = false;              // COM13 bit0: false=YUYV (default), true=YVYU
  bool hmirror = false;
  bool vflip = false;
  OV7670Rotation rotation = OV7670Rotation::Rot0;
};

/**
 * @brief Top-level configuration passed to OV7670Camera::begin().
 */
struct OV7670Config {
  OV7670PinConfig pins = OV7670PinConfig::esp32s3Default();
  OV7670TuningConfig tuning;
  framesize_t frameSize = FRAMESIZE_VGA;
  pixformat_t pixelFormat = PIXFORMAT_YUV422;
  uint8_t jpegQuality = 90;          // 1..100 (higher = better quality)
  uint8_t fbCount = 2;
  camera_grab_mode_t grabMode = CAMERA_GRAB_LATEST;
  bool requirePsram = true;
  bool allowDramFallback = false;    // If true and no PSRAM, falls back to QQVGA + DRAM (1 fb)
  uint16_t warmupMs = 1500;          // AEC/AWB stabilization time after init
  Print *logStream = nullptr;
  OV7670LogLevel logLevel = OV7670LogLevel::Info;
};

/**
 * @brief RGB565 segment byte-alignment diagnostics from a single frame.
 */
struct OV7670PhaseStats {
  uint32_t segments = 0;
  uint32_t shifted = 0;
  uint32_t switches = 0;
  bool sizeMismatch = false;
};

/**
 * @brief Per-capture options overriding quality, denoise, and retry behavior.
 */
struct OV7670CaptureOptions {
  uint8_t jpegQuality = 0;           // 0 = use OV7670Config::jpegQuality
  uint8_t denoiseFrames = 1;         // 1 = single fast frame; 2..16 = temporal average
  uint16_t motionThresholdRgb = 90;  // Sum |dR|+|dG|+|dB| threshold for RGB565 denoise
  uint16_t motionThresholdYuv = 50;  // Sum |dY0|+|dY1| threshold for YUV422 denoise
  bool repairRgb565Phase = true;     // Only used when pixelFormat == PIXFORMAT_RGB565
  uint8_t maxAttempts = 3;           // Retry attempts on NULL frame or RGB565 glitch
  uint8_t flushBeforeCapture = 0;    // Explicit stale frame count to discard first
  bool autoFlushStale = true;        // Auto-flush fbCount frames when grabMode == CAMERA_GRAB_WHEN_EMPTY
};

/**
 * @brief Metadata describing how a captured OV7670Image was produced.
 */
struct OV7670CaptureMeta {
  uint32_t captureMs = 0;
  uint32_t encodeMs = 0;
  uint8_t attempts = 0;
  uint8_t framesUsed = 0;
  float motionRejectedPct = 0.0f;
  OV7670PhaseStats phase;
};

/**
 * @brief RAII owning image buffer (JPEG/BMP) allocated in PSRAM/heap.
 *
 * Non-copyable, movable. Automatically frees `data` on destruction or release().
 */
class OV7670Image {
 public:
  uint8_t *data = nullptr;
  size_t len = 0;
  uint16_t width = 0;
  uint16_t height = 0;
  OV7670ImageFormat format = OV7670ImageFormat::None;
  OV7670CaptureMeta meta;

  OV7670Image() = default;
  ~OV7670Image() { release(); }

  OV7670Image(const OV7670Image &) = delete;
  OV7670Image &operator=(const OV7670Image &) = delete;

  OV7670Image(OV7670Image &&other) noexcept
      : data(other.data),
        len(other.len),
        width(other.width),
        height(other.height),
        format(other.format),
        meta(other.meta) {
    other.data = nullptr;
    other.len = 0;
    other.width = 0;
    other.height = 0;
    other.format = OV7670ImageFormat::None;
    other.meta = {};
  }

  OV7670Image &operator=(OV7670Image &&other) noexcept {
    if (this != &other) {
      release();
      data = other.data;
      len = other.len;
      width = other.width;
      height = other.height;
      format = other.format;
      meta = other.meta;
      other.data = nullptr;
      other.len = 0;
      other.width = 0;
      other.height = 0;
      other.format = OV7670ImageFormat::None;
      other.meta = {};
    }
    return *this;
  }

  void release() {
    if (data != nullptr) {
      free(data);
      data = nullptr;
    }
    len = 0;
    width = 0;
    height = 0;
    format = OV7670ImageFormat::None;
    meta = {};
  }

  void reset(uint8_t *buf, size_t size, uint16_t w, uint16_t h,
             OV7670ImageFormat fmt, const OV7670CaptureMeta &m) {
    if (data != buf && data != nullptr) {
      free(data);
    }
    data = buf;
    len = size;
    width = w;
    height = h;
    format = fmt;
    meta = m;
  }

  bool valid() const { return data != nullptr && len > 0; }
  explicit operator bool() const { return valid(); }
};

/**
 * @brief Sensor clock and frame timing derived from live OV7670 registers.
 */
struct OV7670Timing {
  float internalClkHz = 0.0f;
  float rowTimeUs = 0.0f;
  uint32_t rowsPerFrame = 0;
  float frameMs = 0.0f;
  float fpsEst = 0.0f;
};

/**
 * @brief Snapshot of camera status, exposure, gain, and capture counters.
 */
struct OV7670Status {
  bool ready = false;
  bool psramFound = false;
  uint16_t sensorPid = 0;
  uint8_t sccbAddr = 0;
  framesize_t frameSize = FRAMESIZE_INVALID;
  pixformat_t pixelFormat = PIXFORMAT_YUV422;
  int xclkFreqHz = 0;
  uint8_t testPattern = 0;
  OV7670Timing timing;
  uint32_t exposureRows = 0;
  float exposureMs = 0.0f;
  float gainX = 0.0f;
  uint32_t captureCount = 0;
  uint32_t failedCount = 0;
  uint32_t glitchFrames = 0;
  uint32_t repairedFrames = 0;
  OV7670Error lastError = OV7670Error::Ok;
};
