# OV7670Camera

Thư viện Arduino/PlatformIO bọc cảm biến **OV7670 (No-FIFO)** cho **ESP32-S3 (khuyến nghị bản N16R8 có OPI PSRAM)**, xây dựng trên `esp_camera.h` (`LCD_CAM` + GDMA) và `img_converters.h` có sẵn trong gói `arduino-esp32`.

Thư viện tách biệt hoàn toàn khỏi Wi-Fi/HTTP để dùng gọn cho các bài toán IoT đa thiết bị (ví dụ cổng bãi xe kết hợp RFID, Servo barie, LCD...).

---

## 1. Tính năng chính

- **Khởi tạo & tinh chỉnh OV7670 đã kiểm chứng cho dây jumper ESP32-S3**:
  - `XCLK = 10 MHz` (đạt chuẩn tối thiểu của datasheet), `PLL x4`, tự động chọn `CLKRC` (`0x01` cho VGA ~12.5 fps / `PCLK` ~10 MHz; `0x00` cho QVGA/QQVGA ~25 fps).
  - Tự đặt `COM2` output drive `1x` và `XCLK` GPIO drive `0` để triệt tiêu ringing trên dây jumper gây loang màu.
  - Tự sửa thứ tự byte `YUYV` (`COM13` bit 0) khi dùng `PIXFORMAT_YUV422`, và tự tính thanh ghi lọc nhấp nháy đèn điện lưới (`50 Hz` / `60 Hz`) theo clock hiện tại.
- **Chụp ảnh an toàn trên PSRAM (RAII)**:
  - `captureJpeg()` dùng `fmt2jpg_cb()` ghi ra bộ đệm PSRAM, **không bị cắt cụt ảnh VGA ở mốc 128 KB** như `frame2jpg()`.
  - `captureBmp()` xuất ảnh `.bmp` gốc không nén, `captureRaw()`/`returnRaw()` cho phép mượn trực tiếp `camera_fb_t*`.
  - Hỗ trợ tùy chọn **khử nhiễu nhiều khung có chống bóng ma** (`denoiseFrames = 1..16`) và **tự sửa lệch pha byte RGB565** nếu chọn `PIXFORMAT_RGB565`.
  - `OV7670Image` tự động `free()` bộ đệm khi ra khỏi scope hoặc gọi `.release()`, tránh rò rỉ PSRAM.
- **Vòng đời & chẩn đoán phần cứng**:
  - `begin()`, `end()`, `reinit()`, `warmup()`, `flushFrames()`.
  - Tinh chỉnh khi đang chạy: `setFrameSize()`, `setJpegQuality()`, `setClock()`, `setMirrorFlip()`, `setBrightness()`, `setContrast()`, `setGainCeiling()`, `setEdgeEnhancement()`, `setMainsFrequency()`, `setTestPattern()`.
  - Đọc/ghi trực tiếp thanh ghi SCCB (`readReg()`, `writeReg()`, `updateReg()`), `getStatus()`, `diagnoseHardware()`, `dumpRegisters()`, `measureVsyncHz()`.

---

## 2. Sơ đồ nối dây mặc định (ESP32-S3 N16R8)

> **Lưu ý phần cứng sống còn trên ESP32-S3 N16R8:**
> - **Tuyệt đối tránh GPIO 26–37** (bus Flash & Octal PSRAM nội bộ).
> - **Chỉ cấp nguồn 3.3V** cho OV7670, nối chung **GND**.
> - `SIOD` / `SIOC` cần điện trở **kéo lên 4.7 kΩ lên 3.3V** (nếu module chưa có sẵn), nối **thẳng**, không mắc nối tiếp.
> - Nếu dự án có thêm **Servo** (LEDC) hoặc **LCD I2C**, có thể đổi `pins.ledcTimer`, `pins.ledcChannel`, `pins.sccbI2cPort` trong `OV7670PinConfig` để không đụng ngoại vi.

| Chân OV7670 | ESP32-S3 (mặc định) | Ghi chú |
| :--- | :--- | :--- |
| `3V3` / `GND` | `3.3V` / `GND` | Nguồn 3.3V ổn định |
| `PWDN` | `GND` (`pwdn = -1`) | Hoặc gắn GPIO nếu muốn ngủ sâu |
| `RESET` | `3.3V` (`reset = -1`) | Hoặc gắn GPIO |
| `SIOD` / `SIOC` | `GPIO 4` / `GPIO 5` | Kéo lên 4.7 kΩ tới 3.3V |
| `VSYNC` / `HREF` | `GPIO 6` / `GPIO 7` | Đồng bộ khung / dòng |
| `PCLK` / `XCLK` | `GPIO 15` / `GPIO 16` | Dây ngắn (≤ 10–15 cm), tách xa nhau nếu có thể |
| `D0..D6` | `GPIO 8..14` | Bus dữ liệu 7 bit thấp |
| `D7` | `GPIO 17` | Data bit 7 |

---

## 3. Cài đặt

### Arduino IDE
1. Copy hoặc nén thư mục `driver/OV7670` vào thư mục `Documents/Arduino/libraries/OV7670` (hoặc dùng **Sketch → Include Library → Add .ZIP Library...**).
2. Trong menu **Tools**:
   - **Board**: `ESP32S3 Dev Module`
   - **Flash Size**: `16MB (128Mb)`
   - **PSRAM**: `OPI PSRAM`

### PlatformIO (`platformio.ini`)
```ini
[env:esp32-s3-devkitc-1]
platform = espressif32
board = esp32-s3-devkitc-1
framework = arduino
board_build.arduino.memory_type = qio_opi
build_flags = -DBOARD_HAS_PSRAM
lib_extra_dirs = ../driver
```

---

## 4. Ví dụ nhanh

```cpp
#include <Arduino.h>
#include <OV7670Camera.h>

OV7670Camera camera;

void setup() {
  Serial.begin(115200);

  OV7670Config cfg;
  cfg.pins = OV7670PinConfig::esp32s3Default();
  cfg.frameSize = FRAMESIZE_VGA;       // 640x480
  cfg.pixelFormat = PIXFORMAT_YUV422;  // YUYV (anh sach, it nhieu)
  cfg.jpegQuality = 90;
  cfg.logStream = &Serial;

  if (camera.begin(cfg) != OV7670Error::Ok) {
    camera.diagnoseHardware(Serial);
    return;
  }
}

void loop() {
  OV7670Image jpg;
  if (camera.captureJpeg(jpg) == OV7670Error::Ok) {
    Serial.printf("Captured %ux%u JPEG (%u bytes)\n",
                  jpg.width, jpg.height, static_cast<unsigned>(jpg.len));
    // Gui jpg.data, jpg.len qua HTTP/MQTT/... tai day
  }
  delay(5000);
}
```

Xem thêm trong thư mục `examples/`:
- `01_BasicCapture`: Chụp JPEG nhanh, JPEG khử nhiễu đa khung, BMP và kiểm tra không rò rỉ PSRAM.
- `02_SessionClientDemo`: Ghép gọn với `HTTPClient` gửi ảnh `POST /sessions/in` cho hệ thống bãi xe.
- `03_HardwareDiagnostics`: Lệnh Serial kiểm tra chân SCCB/GPIO, dump thanh ghi, đo VSYNC FPS và bật test pattern.
- `04_WebServer`: Web Server HTTP (`/capture`, `/capture?format=bmp`, `/status`) tương thích trực tiếp với `web_viewer.py`.

---

## 5. Tham khảo API chính

| Nhóm | Hàm / Kiểu | Mô tả |
| :--- | :--- | :--- |
| **Vòng đời** | `begin(cfg)`, `end()`, `reinit(retries, delayMs)`, `isReady()`, `warmup(ms)`, `flushFrames(n)` | Khởi tạo, phục hồi khi lỗi, làm ấm AEC/AWB, xả khung cũ |
| **Chụp ảnh** | `captureJpeg(img, opts)`, `captureBmp(img, opts)`, `captureRaw()`, `returnRaw(fb)` | Chụp ra `OV7670Image` (tự giải phóng PSRAM) hoặc mượn raw buffer |
| **Tinh chỉnh** | `setFrameSize()`, `setJpegQuality()`, `setClock()`, `setMirrorFlip()`, `setBrightness()`, `setContrast()`, `setGainCeiling()`, `setEdgeEnhancement()`, `setMainsFrequency()`, `setOutputDrive()`, `setXclkDrive()`, `setTestPattern()` | Điều chỉnh cấu hình sensor khi đang chạy |
| **Chẩn đoán** | `getStatus()`, `getLastError()`, `readTiming()`, `readReg()`, `writeReg()`, `updateReg()`, `dumpRegisters()`, `diagnoseHardware()`, `measureVsyncHz()`, `setLogStream()` | Theo dõi thông số phơi sáng/gain/FPS và kiểm tra dây phần cứng |
