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
├── SG90/         # Thư viện điều khiển servo barie SG90 (đang chờ cập nhật)
├── README.md     # Tài liệu tổng quan thư mục firmware
└── <TBD>/        # (Giữ chỗ) Thư mục sketch Arduino chính sẽ bổ sung sau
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
- **PSRAM**: `OPI PSRAM`

### Cài đặt các thư viện trong `firmware/`
Copy từng thư mục thư viện đã sẵn sàng (`HCSR04`, `LCD1602`, `OV7670`, `RC522`, và `SG90` khi hoàn thiện) vào thư mục thư viện của Arduino:

```text
Documents/Arduino/libraries/
```

Hoặc nén từng thư mục thành file `.zip` rồi thêm qua **Sketch → Include Library → Add .ZIP Library...**.

---

## 4. Sơ đồ nối dây tổng thể *(Sẽ cập nhật)*

> **TBD:** Bảng phân chân tổng hợp và sơ đồ đấu nối hoàn chỉnh cho toàn bộ hệ thống sẽ được bổ sung sau khi tích hợp code Arduino chính.

Hiện tại, bạn có thể tham khảo gợi ý nối dây mặc định trong `README.md` của từng module con ở bảng mục 2. Khi lắp mạch trên **ESP32-S3 N16R8**, cần lưu ý **tránh sử dụng dải `GPIO 26–37`** (dành cho Flash & Octal PSRAM nội bộ).

---

## 5. Mã nguồn Firmware chính & Hướng dẫn nạp *(Sẽ cập nhật)*

> **TBD:** Phần này sẽ được bổ sung khi thêm sketch Arduino hoàn chỉnh, bao gồm:
> - Cách mở và cấu hình sketch chính (thông số Wi-Fi, địa chỉ Backend API, các hằng số phần cứng).
> - Quy trình biên dịch, nạp firmware lên board và kiểm tra qua Serial Monitor.
> - Ghi chú vận hành và xử lý sự cố thường gặp.
