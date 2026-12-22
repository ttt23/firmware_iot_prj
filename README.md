# Firmware — Hệ thống bãi đỗ xe thông minh (Smart Parking System)

Thư mục `firmware/` tập trung các thư viện driver ngoại vi cho dự án hệ thống bãi đỗ xe thông minh chạy trên nền tảng **ESP32 / ESP32-S3** (khuyến nghị **`ESP32-S3 N16R8`**). Mã nguồn Arduino hoàn chỉnh (tích hợp toàn bộ thiết bị và kết nối mạng/backend) sẽ được bổ sung vào đây ở giai đoạn tiếp theo.

---

## 1. Cấu trúc thư mục

```text
firmware/
├── HCSR04/       # Thư viện cảm biến siêu âm HC-SR04 phát hiện trạng thái vị trí đỗ xe
├── LCD1602/      # Thư viện màn hình LCD1602 I2C (PCF8574) hiển thị dashboard & thông báo
├── OV7670/       # Thư viện camera OV7670 (No-FIFO) chụp ảnh biển số xe
├── RC522/        # Thư viện đầu đọc thẻ RFID MFRC522 (SPI)
├── SG90/          # Thư viện điều khiển servo barie SG90 (đang chờ cập nhật)
├── smart_parking/ # Sketch Arduino chính gộp HC-SR04, RC522, OV7670 & HTTP backend
└── README.md      # Tài liệu tổng quan thư mục firmware
```

---

## 2. Danh sách thư viện / module

| Module | Chức năng | Trạng thái | Tài liệu |
| :--- | :--- | :--- | :--- |
| **HCSR04** | Đo khoảng cách và nhận diện vị trí đỗ xe trống / có xe (quét nhiều cảm biến non-blocking) | Sẵn sàng | [HCSR04/README.md](./HCSR04/README.md) |
| **LCD1602** | Hiển thị trạng thái bãi đỗ xe và thông báo tạm thời qua I2C (PCF8574/PCF8574A) | Sẵn sàng | [LCD1602/README.md](./LCD1602/README.md) |
| **OV7670** | Khởi tạo, tinh chỉnh và chụp ảnh JPEG/BMP từ camera OV7670 (No-FIFO) trên PSRAM | Sẵn sàng | [OV7670/README.md](./OV7670/README.md) |
| **RC522** | Đọc thẻ RFID ISO 14443A qua SPI, chống quét lặp và hỗ trợ đa đầu đọc | Sẵn sàng | [RC522/README.md](./RC522/README.md) |
| **SG90** | Điều khiển servo barie đóng/mở cổng bãi đỗ xe | Đang cập nhật | — |

---

## 3. Yêu cầu môi trường & Cài đặt (Arduino IDE)

### Phần mềm & gói board
1. Cài đặt **Arduino IDE** (khuyến nghị phiên bản **2.x**).
2. Cài đặt gói board **`esp32` by Espressif Systems** trong **Boards Manager**.

### Cấu hình Board cơ bản (ESP32-S3 N16R8)
Trong menu **Tools**, thiết lập các thông số cơ bản:
- **Board**: `ESP32S3 Dev Module`
- **Flash Size**: `16MB (128Mb)`
- **Partition Scheme**: `16M Flash (3MB APP/9.9MB FATFS)` *(bắt buộc cho `smart_parking` vì firmware > 1.25 MB)*
- **PSRAM**: `OPI PSRAM`

### Cài đặt các thư viện cần thiết
1. Copy từng thư mục thư viện đã sẵn sàng (`HCSR04`, `LCD1602`, `OV7670`, `RC522`, và `SG90` khi hoàn thiện) vào thư mục thư viện của Arduino:

```text
Documents/Arduino/libraries/
```

Hoặc nén từng thư mục thành file `.zip` rồi thêm qua **Sketch → Include Library → Add .ZIP Library...**.

2. Cài thêm **`ArduinoJson`** (v7.x) từ **Library Manager** (dùng để parse JSON phản hồi từ backend trong `smart_parking`).

---

## 4. Sơ đồ nối dây tổng thể (ESP32-S3 N16R8)

Toàn bộ các chân đang dùng trong `smart_parking/` **không bị xung đột** và tránh dải cấm `GPIO 26–37` (Flash & Octal PSRAM nội bộ), `GPIO 19–20` (USB) và `GPIO 43–44` (UART0).

| Module | Tín hiệu | Chân ESP32-S3 | Ghi chú |
| :--- | :--- | :--- | :--- |
| **HC-SR04** | `TRIG` (dùng chung) | `GPIO 1` | Nối chung 3 cảm biến `A1`, `A2`, `A3` |
| **HC-SR04** | `ECHO` (`A1` / `A2` / `A3`) | `GPIO 2` / `GPIO 38` / `GPIO 39` | Mỗi ô 1 chân ECHO riêng |
| **OV7670** | `SIOD` / `SIOC` | `GPIO 4` / `GPIO 5` | Kéo lên 4.7 kΩ tới 3.3V |
| **OV7670** | `VSYNC` / `HREF` | `GPIO 6` / `GPIO 7` | Đồng bộ khung / dòng |
| **OV7670** | `D0..D6` / `D7` | `GPIO 8..14` / `GPIO 17` | Bus dữ liệu 8 bit |
| **OV7670** | `PCLK` / `XCLK` | `GPIO 15` / `GPIO 16` | Dây ngắn ≤ 10–15 cm |
| **RC522** | `SCK` / `MOSI` / `MISO` | `GPIO 18` / `GPIO 21` / `GPIO 42` | Bus SPI dùng chung 2 đầu đọc |
| **RC522** | `RST` (dùng chung) | `GPIO 48` | Hard-reset 1 lần chung |
| **RC522** | `CS` (`IN` / `OUT`) | `GPIO 47` / `GPIO 3` | Kéo HIGH trước khi mở SPI |
| **Active Buzzer + LED** | Điều khiển chung (Active High) | `GPIO 46` | Mắc song song qua Transistor NPN (rút dây Buzzer khi demo im lặng) |
| **Servo (SG90/MG90S)** | `Signal` (PWM 50 Hz) | `GPIO 40` | Nguồn ngoài 5V, bắt buộc chung GND; `LEDC_TIMER_1/CH_2` |

---

## 5. Mã nguồn Firmware chính (`firmware/smart_parking/`)

### Cấu trúc module
```text
firmware/smart_parking/
├── smart_parking.ino   # setup() khởi tạo module & chạy 4 task trên Core 1; loop() tự hủy
├── Config.h            # Tập trung toàn bộ chân GPIO, WiFi, Backend host/port, timeout, stack size
├── Logger.h            # Logger an toàn đa task (FreeRTOS mutex)
├── SharedState.h/.cpp  # Queue (gateInQueue, gateOutQueue), Mutex (cameraMutex, slotMutex), emptySlots
├── NetworkApi.h/.cpp   # initWiFi(), postBackendServer() (/sessions/in|out), postSpotState() (/spots/{id}/in|out)
├── CameraModule.h/.cpp   # initCamera(), capturePhoto()
├── FeedbackModule.h/.cpp # initFeedback(), playFeedback() (Buzzer + LED non-blocking qua esp_timer)
├── ServoModule.h/.cpp    # initServo(), openGateBarrier(), closeGateBarrierNow() (LEDC_TIMER_1/CH_2)
├── SpotTask.h/.cpp       # initSpots(), spotTask (HC-SR04 round-robin + retry hàng chờ đồng bộ)
└── GateTask.h/.cpp       # initRfid(), rfidScanTask, gateInTask, gateOutTask
```

### Các task FreeRTOS (Core 1)

| Task | Priority | Stack | Chức năng |
| :--- | :---: | :---: | :--- |
| `rfidScanTask` | `2` | `4096` | Quét 2 đầu đọc RC522, đẩy sự kiện `CardTapped` vào `gateInQueue` / `gateOutQueue` |
| `spotTask` | `1` | `8192` | Quét 3 cảm biến HC-SR04 round-robin, gửi `POST /spots/{id}/{in\|out}` và retry khi lỗi |
| `gateInTask` | `1` | `16384` | Xử lý thẻ vào: chụp ảnh OV7670 → `POST /sessions/in?card_id=...` → cập nhật `emptySlots` |
| `gateOutTask` | `1` | `16384` | Xử lý thẻ ra: chụp ảnh OV7670 → `POST /sessions/out?card_id=...` → cập nhật `emptySlots` |

### Cấu hình & Nạp firmware
1. Mở [smart_parking.ino](./smart_parking/smart_parking.ino) bằng **Arduino IDE 2.x**.
2. Chỉnh thông số WiFi / Backend / chân nối (nếu khác mặc định) trong [Config.h](./smart_parking/Config.h).
3. Thiết lập đúng menu **Tools** ở mục 3 (đặc biệt **Partition Scheme: `16M Flash (3MB APP/9.9MB FATFS)`** và **PSRAM: `OPI PSRAM`**).
4. Bấm **Upload** và mở **Serial Monitor** ở baud **`115200`** để theo dõi log khởi động và hoạt động của 4 task.
