#include "CameraModule.h"

#include <Arduino.h>
#include "Config.h"
#include "Logger.h"
#include "SharedState.h"

namespace {

OV7670Camera s_camera;

}  // namespace

bool initCamera() {
  if (cameraMutex == nullptr) {
    cameraMutex = xSemaphoreCreateMutex();
    if (cameraMutex == nullptr) {
      LOG_E("CAM", "Khong tao duoc cameraMutex");
      return false;
    }
  }

  OV7670Config cfg;
  cfg.pins        = OV7670PinConfig::esp32s3Default();
  cfg.frameSize   = FRAMESIZE_VGA;
  cfg.pixelFormat = PIXFORMAT_YUV422;
  cfg.jpegQuality = CAMERA_JPEG_QUALITY;
  cfg.warmupMs    = CAMERA_WARMUP_MS;
  cfg.logStream   = &Serial;
  cfg.logLevel    = OV7670LogLevel::Info;

  const OV7670Error err = s_camera.begin(cfg);
  if (err != OV7670Error::Ok) {
    LOG_E("CAM", "Khoi tao OV7670 that bai: %s", ov7670ErrorToString(err));
    s_camera.diagnoseHardware(Serial);
    return false;
  }

  const OV7670Status st = s_camera.getStatus();
  LOG_I("CAM", "OV7670 san sang (PID=0x%02X, size=%s, fps_est=%.1f, freePSRAM=%u bytes)",
        st.sensorPid,
        ov7670FrameSizeName(st.frameSize),
        st.timing.fpsEst,
        static_cast<unsigned>(ESP.getFreePsram()));
  return true;
}

bool capturePhoto(OV7670Image& outImage) {
  outImage.release();  // Luon xoa anh cu truoc khi chup

  if (cameraMutex == nullptr) {
    LOG_E("CAM", "cameraMutex chua duoc khoi tao");
    return false;
  }

  if (xSemaphoreTake(cameraMutex, pdMS_TO_TICKS(CAMERA_MUTEX_TIMEOUT_MS)) != pdTRUE) {
    LOG_W("CAM", "Het thoi gian cho cameraMutex");
    return false;
  }

  bool ok = false;
  if (!s_camera.isReady()) {
    LOG_E("CAM", "Camera chua san sang (%s)", ov7670ErrorToString(s_camera.getLastError()));
  } else {
    OV7670CaptureOptions opts;
    opts.denoiseFrames      = CAMERA_DENOISE_FRAMES;
    opts.flushBeforeCapture = 0;

    const OV7670Error err = s_camera.captureJpeg(outImage, opts);
    if (err != OV7670Error::Ok || !outImage.valid()) {
      LOG_E("CAM", "Chup anh that bai (%s)", ov7670ErrorToString(err));
      outImage.release();
    } else {
      LOG_I("CAM", "Da chup JPEG %ux%u, %u bytes (cap=%lu ms, enc=%lu ms)",
            outImage.width,
            outImage.height,
            static_cast<unsigned>(outImage.len),
            static_cast<unsigned long>(outImage.meta.captureMs),
            static_cast<unsigned long>(outImage.meta.encodeMs));
      ok = true;
    }
  }

  xSemaphoreGive(cameraMutex);  // Nha mutex ngay sau khi chup, truoc khi POST HTTP
  return ok;
}
