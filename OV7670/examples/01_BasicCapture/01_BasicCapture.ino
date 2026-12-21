// ============================================================================
// 01_BasicCapture - Khoi tao OV7670 (No-FIFO) va chup anh JPEG/BMP tren ESP32-S3
//
// Lenh qua Serial Monitor (115200 baud, Newline):
//   c  : Chup 1 anh JPEG nhanh (1 khung)
//   d  : Chup 1 anh JPEG khu nhieu (4 khung)
//   b  : Chup 1 anh BMP goc
//   s  : Xem trang thai camera & PSRAM
// ============================================================================
#include <Arduino.h>
#include <OV7670Camera.h>

OV7670Camera camera;

static void printStatus() {
  const OV7670Status st = camera.getStatus();
  Serial.printf("[STAT] ready=%s, pid=0x%02X, size=%s, clk=%.2fMHz, fps_est=%.1f, exp=%.1fms, gain=%.2fx\n",
                st.ready ? "yes" : "no",
                st.sensorPid,
                ov7670FrameSizeName(st.frameSize),
                st.timing.internalClkHz / 1e6f,
                st.timing.fpsEst,
                st.exposureMs,
                st.gainX);
  Serial.printf("[STAT] captures=%lu, failed=%lu, glitch=%lu, repaired=%lu, freePSRAM=%u\n",
                static_cast<unsigned long>(st.captureCount),
                static_cast<unsigned long>(st.failedCount),
                static_cast<unsigned long>(st.glitchFrames),
                static_cast<unsigned long>(st.repairedFrames),
                static_cast<unsigned>(ESP.getFreePsram()));
}

static void runCapture(bool asBmp, uint8_t denoiseFrames) {
  const uint32_t psramBefore = ESP.getFreePsram();

  OV7670CaptureOptions opts;
  opts.denoiseFrames = denoiseFrames;

  OV7670Image img;
  const OV7670Error err = asBmp ? camera.captureBmp(img, opts) : camera.captureJpeg(img, opts);
  if (err != OV7670Error::Ok) {
    Serial.printf("[CAP] Failed: %s\n", ov7670ErrorToString(err));
    return;
  }

  const bool validJpeg = !asBmp && img.len >= 4 &&
                         img.data[0] == 0xFF && img.data[1] == 0xD8 &&
                         img.data[img.len - 2] == 0xFF && img.data[img.len - 1] == 0xD9;

  Serial.printf("[CAP] %s %ux%u, %u bytes | cap=%lums, enc=%lums, frames=%u, motion=%.1f%%%s\n",
                asBmp ? "BMP" : "JPEG",
                img.width,
                img.height,
                static_cast<unsigned>(img.len),
                static_cast<unsigned long>(img.meta.captureMs),
                static_cast<unsigned long>(img.meta.encodeMs),
                img.meta.framesUsed,
                img.meta.motionRejectedPct,
                asBmp ? "" : (validJpeg ? " [SOI/EOI OK]" : " [SOI/EOI BAD]"));

  img.release();
  Serial.printf("[MEM] Free PSRAM: before=%u, after release=%u\n",
                static_cast<unsigned>(psramBefore),
                static_cast<unsigned>(ESP.getFreePsram()));
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== OV7670Camera 01_BasicCapture ===");

  OV7670Config cfg;
  cfg.pins = OV7670PinConfig::esp32s3Default();
  cfg.frameSize = FRAMESIZE_VGA;
  cfg.pixelFormat = PIXFORMAT_YUV422;
  cfg.jpegQuality = 90;
  cfg.logStream = &Serial;
  cfg.logLevel = OV7670LogLevel::Info;

  const OV7670Error err = camera.begin(cfg);
  if (err != OV7670Error::Ok) {
    Serial.printf("[INIT] Failed: %s\n", ov7670ErrorToString(err));
    camera.diagnoseHardware(Serial);
    return;
  }

  printStatus();
  runCapture(false, 1);
}

void loop() {
  static uint32_t lastAutoCapture = 0;

  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == 'c' || c == 'C') {
      runCapture(false, 1);
      lastAutoCapture = millis();
    } else if (c == 'd' || c == 'D') {
      runCapture(false, 4);
      lastAutoCapture = millis();
    } else if (c == 'b' || c == 'B') {
      runCapture(true, 1);
      lastAutoCapture = millis();
    } else if (c == 's' || c == 'S') {
      printStatus();
    }
  }

  if (camera.isReady() && millis() - lastAutoCapture >= 10000) {
    lastAutoCapture = millis();
    runCapture(false, 1);
  }
  delay(10);
}
