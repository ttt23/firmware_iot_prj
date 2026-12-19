# HCSR04

Thư viện Arduino/PlatformIO điều khiển cảm biến siêu âm **HC-SR04** và nhận diện trạng thái **vị trí đỗ xe (Empty / Occupied)** cho **ESP32 / ESP32-S3**, tối ưu cho mô hình bãi đỗ xe mini nhiều cảm biến.

---

## 1. Tính năng chính

- **Đo khoảng cách an toàn, không treo vòng lặp**:
  - Tính timeout tự động theo `maxDistanceCm` (mặc định `100 cm` ≈ `7.7 ms`, không bị treo `1 s` như `pulseIn()` mặc định).
  - Phát hiện lỗi dây/cảm biến `ECHO` bị kẹt mức cao (`EchoStuckHigh`).
  - Hỗ trợ bù vận tốc âm theo nhiệt độ (`temperatureC`) và lọc trung vị (`readMedian()`).
- **Nhận diện vị trí đỗ ổn định (`HCSR04Spot`)**:
  - Ngưỡng mặc định cho mô hình mini: **`thresholdCm = 15.0 cm`** (`> 15 cm` → `EMPTY` / `0`, `<= 15 cm` → `OCCUPIED` / `1`).
  - **Hysteresis (`1.5 cm`)**: Chống nhấp nháy `0 ↔ 1` khi xe đỗ ngay sát vạch ngưỡng.
  - **Debounce + Rolling Median**: Lọc trung vị cửa sổ trượt (`3` mẫu) và yêu cầu ổn định liên tiếp (`3` mẫu & `>= 400 ms`) mới báo đổi trạng thái.
  - **Timeout = Trống (`treatTimeoutAsEmpty = true`)**: Khi không có vật cản hoặc ngoài tầm đo, tự động xem là vị trí trống.
- **Quét nhiều cảm biến không giao thoa sóng (`HCSR04SpotManager`)**:
  - Quét tuần tự vòng tròn từng cảm biến với khoảng nghỉ mặc định `60 ms` (`interSensorDelayMs`), tránh sóng siêu âm của ô này dội sang ô bên cạnh.
  - Hoàn toàn **non-blocking** dùng `millis()`, không ảnh hưởng đến Wi-Fi, HTTP hay Camera chạy chung trên cùng ESP32.

---

## 2. Lưu ý phần cứng & Sơ đồ chân gợi ý (ESP32-S3 N16R8)

> ⚠️ **Quan trọng về mức điện áp và đấu nối chân `ECHO`:**
> - Cảm biến HC-SR04 tiêu chuẩn chạy nguồn **5V** sẽ xuất tín hiệu **5V** trên chân `ECHO`, vượt quá mức chịu đựng **3.3V** của GPIO ESP32/ESP32-S3.
> - Cần lắp **cầu phân áp** cho mỗi chân `ECHO` (ví dụ: **`1 kΩ`** nối từ `ECHO` vào `GPIO`, và **`2 kΩ`** nối từ `GPIO` xuống `GND` để hạ về `~3.3V`), trừ khi bạn dùng phiên bản **HC-SR04P / HC-SR04+ 3.3V**.
> - **Không nối chung chân `ECHO` trực tiếp** giữa các cảm biến với nhau (đầu ra `ECHO` là push-pull: cảm biến đang nghỉ giữ `LOW`, cảm biến đang đo đẩy `HIGH` → chập nguồn ngay và luôn đọc sai). Mỗi cảm biến cần một GPIO `ECHO` riêng (trừ khi ghép mạch OR diode hoặc MUX).

### Gợi ý nối dây 3 cảm biến (không đụng chân Camera OV7670 `GPIO 4..17` & PSRAM `26..37`)

| Vị trí | `TRIG` | `ECHO` (qua phân áp 3.3V) | Nguồn |
| :--- | :--- | :--- | :--- |
| **A1** | `GPIO 1` | `GPIO 2` | `5V` (hoặc `3.3V` nếu dùng bản 3.3V) & chung `GND` |
| **A2** | `GPIO 38` | `GPIO 39` | Chung `GND` |
| **A3** | `GPIO 40` | `GPIO 41` | Chung `GND` |

---

## 3. Cài đặt

### Arduino IDE
Copy thư mục `driver/HCSR04` vào `Documents/Arduino/libraries/HCSR04` (hoặc dùng **Sketch → Include Library → Add .ZIP Library...**).

### PlatformIO (`platformio.ini`)
```ini
lib_extra_dirs = ../driver
```

---

## 4. Ví dụ nhanh (3 vị trí đỗ tuần tự)

```cpp
#include <Arduino.h>
#include <HCSR04.h>

HCSR04Spot spotA1, spotA2, spotA3;
HCSR04SpotManager manager(60);  // Quet cach nhau 60 ms chong nhieu cheo

void setup() {
  Serial.begin(115200);

  HCSR04SpotConfig c1;
  c1.spotId = "A1";
  c1.sensor.trigPin = 1;
  c1.sensor.echoPin = 2;
  c1.thresholdCm = 15.0f;
  c1.treatTimeoutAsEmpty = true;
  spotA1.begin(c1);

  HCSR04SpotConfig c2 = c1;
  c2.spotId = "A2";
  c2.sensor.trigPin = 38;
  c2.sensor.echoPin = 39;
  spotA2.begin(c2);

  HCSR04SpotConfig c3 = c1;
  c3.spotId = "A3";
  c3.sensor.trigPin = 40;
  c3.sensor.echoPin = 41;
  spotA3.begin(c3);

  manager.addSpot(&spotA1);
  manager.addSpot(&spotA2);
  manager.addSpot(&spotA3);
}

void loop() {
  HCSR04Spot *changed = manager.update();
  if (changed != nullptr) {
    Serial.printf("Spot %s -> %s (state=%d)\n",
                  changed->getSpotId(),
                  hcsr04SpotStateToString(changed->getState()),
                  changed->toBackendState());
  }
  delay(5);
}
```

Xem thêm trong thư mục `examples/`:
- `01_BasicDistance`: Đọc khoảng cách thô và lọc trung vị 1 cảm biến.
- `02_SingleSpotDetect`: Nhận diện 1 ô đỗ ngưỡng `15 cm` có hysteresis + debounce.
- `03_MultiSpotBackendDemo`: Quét 3 cảm biến `A1..A3` và gửi `PATCH /spots/{id}` khi có ô đổi trạng thái.
- `04_MultiSpotSerial`: Quét 3 cảm biến `A1..A3` không dùng Wi-Fi/HTTP, chỉ in `A1: free, A2: occupied, A3: free` ra Serial.

---

## 5. Tham khảo API chính

| Lớp | Hàm chính | Mô tả |
| :--- | :--- | :--- |
| **`HCSR04Sensor`** | `begin(cfg)`, `end()`, `isReady()` | Khởi tạo và quản lý chân `TRIG`/`ECHO` |
| | `readOnce()`, `readMedian(samples, gapMs)` | Đo 1 lần hoặc trung vị nhiều mẫu (`HCSR04Reading`) |
| | `setMaxDistanceCm()`, `setTemperatureC()` | Đổi tầm đo tối đa (tính lại timeout) và nhiệt độ |
| **`HCSR04Spot`** | `begin(cfg)`, `end()`, `reset()` | Khởi tạo logic nhận diện 1 vị trí đỗ |
| | `update()`, `sampleNow()` | Đo non-blocking theo chu kỳ hoặc đo ngay 1 mẫu |
| | `getState()`, `isEmpty()`, `isOccupied()`, `toBackendState()` | Lấy trạng thái (`Unknown/Empty/Occupied` hoặc `-1/0/1`) |
| | `getStatus()`, `getLastDistanceCm()`, `setThresholdCm()`, `setDebounce()`, `setCallback()` | Đọc thống kê, chỉnh ngưỡng/debounce lúc chạy, đăng ký callback |
| **`HCSR04SpotManager`** | `addSpot()`, `clear()`, `count()`, `getSpot()`, `findSpot()` | Quản lý danh sách tới `16` vị trí đỗ |
| | `update()`, `setInterSensorDelayMs()`, `setCallback()` | Quét tuần tự chống crosstalk, trả về ô vừa đổi trạng thái |
| | `getEmptyCount()`, `getOccupiedCount()`, `getUnknownCount()` | Thống kê số ô trống / có xe / chưa xác định |
