#pragma once

#include <stddef.h>
#include <stdint.h>
#include "OV7670Types.h"
#include "img_converters.h"

/**
 * @brief Internal image processing & encoding pipeline for OV7670 frames.
 *
 * Manages reusable PSRAM work/accumulation buffers and implements:
 *  - JPEG encoding via fmt2jpg_cb() (bypasses frame2jpg()'s 128 KB truncation limit)
 *  - BMP encoding via fmt2bmp()
 *  - RGB565 1-byte PCLK-glitch phase detection & in-place repair
 *  - Multi-frame motion-aware temporal denoise for YUV422 and RGB565
 */
class OV7670Processor {
 public:
  static constexpr uint16_t PHASE_SEGMENT_PX = 32;
  static constexpr uint8_t MAX_DENOISE_FRAMES = 16;

  OV7670Processor() = default;
  ~OV7670Processor();

  OV7670Processor(const OV7670Processor &) = delete;
  OV7670Processor &operator=(const OV7670Processor &) = delete;

  void releaseBuffers();

  bool ensureWorkBuffer(size_t size);
  uint8_t *workBuffer() { return workBuf_; }
  size_t workBufferSize() const { return workBufSize_; }

  bool ensureRotateBuffer(size_t size);
  uint8_t *rotateBuffer() { return rotateBuf_; }
  size_t rotateBufferSize() const { return rotateBufSize_; }

  bool rotateFrame(const uint8_t *src, size_t srcLen, uint16_t width, uint16_t height,
                   pixformat_t fmt, OV7670Rotation rotation,
                   uint16_t *outWidth, uint16_t *outHeight);

  bool ensureDenoiseBuffers(size_t pixels);
  uint8_t *denoiseOutputBuffer() { return outBuf_; }

  static OV7670PhaseStats analyzeAndRepairRgb565Phase(
      uint8_t *buf, size_t len, uint16_t width, uint16_t height, bool repair);

  void denoiseInitRgb565(const uint8_t *ref565, size_t pixels);
  uint32_t denoiseAddRgb565(const uint8_t *cur565, const uint8_t *ref565,
                            size_t pixels, uint16_t motionThreshold);
  void denoiseFinishRgb565(size_t pixels);

  void denoiseInitYuv422(const uint8_t *refYuv, size_t pixels);
  uint32_t denoiseAddYuv422(const uint8_t *curYuv, const uint8_t *refYuv,
                            size_t pixels, uint16_t motionThreshold);
  void denoiseFinishYuv422(size_t pixels);

  static bool encodeJpeg(const uint8_t *src, size_t srcLen, uint16_t width,
                         uint16_t height, pixformat_t fmt, uint8_t quality,
                         uint8_t **outBuf, size_t *outLen);

  static bool encodeBmp(const uint8_t *src, size_t srcLen, uint16_t width,
                        uint16_t height, pixformat_t fmt, uint8_t **outBuf,
                        size_t *outLen);

 private:
  uint8_t *workBuf_ = nullptr;
  size_t workBufSize_ = 0;

  uint8_t *rotateBuf_ = nullptr;
  size_t rotateBufSize_ = 0;

  uint16_t *accBuf_ = nullptr;
  uint8_t *cntBuf_ = nullptr;
  uint8_t *outBuf_ = nullptr;
  size_t accPixels_ = 0;
};
