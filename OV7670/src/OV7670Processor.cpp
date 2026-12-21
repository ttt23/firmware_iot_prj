#include "OV7670Processor.h"

#include <Arduino.h>
#include <stdlib.h>
#include <string.h>

namespace {

struct JpegSink {
  uint8_t *buf;
  size_t cap;
  size_t len;
};

size_t jpegSinkWrite(void *arg, size_t index, const void *data, size_t len) {
  JpegSink *sink = static_cast<JpegSink *>(arg);
  if (index + len > sink->cap) {
    return 0;
  }
  memcpy(sink->buf + index, data, len);
  if (index + len > sink->len) {
    sink->len = index + len;
  }
  return len;
}

inline uint16_t readRgb565BE(const uint8_t *p) {
  return static_cast<uint16_t>((p[0] << 8) | p[1]);
}

inline uint32_t pixelDiff565(uint16_t a, uint16_t b) {
  const int dr = static_cast<int>(a >> 11) - static_cast<int>(b >> 11);
  const int dg = static_cast<int>((a >> 5) & 0x3F) - static_cast<int>((b >> 5) & 0x3F);
  const int db = static_cast<int>(a & 0x1F) - static_cast<int>(b & 0x1F);
  return static_cast<uint32_t>(abs(dr) * 2 + abs(dg) + abs(db) * 2);
}

inline void decodeRgb565(const uint8_t *p, uint8_t &r, uint8_t &g, uint8_t &b) {
  const uint16_t v = readRgb565BE(p);
  const uint8_t r5 = static_cast<uint8_t>(v >> 11);
  const uint8_t g6 = static_cast<uint8_t>((v >> 5) & 0x3F);
  const uint8_t b5 = static_cast<uint8_t>(v & 0x1F);
  r = static_cast<uint8_t>((r5 << 3) | (r5 >> 2));
  g = static_cast<uint8_t>((g6 << 2) | (g6 >> 4));
  b = static_cast<uint8_t>((b5 << 3) | (b5 >> 2));
}

inline uint8_t *allocImageMem(size_t size) {
  return static_cast<uint8_t *>(psramFound() ? ps_malloc(size) : malloc(size));
}

}  // namespace

OV7670Processor::~OV7670Processor() {
  releaseBuffers();
}

void OV7670Processor::releaseBuffers() {
  if (workBuf_ != nullptr) {
    free(workBuf_);
    workBuf_ = nullptr;
  }
  workBufSize_ = 0;

  if (accBuf_ != nullptr) {
    free(accBuf_);
    accBuf_ = nullptr;
  }
  if (cntBuf_ != nullptr) {
    free(cntBuf_);
    cntBuf_ = nullptr;
  }
  if (outBuf_ != nullptr) {
    free(outBuf_);
    outBuf_ = nullptr;
  }
  accPixels_ = 0;
}

bool OV7670Processor::ensureWorkBuffer(size_t size) {
  if (size == 0) {
    return false;
  }
  if (workBuf_ != nullptr && workBufSize_ >= size) {
    return true;
  }
  free(workBuf_);
  workBuf_ = allocImageMem(size);
  workBufSize_ = (workBuf_ != nullptr) ? size : 0;
  return workBuf_ != nullptr;
}

bool OV7670Processor::ensureDenoiseBuffers(size_t pixels) {
  if (pixels == 0 || !psramFound()) {
    return false;
  }
  if (accBuf_ != nullptr && cntBuf_ != nullptr && outBuf_ != nullptr && accPixels_ >= pixels) {
    return true;
  }

  free(accBuf_);
  free(cntBuf_);
  free(outBuf_);
  accBuf_ = static_cast<uint16_t *>(ps_malloc(pixels * 3 * sizeof(uint16_t)));
  cntBuf_ = static_cast<uint8_t *>(ps_malloc(pixels));
  outBuf_ = static_cast<uint8_t *>(ps_malloc(pixels * 3));

  if (accBuf_ == nullptr || cntBuf_ == nullptr || outBuf_ == nullptr) {
    free(accBuf_);
    free(cntBuf_);
    free(outBuf_);
    accBuf_ = nullptr;
    cntBuf_ = nullptr;
    outBuf_ = nullptr;
    accPixels_ = 0;
    return false;
  }

  accPixels_ = pixels;
  return true;
}

OV7670PhaseStats OV7670Processor::analyzeAndRepairRgb565Phase(
    uint8_t *buf, size_t len, uint16_t width, uint16_t height, bool repair) {
  OV7670PhaseStats stats;
  const size_t expected = static_cast<size_t>(width) * height * 2;
  if (buf == nullptr || len < expected || width < 2 || height == 0) {
    stats.sizeMismatch = true;
    return stats;
  }

  const uint16_t segsPerRow = (width + PHASE_SEGMENT_PX - 1) / PHASE_SEGMENT_PX;
  const uint32_t segCount = static_cast<uint32_t>(segsPerRow) * height;
  int8_t *phase = static_cast<int8_t *>(malloc(segCount));
  if (phase == nullptr) {
    return stats;
  }
  stats.segments = segCount;

  // Pass 1: score smoothness at offset 0 vs offset 1 on each segment
  uint32_t idx = 0;
  for (uint16_t y = 0; y < height; ++y) {
    for (uint16_t x = 0; x < width; x += PHASE_SEGMENT_PX, ++idx) {
      const uint16_t n = (width - x < PHASE_SEGMENT_PX) ? (width - x) : PHASE_SEGMENT_PX;
      const size_t offset = (static_cast<size_t>(y) * width + x) * 2;
      const uint16_t n1 = (offset + 2 * n < len) ? n : static_cast<uint16_t>(n - 1);
      if (n1 < 4) {
        phase[idx] = -1;
        continue;
      }

      uint32_t c0 = 0;
      uint32_t c1 = 0;
      uint16_t p0 = readRgb565BE(buf + offset);
      uint16_t p1 = readRgb565BE(buf + offset + 1);
      for (uint16_t i = 1; i < n1; ++i) {
        const uint16_t q0 = readRgb565BE(buf + offset + 2 * i);
        const uint16_t q1 = readRgb565BE(buf + offset + 1 + 2 * i);
        c0 += pixelDiff565(q0, p0);
        c1 += pixelDiff565(q1, p1);
        p0 = q0;
        p1 = q1;
      }

      const uint32_t minGap = static_cast<uint32_t>(n1) * 3;
      if (c1 * 10 < c0 * 6 && c0 - c1 > minGap) {
        phase[idx] = 1;
      } else if (c0 * 10 < c1 * 6 && c1 - c0 > minGap) {
        phase[idx] = 0;
      } else {
        phase[idx] = -1;
      }
    }
  }

  // Pass 2: propagate phase across flat/ambiguous segments
  int8_t prev = 0;
  for (uint32_t i = 0; i < segCount; ++i) {
    if (phase[i] >= 0) {
      prev = phase[i];
      break;
    }
  }
  for (uint32_t i = 0; i < segCount; ++i) {
    if (phase[i] < 0) {
      phase[i] = prev;
    } else {
      if (i > 0 && phase[i] != prev) {
        ++stats.switches;
      }
      prev = phase[i];
    }
    if (phase[i] == 1) {
      ++stats.shifted;
    }
  }

  // Pass 3: shift 1-byte misaligned segments left in-place
  if (repair && stats.shifted > 0) {
    idx = 0;
    for (uint16_t y = 0; y < height; ++y) {
      for (uint16_t x = 0; x < width; x += PHASE_SEGMENT_PX, ++idx) {
        if (phase[idx] != 1) {
          continue;
        }
        const uint16_t n = (width - x < PHASE_SEGMENT_PX) ? (width - x) : PHASE_SEGMENT_PX;
        const size_t offset = (static_cast<size_t>(y) * width + x) * 2;
        const size_t segBytes = static_cast<size_t>(n) * 2;
        if (offset + segBytes < len) {
          memmove(buf + offset, buf + offset + 1, segBytes);
        } else {
          memmove(buf + offset, buf + offset + 1, segBytes - 1);
          buf[offset + segBytes - 1] = (segBytes >= 3) ? buf[offset + segBytes - 3] : buf[offset];
        }
      }
    }
  }

  free(phase);
  return stats;
}

void OV7670Processor::denoiseInitRgb565(const uint8_t *ref565, size_t pixels) {
  for (size_t i = 0; i < pixels; ++i) {
    uint8_t r = 0, g = 0, b = 0;
    decodeRgb565(ref565 + 2 * i, r, g, b);
    // esp32-camera PIXFORMAT_RGB888 byte order is B, G, R
    accBuf_[3 * i] = b;
    accBuf_[3 * i + 1] = g;
    accBuf_[3 * i + 2] = r;
    cntBuf_[i] = 1;
  }
}

uint32_t OV7670Processor::denoiseAddRgb565(
    const uint8_t *cur565, const uint8_t *ref565, size_t pixels, uint16_t motionThreshold) {
  uint32_t rejected = 0;
  for (size_t i = 0; i < pixels; ++i) {
    uint8_t r = 0, g = 0, b = 0;
    uint8_t rr = 0, rg = 0, rb = 0;
    decodeRgb565(cur565 + 2 * i, r, g, b);
    decodeRgb565(ref565 + 2 * i, rr, rg, rb);
    const uint16_t diff = static_cast<uint16_t>(abs(r - rr) + abs(g - rg) + abs(b - rb));
    if (diff > motionThreshold) {
      ++rejected;
      continue;
    }
    accBuf_[3 * i] += b;
    accBuf_[3 * i + 1] += g;
    accBuf_[3 * i + 2] += r;
    ++cntBuf_[i];
  }
  return rejected;
}

void OV7670Processor::denoiseFinishRgb565(size_t pixels) {
  for (size_t i = 0; i < pixels; ++i) {
    const uint16_t n = cntBuf_[i];
    const uint16_t half = n >> 1;
    outBuf_[3 * i] = static_cast<uint8_t>((accBuf_[3 * i] + half) / n);
    outBuf_[3 * i + 1] = static_cast<uint8_t>((accBuf_[3 * i + 1] + half) / n);
    outBuf_[3 * i + 2] = static_cast<uint8_t>((accBuf_[3 * i + 2] + half) / n);
  }
}

void OV7670Processor::denoiseInitYuv422(const uint8_t *refYuv, size_t pixels) {
  const size_t bytes = pixels * 2;
  for (size_t i = 0; i < bytes; ++i) {
    accBuf_[i] = refYuv[i];
  }
  memset(cntBuf_, 1, pixels / 2);
}

uint32_t OV7670Processor::denoiseAddYuv422(
    const uint8_t *curYuv, const uint8_t *refYuv, size_t pixels, uint16_t motionThreshold) {
  uint32_t rejected = 0;
  const size_t groups = pixels / 2;
  for (size_t gi = 0; gi < groups; ++gi) {
    const uint8_t *c = curYuv + 4 * gi;
    const uint8_t *r = refYuv + 4 * gi;
    const uint16_t diff = static_cast<uint16_t>(abs(c[0] - r[0]) + abs(c[2] - r[2]));
    if (diff > motionThreshold) {
      rejected += 2;
      continue;
    }
    uint16_t *acc = accBuf_ + 4 * gi;
    acc[0] += c[0];
    acc[1] += c[1];
    acc[2] += c[2];
    acc[3] += c[3];
    ++cntBuf_[gi];
  }
  return rejected;
}

void OV7670Processor::denoiseFinishYuv422(size_t pixels) {
  const size_t groups = pixels / 2;
  for (size_t gi = 0; gi < groups; ++gi) {
    const uint16_t n = cntBuf_[gi];
    const uint16_t half = n >> 1;
    for (int k = 0; k < 4; ++k) {
      outBuf_[4 * gi + k] = static_cast<uint8_t>((accBuf_[4 * gi + k] + half) / n);
    }
  }
}

bool OV7670Processor::encodeJpeg(
    const uint8_t *src, size_t srcLen, uint16_t width, uint16_t height,
    pixformat_t fmt, uint8_t quality, uint8_t **outBuf, size_t *outLen) {
  if (src == nullptr || srcLen == 0 || outBuf == nullptr || outLen == nullptr) {
    return false;
  }
  *outBuf = nullptr;
  *outLen = 0;

  if (quality < 1) {
    quality = 1;
  } else if (quality > 100) {
    quality = 100;
  }

  JpegSink sink = {};
  sink.cap = srcLen + 4096;
  sink.buf = allocImageMem(sink.cap);
  if (sink.buf == nullptr) {
    return false;
  }

  const bool ok = fmt2jpg_cb(
      const_cast<uint8_t *>(src), srcLen, width, height, fmt, quality, jpegSinkWrite, &sink);
  if (!ok || sink.len == 0) {
    free(sink.buf);
    return false;
  }

  *outBuf = sink.buf;
  *outLen = sink.len;
  return true;
}

bool OV7670Processor::encodeBmp(
    const uint8_t *src, size_t srcLen, uint16_t width, uint16_t height,
    pixformat_t fmt, uint8_t **outBuf, size_t *outLen) {
  if (src == nullptr || srcLen == 0 || outBuf == nullptr || outLen == nullptr) {
    return false;
  }
  *outBuf = nullptr;
  *outLen = 0;

  const bool ok = fmt2bmp(const_cast<uint8_t *>(src), srcLen, width, height, fmt, outBuf, outLen);
  if (!ok || *outBuf == nullptr || *outLen == 0) {
    if (*outBuf != nullptr) {
      free(*outBuf);
      *outBuf = nullptr;
    }
    *outLen = 0;
    return false;
  }
  return true;
}
