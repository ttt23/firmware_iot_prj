#include "OV7670Camera.h"

#include <Arduino.h>
#include <stdarg.h>
#include <stdio.h>
#include "driver/gpio.h"

namespace {

bool isEsp32S3PsramPin(int pin) {
  return pin >= 26 && pin <= 37;
}

uint8_t clampU8Float(float v) {
  if (v < 1.0f) {
    return 1;
  }
  if (v > 255.0f) {
    return 255;
  }
  return static_cast<uint8_t>(v + 0.5f);
}

size_t bytesPerPixelFor(pixformat_t fmt) {
  switch (fmt) {
    case PIXFORMAT_YUV422:
    case PIXFORMAT_RGB565:
      return 2;
    case PIXFORMAT_GRAYSCALE:
      return 1;
    default:
      return 0;
  }
}

uint8_t encodeSignedMagnitude(int8_t level) {
  // OV7670 BRIGHT register uses sign-magnitude: bit7=sign (1=negative), bits[6:0]=magnitude
  if (level >= 0) {
    return static_cast<uint8_t>(level) & 0x7F;
  }
  return static_cast<uint8_t>(0x80U | (static_cast<uint8_t>(-level) & 0x7F));
}

}  // namespace

const char *ov7670ErrorToString(OV7670Error err) {
  switch (err) {
    case OV7670Error::Ok:                return "Ok";
    case OV7670Error::NotInitialized:    return "NotInitialized";
    case OV7670Error::InvalidConfig:     return "InvalidConfig";
    case OV7670Error::NoPsram:           return "NoPsram";
    case OV7670Error::InitFailed:        return "InitFailed";
    case OV7670Error::SensorNotFound:    return "SensorNotFound";
    case OV7670Error::UnsupportedSensor: return "UnsupportedSensor";
    case OV7670Error::CaptureFailed:     return "CaptureFailed";
    case OV7670Error::IncompleteFrame:   return "IncompleteFrame";
    case OV7670Error::OutOfMemory:       return "OutOfMemory";
    case OV7670Error::EncodeFailed:      return "EncodeFailed";
    case OV7670Error::UnsupportedFormat: return "UnsupportedFormat";
    case OV7670Error::InvalidArgument:   return "InvalidArgument";
    default:                             return "Unknown";
  }
}

const char *ov7670FrameSizeName(framesize_t fs) {
  switch (fs) {
    case FRAMESIZE_96X96:   return "96x96";
    case FRAMESIZE_QQVGA:   return "QQVGA (160x120)";
    case FRAMESIZE_QCIF:    return "QCIF (176x144)";
    case FRAMESIZE_HQVGA:   return "HQVGA (240x176)";
    case FRAMESIZE_240X240: return "240x240";
    case FRAMESIZE_QVGA:    return "QVGA (320x240)";
    case FRAMESIZE_CIF:     return "CIF (400x296)";
    case FRAMESIZE_HVGA:    return "HVGA (480x320)";
    case FRAMESIZE_VGA:     return "VGA (640x480)";
    default:                return "OTHER";
  }
}

OV7670Camera::~OV7670Camera() {
  end();
}

void OV7670Camera::setLogStream(Print *stream, OV7670LogLevel level) {
  logStream_ = stream;
  logLevel_ = level;
}

void OV7670Camera::log_(OV7670LogLevel level, const char *fmt, ...) const {
  if (logStream_ == nullptr || static_cast<uint8_t>(level) > static_cast<uint8_t>(logLevel_)) {
    return;
  }
  char buf[224];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);

  const char *tag = (level == OV7670LogLevel::Error)
                        ? "ERR"
                        : ((level == OV7670LogLevel::Debug) ? "DBG" : "INF");
  logStream_->printf("[OV7670][%s] %s\n", tag, buf);
}

bool OV7670Camera::validateConfig_(const OV7670Config &config) {
  const OV7670PinConfig &p = config.pins;
  if (p.xclk < 0 || p.pclk < 0 || p.vsync < 0 || p.href < 0 ||
      p.d0 < 0 || p.d1 < 0 || p.d2 < 0 || p.d3 < 0 ||
      p.d4 < 0 || p.d5 < 0 || p.d6 < 0 || p.d7 < 0) {
    log_(OV7670LogLevel::Error, "Invalid camera pin configuration (< 0).");
    return false;
  }
  if ((p.siod < 0 || p.sioc < 0) && p.sccbI2cPort < 0) {
    log_(OV7670LogLevel::Error, "Invalid SCCB pins and negative sccbI2cPort.");
    return false;
  }
  if (config.tuning.xclkFreqHz < 10000000) {
    log_(OV7670LogLevel::Error, "XCLK %d Hz is below OV7670 10 MHz minimum.", config.tuning.xclkFreqHz);
    return false;
  }
  if (bytesPerPixelFor(config.pixelFormat) == 0) {
    log_(OV7670LogLevel::Error, "Unsupported pixel format %d for OV7670.", static_cast<int>(config.pixelFormat));
    return false;
  }

  const int checkPins[] = {p.pwdn, p.reset, p.siod, p.sioc, p.vsync, p.href, p.pclk, p.xclk,
                           p.d0, p.d1, p.d2, p.d3, p.d4, p.d5, p.d6, p.d7};
  for (int pin : checkPins) {
    if (pin >= 0 && isEsp32S3PsramPin(pin)) {
      log_(OV7670LogLevel::Error,
           "Warning: GPIO %d is in 26..37 (reserved for Flash/OPI PSRAM on ESP32-S3 N16R8).", pin);
      break;
    }
  }
  return true;
}

OV7670Error OV7670Camera::begin(const OV7670Config &config) {
  return beginInternal_(config, true);
}

OV7670Error OV7670Camera::beginInternal_(const OV7670Config &config, bool resetStats) {
  if (driverInitialized_) {
    end();
  }

  logStream_ = config.logStream;
  logLevel_ = config.logLevel;

  config_ = config;
  if (config_.jpegQuality < 1) {
    config_.jpegQuality = 1;
  } else if (config_.jpegQuality > 100) {
    config_.jpegQuality = 100;
  }
  hasConfig_ = true;

  if (resetStats) {
    captureCount_ = 0;
    failedCount_ = 0;
    glitchFrames_ = 0;
    repairedFrames_ = 0;
  }
  testPattern_ = 0;

  if (!validateConfig_(config_)) {
    lastError_ = OV7670Error::InvalidConfig;
    return lastError_;
  }

  const bool hasPsram = psramFound();
  if (!hasPsram && config_.requirePsram && !config_.allowDramFallback) {
    lastError_ = OV7670Error::NoPsram;
    log_(OV7670LogLevel::Error, "PSRAM not detected. Enable OPI PSRAM in Arduino Tools.");
    return lastError_;
  }

  camera_config_t camCfg = {};
  camCfg.pin_pwdn = config_.pins.pwdn;
  camCfg.pin_reset = config_.pins.reset;
  camCfg.pin_xclk = config_.pins.xclk;
  camCfg.pin_sccb_sda = config_.pins.siod;
  camCfg.pin_sccb_scl = config_.pins.sioc;
  camCfg.pin_d7 = config_.pins.d7;
  camCfg.pin_d6 = config_.pins.d6;
  camCfg.pin_d5 = config_.pins.d5;
  camCfg.pin_d4 = config_.pins.d4;
  camCfg.pin_d3 = config_.pins.d3;
  camCfg.pin_d2 = config_.pins.d2;
  camCfg.pin_d1 = config_.pins.d1;
  camCfg.pin_d0 = config_.pins.d0;
  camCfg.pin_vsync = config_.pins.vsync;
  camCfg.pin_href = config_.pins.href;
  camCfg.pin_pclk = config_.pins.pclk;
  camCfg.xclk_freq_hz = config_.tuning.xclkFreqHz;
  camCfg.ledc_timer = config_.pins.ledcTimer;
  camCfg.ledc_channel = config_.pins.ledcChannel;
  camCfg.pixel_format = config_.pixelFormat;
  camCfg.sccb_i2c_port = config_.pins.sccbI2cPort;
  camCfg.jpeg_quality = 12;

  if (hasPsram) {
    activeFrameSize_ = config_.frameSize;
    activeFbCount_ = (config_.fbCount > 0) ? config_.fbCount : 1;
    activeGrabMode_ = config_.grabMode;
    camCfg.fb_location = CAMERA_FB_IN_PSRAM;
  } else {
    activeFrameSize_ = FRAMESIZE_QQVGA;
    activeFbCount_ = 1;
    activeGrabMode_ = CAMERA_GRAB_WHEN_EMPTY;
    camCfg.fb_location = CAMERA_FB_IN_DRAM;
    log_(OV7670LogLevel::Info, "PSRAM missing: using QQVGA DRAM fallback (1 frame buffer).");
  }

  activePixelFormat_ = config_.pixelFormat;
  camCfg.frame_size = activeFrameSize_;
  camCfg.fb_count = activeFbCount_;
  camCfg.grab_mode = activeGrabMode_;

  log_(OV7670LogLevel::Info, "Initializing %s, fmt=%d, XCLK=%d MHz...",
       ov7670FrameSizeName(activeFrameSize_),
       static_cast<int>(activePixelFormat_),
       config_.tuning.xclkFreqHz / 1000000);

  const esp_err_t err = esp_camera_init(&camCfg);
  if (err != ESP_OK) {
    log_(OV7670LogLevel::Error, "esp_camera_init failed: 0x%x (%s)", err, esp_err_to_name(err));
    if (err == ESP_ERR_CAMERA_NOT_DETECTED || err == ESP_ERR_NOT_FOUND) {
      lastError_ = OV7670Error::SensorNotFound;
    } else if (err == ESP_ERR_CAMERA_NOT_SUPPORTED || err == ESP_ERR_NOT_SUPPORTED) {
      lastError_ = OV7670Error::UnsupportedSensor;
    } else if (err == ESP_ERR_NO_MEM) {
      lastError_ = OV7670Error::OutOfMemory;
    } else {
      lastError_ = OV7670Error::InitFailed;
    }
    return lastError_;
  }
  driverInitialized_ = true;

  {
    int sccbPort = config_.pins.sccbI2cPort;
    if (config_.pins.siod >= 0 && config_.pins.sioc >= 0) {
#if defined(CONFIG_SCCB_HARDWARE_I2C_PORT1) && CONFIG_SCCB_HARDWARE_I2C_PORT1
      sccbPort = 1;
#else
      sccbPort = 0;
#endif
    }
    ov7670::sccb::setPort(sccbPort);
  }

  gpio_set_drive_capability(static_cast<gpio_num_t>(config_.pins.xclk),
                            static_cast<gpio_drive_cap_t>(config_.tuning.xclkDriveCap & 0x03));

  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor == nullptr) {
    log_(OV7670LogLevel::Error, "esp_camera_sensor_get() returned NULL.");
    end();
    lastError_ = OV7670Error::SensorNotFound;
    return lastError_;
  }

  sensorPid_ = sensor->id.PID;
  sccbAddr_ = sensor->slv_addr;

  if (sensorPid_ == OV7670_PID) {
    applyTuning_();
  } else {
    log_(OV7670LogLevel::Info, "Detected sensor PID=0x%02X (not OV7670=0x76); skipping OV7670 register tune.",
         sensorPid_);
  }

  ready_ = true;
  lastError_ = OV7670Error::Ok;

  if (config_.warmupMs > 0) {
    const uint32_t dropped = warmup(config_.warmupMs);
    log_(OV7670LogLevel::Info, "Ready (PID=0x%02X, SCCB=0x%02X, dropped %lu warmup frames).",
         sensorPid_, sccbAddr_, static_cast<unsigned long>(dropped));
  } else {
    log_(OV7670LogLevel::Info, "Ready (PID=0x%02X, SCCB=0x%02X).", sensorPid_, sccbAddr_);
  }

  return OV7670Error::Ok;
}

void OV7670Camera::end() {
  processor_.releaseBuffers();
  if (driverInitialized_) {
    esp_camera_deinit();
    driverInitialized_ = false;
  }
  ready_ = false;
  sensorPid_ = 0;
  sccbAddr_ = 0;
  activeFrameSize_ = FRAMESIZE_INVALID;
  testPattern_ = 0;
}

OV7670Error OV7670Camera::reinit(uint8_t maxRetries, uint32_t retryDelayMs) {
  if (!hasConfig_) {
    lastError_ = OV7670Error::InvalidConfig;
    return lastError_;
  }
  const uint8_t attempts = (maxRetries > 0) ? maxRetries : 1;
  OV7670Error err = OV7670Error::InitFailed;
  for (uint8_t i = 0; i < attempts; ++i) {
    log_(OV7670LogLevel::Info, "Reinitializing camera (%u/%u)...", i + 1, attempts);
    end();
    if (retryDelayMs > 0) {
      delay(retryDelayMs);
    }
    err = beginInternal_(config_, false);
    if (err == OV7670Error::Ok) {
      return OV7670Error::Ok;
    }
  }
  return err;
}

bool OV7670Camera::isReady() const {
  return ready_ && driverInitialized_;
}

uint32_t OV7670Camera::warmup(uint32_t durationMs) {
  if (!driverInitialized_ || durationMs == 0) {
    return 0;
  }
  uint32_t count = 0;
  const uint32_t start = millis();
  while (millis() - start < durationMs) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (fb != nullptr) {
      ++count;
      esp_camera_fb_return(fb);
    } else {
      delay(5);
    }
  }
  return count;
}

uint32_t OV7670Camera::flushFrames(uint8_t count) {
  if (!driverInitialized_ || count == 0) {
    return 0;
  }
  uint32_t flushed = 0;
  for (uint8_t i = 0; i < count; ++i) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (fb != nullptr) {
      ++flushed;
      esp_camera_fb_return(fb);
    }
  }
  return flushed;
}

uint8_t OV7670Camera::resolveClkrc_(framesize_t fs, int8_t clkrcDiv) const {
  if (clkrcDiv >= 0) {
    return static_cast<uint8_t>(clkrcDiv & 0x3F);
  }
  // VGA uses CLKRC=1 (PCLK ~10 MHz @ XCLK 10MHz, PLL x4); <=HVGA uses CLKRC=0 (~25 fps)
  return (fs >= FRAMESIZE_VGA) ? 0x01 : 0x00;
}

void OV7670Camera::applyTuning_() {
  const OV7670TuningConfig &t = config_.tuning;
  const uint8_t clkrc = resolveClkrc_(activeFrameSize_, t.clkrcDiv);

  const uint8_t oldDblv = ov7670::sccb::read(sccbAddr_, ov7670::reg::DBLV);
  ov7670::sccb::write(sccbAddr_, ov7670::reg::DBLV,
                      static_cast<uint8_t>((oldDblv & 0x3F) | ((t.pllSel & 0x03) << 6)));
  ov7670::sccb::write(sccbAddr_, ov7670::reg::CLKRC, clkrc);

  // COM2 output drive (1x default avoids jumper-wire ringing -> eliminates PCLK glitches)
  ov7670::sccb::update(sccbAddr_, ov7670::reg::COM2, 0x03, t.outputDrive & 0x03);

  // YUV422: enable Gamma (bit7) + UV auto-saturation (bit6); default UVSWAP=0 (YUYV)
  if (activePixelFormat_ == PIXFORMAT_YUV422) {
    const uint8_t com13Val = static_cast<uint8_t>(0xC0 | (t.uvSwap ? 0x01 : 0x00));
    ov7670::sccb::update(sccbAddr_, ov7670::reg::COM13, 0xC1, com13Val);
  }

  // COM10 bit4: PCLK polarity (preserve VSYNC/HREF flags configured by esp32-camera)
  ov7670::sccb::update(sccbAddr_, ov7670::reg::COM10, 0x10, t.pclkInvert ? 0x10 : 0x00);

  // COM8: Fast AEC, unlimited AEC step, banding filter ON, AGC, AWB, AEC
  ov7670::sccb::write(sccbAddr_, ov7670::reg::COM8, 0xE7);
  ov7670::sccb::write(sccbAddr_, ov7670::reg::COM9, t.gainCeiling);

  // COM11: disable night mode, disable auto 50/60Hz, allow short exposure (bit1), select 50/60Hz
  uint8_t com11 = ov7670::sccb::read(sccbAddr_, ov7670::reg::COM11);
  com11 &= static_cast<uint8_t>(~(0x80 | 0x60 | 0x10));
  com11 |= 0x02;
  if (t.mains50Hz) {
    com11 |= 0x08;
  } else {
    com11 &= static_cast<uint8_t>(~0x08);
  }
  ov7670::sccb::write(sccbAddr_, ov7670::reg::COM11, com11);

  // COM16: auto denoise (bit4), AWB gain (bit3), manual edge (bit5=0)
  uint8_t com16 = ov7670::sccb::read(sccbAddr_, ov7670::reg::COM16);
  com16 = static_cast<uint8_t>((com16 | 0x18) & ~0x20);
  ov7670::sccb::write(sccbAddr_, ov7670::reg::COM16, com16);
  ov7670::sccb::write(sccbAddr_, ov7670::reg::EDGE, t.edgeFactor & 0x1F);

  // REG76: black/white defect pixel correction
  ov7670::sccb::update(sccbAddr_, ov7670::reg::REG76, 0xC0,
                       t.defectPixelCorrection ? 0xC0 : 0x00);

  // Orientation
  setMirrorFlip(t.hmirror, t.vflip);

  delay(50);
  applyBandingFilter_();
}

void OV7670Camera::applyBandingFilter_() {
  if (sccbAddr_ == 0 || sensorPid_ != OV7670_PID) {
    return;
  }
  const OV7670Timing tm = readTiming();
  if (tm.rowTimeUs <= 0.0f) {
    return;
  }
  const uint8_t bd50 = clampU8Float(10000.0f / tm.rowTimeUs);
  const uint8_t bd60 = clampU8Float(8333.3f / tm.rowTimeUs);
  uint8_t max50 = clampU8Float(tm.frameMs / 10.0f);
  uint8_t max60 = clampU8Float(tm.frameMs / 8.333f);
  max50 = (max50 > 1) ? static_cast<uint8_t>(max50 - 1) : 1;
  max60 = (max60 > 1) ? static_cast<uint8_t>(max60 - 1) : 1;

  ov7670::sccb::write(sccbAddr_, ov7670::reg::BD50ST, bd50);
  ov7670::sccb::write(sccbAddr_, ov7670::reg::BD60ST, bd60);
  ov7670::sccb::write(sccbAddr_, ov7670::reg::BD50MAX, max50 & 0x0F);
  ov7670::sccb::write(sccbAddr_, ov7670::reg::BD60MAX, max60 & 0x0F);

  log_(OV7670LogLevel::Debug, "Timing: clk=%.2fMHz, row=%.1fus, frame=%.1fms (~%.1ffps), BD50=%u, BD60=%u",
       tm.internalClkHz / 1e6f, tm.rowTimeUs, tm.frameMs, tm.fpsEst, bd50, bd60);
}

OV7670Error OV7670Camera::captureJpeg(OV7670Image &outImage, const OV7670CaptureOptions &opts) {
  return captureProcessed_(outImage, OV7670ImageFormat::Jpeg, opts);
}

OV7670Error OV7670Camera::captureBmp(OV7670Image &outImage, const OV7670CaptureOptions &opts) {
  return captureProcessed_(outImage, OV7670ImageFormat::Bmp, opts);
}

camera_fb_t *OV7670Camera::captureRaw() {
  if (!isReady()) {
    lastError_ = OV7670Error::NotInitialized;
    return nullptr;
  }
  camera_fb_t *fb = esp_camera_fb_get();
  if (fb == nullptr) {
    lastError_ = OV7670Error::CaptureFailed;
    ++failedCount_;
  } else {
    lastError_ = OV7670Error::Ok;
  }
  return fb;
}

void OV7670Camera::returnRaw(camera_fb_t *fb) {
  if (fb != nullptr) {
    esp_camera_fb_return(fb);
  }
}

OV7670Error OV7670Camera::captureProcessed_(
    OV7670Image &outImage, OV7670ImageFormat targetFormat, const OV7670CaptureOptions &opts) {
  outImage.release();

  if (!isReady()) {
    lastError_ = OV7670Error::NotInitialized;
    ++failedCount_;
    return lastError_;
  }

  const size_t bpp = bytesPerPixelFor(activePixelFormat_);
  if (bpp == 0) {
    lastError_ = OV7670Error::UnsupportedFormat;
    ++failedCount_;
    return lastError_;
  }
  const bool isYuv = (activePixelFormat_ == PIXFORMAT_YUV422);
  const bool isRgb565 = (activePixelFormat_ == PIXFORMAT_RGB565);

  uint8_t toFlush = opts.flushBeforeCapture;
  if (toFlush == 0 && opts.autoFlushStale && activeGrabMode_ == CAMERA_GRAB_WHEN_EMPTY) {
    toFlush = activeFbCount_;
  }
  if (toFlush > 0) {
    flushFrames(toFlush);
  }

  const uint8_t maxAttempts = (opts.maxAttempts > 0) ? opts.maxAttempts : 1;
  uint16_t imgWidth = 0;
  uint16_t imgHeight = 0;
  size_t imgLen = 0;
  bool haveBest = false;
  OV7670PhaseStats bestPhase;
  uint32_t bestScore = UINT32_MAX;
  uint8_t attempts = 0;
  bool oomError = false;

  const uint32_t capStart = millis();

  while (attempts < maxAttempts) {
    camera_fb_t *fb = esp_camera_fb_get();
    ++attempts;
    if (fb == nullptr) {
      log_(OV7670LogLevel::Debug, "Attempt %u: esp_camera_fb_get() returned NULL.", attempts);
      continue;
    }

    const size_t expected = static_cast<size_t>(fb->width) * fb->height * bpp;
    if (fb->format != activePixelFormat_) {
      esp_camera_fb_return(fb);
      lastError_ = OV7670Error::UnsupportedFormat;
      ++failedCount_;
      return lastError_;
    }
    if (!processor_.ensureWorkBuffer(expected)) {
      esp_camera_fb_return(fb);
      oomError = true;
      break;
    }

    OV7670PhaseStats pr;
    uint32_t score = 0;
    if (isRgb565 && opts.repairRgb565Phase) {
      pr = OV7670Processor::analyzeAndRepairRgb565Phase(fb->buf, fb->len, fb->width, fb->height, true);
      score = pr.sizeMismatch ? (UINT32_MAX - 1) : pr.switches;
    } else {
      pr.sizeMismatch = (fb->len < expected);
      score = pr.sizeMismatch ? (UINT32_MAX - 1) : 0;
    }

    if (score < bestScore) {
      const size_t copyLen = (fb->len < expected) ? fb->len : expected;
      memcpy(processor_.workBuffer(), fb->buf, copyLen);
      if (copyLen < expected) {
        memset(processor_.workBuffer() + copyLen, 0, expected - copyLen);
      }
      imgWidth = static_cast<uint16_t>(fb->width);
      imgHeight = static_cast<uint16_t>(fb->height);
      imgLen = expected;
      bestPhase = pr;
      bestScore = score;
      haveBest = true;
    }
    esp_camera_fb_return(fb);

    if (score == 0) {
      break;
    }
    log_(OV7670LogLevel::Debug, "Attempt %u: phase switches=%lu, shifted=%lu -> retrying.",
         attempts, static_cast<unsigned long>(pr.switches), static_cast<unsigned long>(pr.shifted));
  }

  if (oomError) {
    lastError_ = OV7670Error::OutOfMemory;
    ++failedCount_;
    return lastError_;
  }
  if (!haveBest) {
    lastError_ = OV7670Error::CaptureFailed;
    ++failedCount_;
    return lastError_;
  }

  if (attempts > 1 || bestPhase.switches > 0) {
    ++glitchFrames_;
  }
  if (bestPhase.shifted > 0) {
    ++repairedFrames_;
  }

  // Optional multi-frame temporal denoise
  uint8_t targetDenoise = opts.denoiseFrames;
  if (targetDenoise > OV7670Processor::MAX_DENOISE_FRAMES) {
    targetDenoise = OV7670Processor::MAX_DENOISE_FRAMES;
  }

  const size_t pixels = static_cast<size_t>(imgWidth) * imgHeight;
  bool useDenoise = false;
  if (targetDenoise > 1) {
    if ((isYuv || isRgb565) && psramFound() && processor_.ensureDenoiseBuffers(pixels)) {
      useDenoise = true;
    } else {
      log_(OV7670LogLevel::Info, "Temporal denoise skipped (requires PSRAM and YUV422/RGB565).");
    }
  }

  uint8_t framesUsed = 1;
  uint64_t rejectedTotal = 0;

  if (useDenoise) {
    uint8_t *refBuf = processor_.workBuffer();
    if (isYuv) {
      processor_.denoiseInitYuv422(refBuf, pixels);
    } else {
      processor_.denoiseInitRgb565(refBuf, pixels);
    }

    for (uint8_t k = 1; k < targetDenoise; ++k) {
      camera_fb_t *fb = esp_camera_fb_get();
      if (fb == nullptr) {
        continue;
      }
      if (fb->width == imgWidth && fb->height == imgHeight && fb->len >= imgLen) {
        bool clean = true;
        if (isRgb565 && opts.repairRgb565Phase) {
          const OV7670PhaseStats pr = OV7670Processor::analyzeAndRepairRgb565Phase(
              fb->buf, fb->len, static_cast<uint16_t>(fb->width), static_cast<uint16_t>(fb->height), true);
          clean = !pr.sizeMismatch && pr.switches == 0;
        }
        if (clean) {
          rejectedTotal += isYuv
                               ? processor_.denoiseAddYuv422(fb->buf, refBuf, pixels, opts.motionThresholdYuv)
                               : processor_.denoiseAddRgb565(fb->buf, refBuf, pixels, opts.motionThresholdRgb);
          ++framesUsed;
        }
      }
      esp_camera_fb_return(fb);
    }

    if (isYuv) {
      processor_.denoiseFinishYuv422(pixels);
    } else {
      processor_.denoiseFinishRgb565(pixels);
    }
  }

  const uint32_t captureMs = millis() - capStart;

  const uint8_t *srcBuf = useDenoise ? processor_.denoiseOutputBuffer() : processor_.workBuffer();
  const size_t srcLen = (useDenoise && isRgb565) ? (pixels * 3) : imgLen;
  const pixformat_t srcFmt = (useDenoise && isRgb565) ? PIXFORMAT_RGB888 : activePixelFormat_;
  const uint8_t quality = (opts.jpegQuality > 0) ? opts.jpegQuality : config_.jpegQuality;

  uint8_t *encodedBuf = nullptr;
  size_t encodedLen = 0;
  const uint32_t encStart = millis();
  bool encoded = false;

  if (config_.tuning.rotation != OV7670Rotation::Rot0) {
    uint16_t rotW = imgWidth;
    uint16_t rotH = imgHeight;
    if (!processor_.rotateFrame(srcBuf, srcLen, imgWidth, imgHeight, srcFmt,
                                config_.tuning.rotation, &rotW, &rotH)) {
      lastError_ = OV7670Error::OutOfMemory;
      ++failedCount_;
      return lastError_;
    }
    srcBuf = processor_.rotateBuffer();
    imgWidth = rotW;
    imgHeight = rotH;
  }

  if (targetFormat == OV7670ImageFormat::Jpeg) {
    encoded = OV7670Processor::encodeJpeg(srcBuf, srcLen, imgWidth, imgHeight, srcFmt, quality,
                                          &encodedBuf, &encodedLen);
  } else if (targetFormat == OV7670ImageFormat::Bmp) {
    encoded = OV7670Processor::encodeBmp(srcBuf, srcLen, imgWidth, imgHeight, srcFmt,
                                         &encodedBuf, &encodedLen);
  }
  const uint32_t encodeMs = millis() - encStart;

  if (!encoded || encodedBuf == nullptr || encodedLen == 0) {
    if (encodedBuf != nullptr) {
      free(encodedBuf);
    }
    lastError_ = OV7670Error::EncodeFailed;
    ++failedCount_;
    return lastError_;
  }

  OV7670CaptureMeta meta;
  meta.captureMs = captureMs;
  meta.encodeMs = encodeMs;
  meta.attempts = attempts;
  meta.framesUsed = framesUsed;
  meta.motionRejectedPct = (framesUsed > 1 && pixels > 0)
                               ? (100.0f * static_cast<float>(rejectedTotal) /
                                  (static_cast<float>(pixels) * (framesUsed - 1)))
                               : 0.0f;
  meta.phase = bestPhase;

  outImage.reset(encodedBuf, encodedLen, imgWidth, imgHeight, targetFormat, meta);
  ++captureCount_;
  lastError_ = OV7670Error::Ok;
  return OV7670Error::Ok;
}

OV7670Error OV7670Camera::setFrameSize(framesize_t frameSize) {
  if (frameSize >= FRAMESIZE_INVALID) {
    lastError_ = OV7670Error::InvalidArgument;
    return lastError_;
  }
  if (!hasConfig_) {
    lastError_ = OV7670Error::NotInitialized;
    return lastError_;
  }
  if (isReady() && activeFrameSize_ == frameSize) {
    return OV7670Error::Ok;
  }
  config_.frameSize = frameSize;
  return beginInternal_(config_, false);
}

OV7670Error OV7670Camera::setJpegQuality(uint8_t quality) {
  if (quality < 1 || quality > 100) {
    lastError_ = OV7670Error::InvalidArgument;
    return lastError_;
  }
  config_.jpegQuality = quality;
  lastError_ = OV7670Error::Ok;
  return lastError_;
}

OV7670Error OV7670Camera::setClock(uint8_t pllSel, uint8_t clkrcDiv) {
  if (!isReady()) {
    lastError_ = OV7670Error::NotInitialized;
    return lastError_;
  }
  if (pllSel > 3 || clkrcDiv > 63) {
    lastError_ = OV7670Error::InvalidArgument;
    return lastError_;
  }
  config_.tuning.pllSel = pllSel;
  config_.tuning.clkrcDiv = static_cast<int8_t>(clkrcDiv);

  const uint8_t oldDblv = ov7670::sccb::read(sccbAddr_, ov7670::reg::DBLV);
  ov7670::sccb::write(sccbAddr_, ov7670::reg::DBLV,
                      static_cast<uint8_t>((oldDblv & 0x3F) | ((pllSel & 0x03) << 6)));
  ov7670::sccb::write(sccbAddr_, ov7670::reg::CLKRC, clkrcDiv & 0x3F);
  delay(50);
  applyBandingFilter_();
  lastError_ = OV7670Error::Ok;
  return lastError_;
}

OV7670Error OV7670Camera::setOutputDrive(uint8_t driveLevel) {
  if (!isReady()) {
    lastError_ = OV7670Error::NotInitialized;
    return lastError_;
  }
  if (driveLevel > 3) {
    lastError_ = OV7670Error::InvalidArgument;
    return lastError_;
  }
  config_.tuning.outputDrive = driveLevel;
  ov7670::sccb::update(sccbAddr_, ov7670::reg::COM2, 0x03, driveLevel & 0x03);
  lastError_ = OV7670Error::Ok;
  return lastError_;
}

OV7670Error OV7670Camera::setXclkDrive(uint8_t capLevel) {
  if (!isReady()) {
    lastError_ = OV7670Error::NotInitialized;
    return lastError_;
  }
  if (capLevel > 3) {
    lastError_ = OV7670Error::InvalidArgument;
    return lastError_;
  }
  config_.tuning.xclkDriveCap = capLevel;
  gpio_set_drive_capability(static_cast<gpio_num_t>(config_.pins.xclk),
                            static_cast<gpio_drive_cap_t>(capLevel));
  lastError_ = OV7670Error::Ok;
  return lastError_;
}

OV7670Error OV7670Camera::setGainCeiling(uint8_t com9Value) {
  if (!isReady()) {
    lastError_ = OV7670Error::NotInitialized;
    return lastError_;
  }
  config_.tuning.gainCeiling = com9Value;
  ov7670::sccb::write(sccbAddr_, ov7670::reg::COM9, com9Value);
  lastError_ = OV7670Error::Ok;
  return lastError_;
}

OV7670Error OV7670Camera::setEdgeEnhancement(uint8_t edgeFactor) {
  if (!isReady()) {
    lastError_ = OV7670Error::NotInitialized;
    return lastError_;
  }
  if (edgeFactor > 31) {
    lastError_ = OV7670Error::InvalidArgument;
    return lastError_;
  }
  config_.tuning.edgeFactor = edgeFactor;
  ov7670::sccb::write(sccbAddr_, ov7670::reg::EDGE, edgeFactor & 0x1F);
  lastError_ = OV7670Error::Ok;
  return lastError_;
}

OV7670Error OV7670Camera::setMainsFrequency(bool is50Hz) {
  if (!isReady()) {
    lastError_ = OV7670Error::NotInitialized;
    return lastError_;
  }
  config_.tuning.mains50Hz = is50Hz;
  ov7670::sccb::update(sccbAddr_, ov7670::reg::COM11, 0x08, is50Hz ? 0x08 : 0x00);
  applyBandingFilter_();
  lastError_ = OV7670Error::Ok;
  return lastError_;
}

OV7670Error OV7670Camera::setUvSwap(bool enable) {
  if (!isReady()) {
    lastError_ = OV7670Error::NotInitialized;
    return lastError_;
  }
  config_.tuning.uvSwap = enable;
  ov7670::sccb::update(sccbAddr_, ov7670::reg::COM13, 0x01, enable ? 0x01 : 0x00);
  lastError_ = OV7670Error::Ok;
  return lastError_;
}

OV7670Error OV7670Camera::setMirrorFlip(bool hmirror, bool vflip) {
  if (!driverInitialized_) {
    lastError_ = OV7670Error::NotInitialized;
    return lastError_;
  }
  config_.tuning.hmirror = hmirror;
  config_.tuning.vflip = vflip;

  bool usedSensorApi = false;
  if (sensorPid_ != OV7670_PID) {
    sensor_t *sensor = esp_camera_sensor_get();
    if (sensor != nullptr && sensor->set_hmirror != nullptr && sensor->set_vflip != nullptr) {
      sensor->set_hmirror(sensor, hmirror ? 1 : 0);
      sensor->set_vflip(sensor, vflip ? 1 : 0);
      usedSensorApi = true;
    }
  }
  if (!usedSensorApi) {
    const uint8_t val = static_cast<uint8_t>(
        (hmirror ? ov7670::reg::MVFP_MIRROR_BIT : 0x00) |
        (vflip ? ov7670::reg::MVFP_VFLIP_BIT : 0x00));
    ov7670::sccb::update(sccbAddr_, ov7670::reg::MVFP,
                         ov7670::reg::MVFP_MIRROR_BIT | ov7670::reg::MVFP_VFLIP_BIT, val);
  }
  lastError_ = OV7670Error::Ok;
  return lastError_;
}

OV7670Error OV7670Camera::setRotation(OV7670Rotation rotation) {
  if (static_cast<uint8_t>(rotation) > static_cast<uint8_t>(OV7670Rotation::Rot270)) {
    lastError_ = OV7670Error::InvalidArgument;
    return lastError_;
  }
  config_.tuning.rotation = rotation;
  lastError_ = OV7670Error::Ok;
  return lastError_;
}

OV7670Error OV7670Camera::setBrightness(int8_t level) {
  if (!isReady()) {
    lastError_ = OV7670Error::NotInitialized;
    return lastError_;
  }
  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor != nullptr && sensor->set_brightness != nullptr && level >= -2 && level <= 2) {
    sensor->set_brightness(sensor, level);
  } else {
    ov7670::sccb::write(sccbAddr_, ov7670::reg::BRIGHT, encodeSignedMagnitude(level));
  }
  lastError_ = OV7670Error::Ok;
  return lastError_;
}

OV7670Error OV7670Camera::setContrast(int8_t level) {
  if (!isReady()) {
    lastError_ = OV7670Error::NotInitialized;
    return lastError_;
  }
  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor != nullptr && sensor->set_contrast != nullptr && level >= -2 && level <= 2) {
    sensor->set_contrast(sensor, level);
  } else {
    // Center contrast is 0x40 on OV7670 when adjusting directly
    const int raw = 0x40 + static_cast<int>(level) * 8;
    const uint8_t clamped = static_cast<uint8_t>(raw < 0 ? 0 : (raw > 255 ? 255 : raw));
    ov7670::sccb::write(sccbAddr_, ov7670::reg::CONTRAS, clamped);
  }
  lastError_ = OV7670Error::Ok;
  return lastError_;
}

OV7670Error OV7670Camera::setSaturation(int8_t level) {
  if (!isReady()) {
    lastError_ = OV7670Error::NotInitialized;
    return lastError_;
  }
  const int8_t clamped = (level < -2) ? -2 : ((level > 2) ? 2 : level);
  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor != nullptr && sensor->set_saturation != nullptr) {
    sensor->set_saturation(sensor, clamped);
    lastError_ = OV7670Error::Ok;
  } else {
    lastError_ = OV7670Error::UnsupportedSensor;
  }
  return lastError_;
}

OV7670Error OV7670Camera::setTestPattern(uint8_t mode) {
  if (!isReady()) {
    lastError_ = OV7670Error::NotInitialized;
    return lastError_;
  }
  testPattern_ = mode & 0x03;
  ov7670::sccb::update(sccbAddr_, ov7670::reg::SCALING_XSC, 0x80,
                       (testPattern_ & 0x01) ? 0x80 : 0x00);
  ov7670::sccb::update(sccbAddr_, ov7670::reg::SCALING_YSC, 0x80,
                       (testPattern_ & 0x02) ? 0x80 : 0x00);
  lastError_ = OV7670Error::Ok;
  return lastError_;
}

uint8_t OV7670Camera::readReg(uint8_t reg) const {
  if (!driverInitialized_ || sccbAddr_ == 0) {
    return 0;
  }
  return ov7670::sccb::read(sccbAddr_, reg);
}

void OV7670Camera::writeReg(uint8_t reg, uint8_t val) {
  if (!driverInitialized_ || sccbAddr_ == 0) {
    return;
  }
  ov7670::sccb::write(sccbAddr_, reg, val);
  if (reg == ov7670::reg::CLKRC || reg == ov7670::reg::DBLV) {
    delay(50);
    applyBandingFilter_();
  }
}

void OV7670Camera::updateReg(uint8_t reg, uint8_t mask, uint8_t val) {
  if (!driverInitialized_ || sccbAddr_ == 0) {
    return;
  }
  ov7670::sccb::update(sccbAddr_, reg, mask, val);
  if (reg == ov7670::reg::CLKRC || reg == ov7670::reg::DBLV) {
    delay(50);
    applyBandingFilter_();
  }
}

OV7670Timing OV7670Camera::readTiming() const {
  OV7670Timing tm;
  if (!driverInitialized_ || sccbAddr_ == 0 || sensorPid_ != OV7670_PID) {
    return tm;
  }

  const uint8_t clkrc = ov7670::sccb::read(sccbAddr_, ov7670::reg::CLKRC);
  const uint8_t dblv = ov7670::sccb::read(sccbAddr_, ov7670::reg::DBLV);
  static const uint8_t pllMul[4] = {1, 4, 6, 8};

  float clk = static_cast<float>(config_.tuning.xclkFreqHz) * pllMul[(dblv >> 6) & 0x03];
  if ((clkrc & 0x40) == 0) {
    clk /= static_cast<float>((clkrc & 0x3F) + 1) * 2.0f;
  }
  tm.internalClkHz = clk;

  const uint32_t dummyPx =
      (static_cast<uint32_t>(ov7670::sccb::read(sccbAddr_, ov7670::reg::EXHCH) & 0xF0) << 4) |
      ov7670::sccb::read(sccbAddr_, ov7670::reg::EXHCL);
  const uint32_t dummyRows =
      (static_cast<uint32_t>(ov7670::sccb::read(sccbAddr_, ov7670::reg::ADVFH)) << 8) |
      ov7670::sccb::read(sccbAddr_, ov7670::reg::ADVFL);

  tm.rowTimeUs = (784.0f + static_cast<float>(dummyPx)) * 2.0f / clk * 1e6f;
  tm.rowsPerFrame = 510 + dummyRows;
  tm.frameMs = tm.rowTimeUs * static_cast<float>(tm.rowsPerFrame) / 1000.0f;
  tm.fpsEst = (tm.frameMs > 0.0f) ? (1000.0f / tm.frameMs) : 0.0f;
  return tm;
}

OV7670Status OV7670Camera::getStatus() const {
  OV7670Status st;
  st.ready = isReady();
  st.psramFound = psramFound();
  st.sensorPid = sensorPid_;
  st.sccbAddr = sccbAddr_;
  st.frameSize = activeFrameSize_;
  st.pixelFormat = activePixelFormat_;
  st.xclkFreqHz = hasConfig_ ? config_.tuning.xclkFreqHz : 0;
  st.testPattern = testPattern_;
  st.captureCount = captureCount_;
  st.failedCount = failedCount_;
  st.glitchFrames = glitchFrames_;
  st.repairedFrames = repairedFrames_;
  st.lastError = lastError_;

  if (driverInitialized_ && sccbAddr_ != 0 && sensorPid_ == OV7670_PID) {
    st.timing = readTiming();
    const uint32_t aec =
        (static_cast<uint32_t>(ov7670::sccb::read(sccbAddr_, ov7670::reg::AECHH) & 0x3F) << 10) |
        (static_cast<uint32_t>(ov7670::sccb::read(sccbAddr_, ov7670::reg::AECH)) << 2) |
        (ov7670::sccb::read(sccbAddr_, ov7670::reg::COM1) & 0x03);
    st.exposureRows = aec;
    st.exposureMs = static_cast<float>(aec) * st.timing.rowTimeUs / 1000.0f;

    const uint8_t gainLo = ov7670::sccb::read(sccbAddr_, ov7670::reg::GAIN);
    const uint8_t gainHi = (ov7670::sccb::read(sccbAddr_, ov7670::reg::VREF) >> 6) & 0x03;
    float gain = 1.0f + static_cast<float>(gainLo & 0x0F) / 16.0f;
    for (int b = 4; b <= 7; ++b) {
      if ((gainLo & (1 << b)) != 0) {
        gain *= 2.0f;
      }
    }
    for (int b = 0; b <= 1; ++b) {
      if ((gainHi & (1 << b)) != 0) {
        gain *= 2.0f;
      }
    }
    st.gainX = gain;
  }

  return st;
}

void OV7670Camera::dumpRegisters(Print &out) const {
  if (!driverInitialized_ || sccbAddr_ == 0) {
    out.println("[OV7670] Camera not initialized; cannot dump registers.");
    return;
  }
  OV7670Diag::dumpRegisters(sccbAddr_, out);
}

void OV7670Camera::diagnoseHardware(Print &out) {
  if (!hasConfig_) {
    config_ = OV7670Config{};
  }
  end();
  OV7670Diag::diagnoseSccb(config_.pins, config_.tuning.xclkFreqHz, out);
}

uint32_t OV7670Camera::measureVsyncHz(uint32_t windowMs) const {
  if (!hasConfig_) {
    return 0;
  }
  return OV7670Diag::measureVsyncHz(config_.pins.vsync, windowMs);
}
