# RC522

Thư viện Arduino/PlatformIO điều khiển module đọc thẻ RFID **MFRC522 (ISO 14443A)** cho **ESP32 / ESP32-S3**, thiết kế **non-blocking** để chạy chung với `HCSR04` và `OV7670` trên **Core 1**, tách biệt hoàn toàn khỏi tác vụ mạng Wi-Fi/HTTP trên **Core 0**.

---

## 1. Tính năng chính

- **Tự chủ hoàn toàn trên `<SPI.h>` (không phụ thuộc thư viện ngoài)**:
  - Hỗ trợ tùy chọn chân SPI (`SCK`, `MOSI`, `MISO`, `CS`, `RST`) và tốc độ xung SPI (`4 MHz` mặc định an toàn cho dây jumper).
  - Giao thức ISO 14443A đầy đủ: `REQA`, `WUPA`, Anti-collision Cascade Level 1/2/3 cho **UID 4, 7 và 10 byte**, kiểm tra `BCC` và `CRC_A`, nhận diện loại thẻ từ `SAK` (`MIFARE Mini/1K/4K`, `Ultralight/NTAG`, `Plus`, `ISO 14443-4`, `ISO 18092`).
  - Timeout phần cứng (MFRC522 Timer 25 µs/tick) kết hợp **timeout phần mềm bằng `micros()`** → phân biệt rõ thẻ không có (`NoCard`) với treo chip/SPI (`HardwareFault`), không bao giờ treo vòng lặp.
- **Máy trạng thái chống quét lặp & Tự phục hồi (`RC522Reader`)**:
  - Theo dõi hiện diện bằng `WUPA`: giữ thẻ trên đầu đọc chỉ phát **đúng 1 sự kiện `CardTapped`** (không bắn lặp liên tiếp).
  - **Same-card cooldown (`2000 ms`)** và **Global cooldown (`300 ms`)**: chống dội khi nhấp thẻ nhẹ hoặc nhiễu RF.
  - **Auto Health-Check & Self-Recovery**: định kỳ kiểm tra `VersionReg` + trạng thái ăng-ten `TxControlReg` và tự động `reinit()` nếu module bị sụt áp hoặc treo thanh ghi.
- **Đa đầu đọc chung bus SPI (`RC522Manager`)**:
  - Quét vòng tròn tối đa `4` đầu đọc (ví dụ cổng `IN` và `OUT`), tùy chọn bật/tắt ăng-ten luân phiên (`multiplexAntenna`) khi 2 đầu đọc đặt gần nhau.
- **Sẵn sàng truyền liên nhân (`RC522CardEvent` là POD cố định)**:
  - Không cấp phát động (`String`), đẩy trực tiếp qua FreeRTOS Queue (`xQueueSend`) từ Core 1 sang Core 0.

---

## 2. Kiến trúc 2 nhân khuyến nghị (ESP32-S3)

```text
┌──────────────────────────────────────────────┐       FreeRTOS IPC        ┌──────────────────────────────────────────────┐
│            CORE 1 (APP_CPU / loop)           │                           │            CORE 0 (PRO_CPU / NetTask)        │
│                                              │                           │                                              │
│  1. HCSR04SpotManager.update()  (mỗi 60 ms)  │  SharedSpotSnapshot       │  - Duy trì Wi-Fi (STA)                       │
│     -> cập nhật dirtyMask                    │ ────────────────────────► │  - Gửi PATCH /spots/{id}                     │
│  2. RC522Reader.update()        (mỗi 40 ms)  │  Queue<RC522CardEvent>    │  - Gửi POST /sessions/in?card_id=<UID>       │
│     -> có CardTapped -> chụp OV7670 (tùy chọn)│ ────────────────────────► │    (kèm ảnh JPEG nếu có)                     │
│     -> xQueueSend(..., 0)                    │                           │                                              │
└──────────────────────────────────────────────┘                           └──────────────────────────────────────────────┘
```

---

## 3. Sơ đồ nối dây mặc định (ESP32-S3 N16R8)

> ⚠️ **Lưu ý phần cứng sống còn:**
> - **Chỉ cấp nguồn `3.3V`** cho RC522 (cấp `5V` sẽ hỏng chip MFRC522); nối chung `GND` với ESP32-S3.
> - **Tránh `GPIO 26–37`** (Flash / Octal PSRAM) và các chân mặc định của `OV7670` (`GPIO 4..17`), `HC-SR04` (`GPIO 1, 2, 38..41`).
> - Nếu dùng chung nguồn với Servo/HC-SR04, nên mắc tụ `100 nF` + `10 µF` sát chân `3.3V–GND` của RC522.

| Chân RC522 | GPIO ESP32-S3 (mặc định) | Ghi chú |
| :--- | :--- | :--- |
| **`3.3V` / `GND`** | `3.3V` / `GND` | Nguồn `3.3V` ổn định |
| **`SCK`** | `GPIO 18` | Dùng chung nếu ghép nhiều đầu đọc |
| **`MOSI`** | `GPIO 21` | Dùng chung nếu ghép nhiều đầu đọc |
| **`MISO`** | `GPIO 42` | Dùng chung nếu ghép nhiều đầu đọc |
| **`SDA` (`CS`)** | `GPIO 47` | Đầu đọc 1 (đầu đọc 2 có thể dùng `GPIO 3`) |
| **`RST`** | `GPIO 48` | Khuyến nghị nối để hỗ trợ hard-reset (hoặc đặt `-1` nếu kéo lên `3.3V`) |

---

## 4. Cài đặt

### Arduino IDE
Copy thư mục `driver/RC522` vào `Documents/Arduino/libraries/RC522` (hoặc dùng **Sketch → Include Library → Add .ZIP Library...**).

### PlatformIO (`platformio.ini`)
```ini
lib_extra_dirs = ../driver
```

---

## 5. Ví dụ nhanh

```cpp
#include <Arduino.h>
#include <RC522.h>
#include <SPI.h>

RC522Reader rfid;

void setup() {
  Serial.begin(115200);

  RC522ReaderConfig cfg;
  cfg.readerId = "GATE1";
  cfg.hardware.pins = RC522PinConfig::esp32s3Default();
  cfg.hardware.spi = &SPI;
  cfg.sameCardCooldownMs = 2000;

  if (rfid.begin(cfg) != RC522Error::Ok) {
    Serial.printf("RC522 init failed: %s\n",
                  rc522ErrorToString(rfid.getStatus().lastError));
  }
}

void loop() {
  if (rfid.update()) {
    RC522CardEvent ev;
    while (rfid.pollEvent(ev)) {
      if (ev.type == RC522EventType::CardTapped) {
        Serial.printf("Tapped card_id=%s (%s)\n",
                      ev.uid.hex, rc522PiccTypeToString(ev.uid.piccType));
      }
    }
  }
  delay(5);
}
```

Xem thêm trong thư mục `examples/`:
- `01_BasicUidRead`: Kiểm tra phần cứng (`VersionReg`), đọc UID 4/7/10 byte và loại thẻ.
- `02_TapDebounceSerial`: Dùng `RC522Reader` non-blocking, lọc lặp/cooldown và lệnh Serial (`status`, `reinit`, `gain <0..7>`).
- `03_Core1PeripheralsCore0Net`: Demo hoàn chỉnh 2 nhân ESP32-S3 (**Core 1** chạy `HCSR04SpotManager` + `RC522Reader`, **Core 0** chạy Wi-Fi + `HTTPClient`).

---

## 6. Tham khảo API chính

| Lớp | Hàm chính | Mô tả |
| :--- | :--- | :--- |
| **`RC522Hardware`** | `begin(cfg)`, `end()`, `reinit()`, `isReady()`, `checkHealth()` | Khởi tạo SPI/MFRC522, kiểm tra `VersionReg` và trạng thái ăng-ten |
| | `pollCardOnce(uid, useWakeup)`, `requestA()`, `wakeupA()`, `selectCard()`, `haltA()` | Đọc UID ISO 14443A 4/7/10 byte không treo |
| | `setAntennaOn()`, `setAntennaGain()`, `readReg()`, `writeReg()`, `calculateCrcA()` | Điều chỉnh ăng-ten/độ lợi và truy cập thanh ghi cấp thấp |
| **`RC522Reader`** | `begin(cfg)`, `end()`, `reset()`, `reinit()` | Vòng đời đầu đọc + thống kê |
| | `update()`, `sampleNow()`, `pollEvent(ev)`, `setCallback()` | Quét non-blocking, chống lặp, cooldown và nhận sự kiện |
| | `isCardPresent()`, `getCurrentUid()`, `getStatus()`, `setCooldowns()`, `setAntennaGain()` | Đọc trạng thái/thống kê và tinh chỉnh tham số khi chạy |
| **`RC522Manager`** | `addReader()`, `clear()`, `count()`, `getReader()`, `findReader()` | Quản lý tối đa `4` đầu đọc chung bus SPI |
| | `update()`, `pollEvent()`, `setCallback()`, `setMultiplexAntenna()` | Quét tuần tự và bật/tắt ăng-ten luân phiên |
