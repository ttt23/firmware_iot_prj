// ============================================================================
// 04_DualReaderSdaTest - Doc 2 module RC522 (IN & OUT) dung chung bus SPI
//
// Khi co the quet o mot trong hai dau doc, chuong trinh in so chan GPIO
// cua chan SDA (CS) tuong ung ra Serial.
//
// So do noi day mac dinh cho ESP32-S3 N16R8:
//   - Nguon chung : 3.3V & GND (KHONG cap 5V!)
//   - SPI chung   : SCK=18, MOSI=21, MISO=42
//   - SDA rieng   : Module 1 (IN)=47, Module 2 (OUT)=3
//   - RST chung   : GPIO 48 (dat -1 neu noi thang chan RST len 3.3V)
// ============================================================================
#include <Arduino.h>
#include <RC522.h>
#include <SPI.h>

// Cau hinh chan SPI dung chung
constexpr int PIN_SCK  = 18;
constexpr int PIN_MOSI = 21;
constexpr int PIN_MISO = 42;

// Cau hinh chan SDA (CS) rieng cho tung module
constexpr int PIN_SDA_IN  = 47;
constexpr int PIN_SDA_OUT = 3;

// Chan RST chung cho ca 2 module (-1 neu khong noi vao GPIO)
constexpr int PIN_RST_SHARED = 48;

// Doi thanh true neu 2 module dat gan nhau (< 15 cm) bi nhieu song RF
constexpr bool MULTIPLEX_ANTENNA = false;

RC522Reader readerIn;
RC522Reader readerOut;
RC522Manager manager(25, MULTIPLEX_ANTENNA);

static RC522ReaderConfig makeReaderConfig(const char *id, int sdaPin, bool initSpiBus) {
  RC522ReaderConfig cfg;
  cfg.readerId = id;
  cfg.hardware.pins.sckPin  = PIN_SCK;
  cfg.hardware.pins.mosiPin = PIN_MOSI;
  cfg.hardware.pins.misoPin = PIN_MISO;
  cfg.hardware.pins.csPin   = sdaPin;
  // Giu rstPin = -1 trong config vi RST dung chung, tranh hardReset() cua
  // module nay lam mat cau hinh thanh ghi cua module kia.
  cfg.hardware.pins.rstPin  = -1;
  cfg.hardware.spi = &SPI;
  cfg.hardware.initSpiBus = initSpiBus;
  cfg.hardware.spiFreqHz = 4000000UL;
  cfg.hardware.rxGain = RC522RxGain::Gain33dB;
  cfg.sameCardCooldownMs = 2000;
  cfg.globalCooldownMs = 300;
  return cfg;
}

static void printInitStatus(const char *label, int sdaPin, RC522Error err, const RC522Reader &reader) {
  Serial.printf("[INIT] %s (SDA=%d): %s (VersionReg=0x%02X)\n",
                label,
                sdaPin,
                rc522ErrorToString(err),
                reader.getStatus().firmwareVersion);
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== RC522 04_DualReaderSdaTest ===");

  // Keo HIGH ca 2 chan SDA truoc khi reset/begin de tranh tranh chap MISO
  pinMode(PIN_SDA_IN, OUTPUT);
  digitalWrite(PIN_SDA_IN, HIGH);
  pinMode(PIN_SDA_OUT, OUTPUT);
  digitalWrite(PIN_SDA_OUT, HIGH);

  // Phat 1 xung hard-reset chung duy nhat cho ca 2 module
  if (PIN_RST_SHARED >= 0) {
    pinMode(PIN_RST_SHARED, OUTPUT);
    digitalWrite(PIN_RST_SHARED, LOW);
    delay(2);
    digitalWrite(PIN_RST_SHARED, HIGH);
    delay(50);
  }

  const RC522Error errIn = readerIn.begin(makeReaderConfig("IN", PIN_SDA_IN, true));
  const RC522Error errOut = readerOut.begin(makeReaderConfig("OUT", PIN_SDA_OUT, false));

  printInitStatus("IN", PIN_SDA_IN, errIn, readerIn);
  printInitStatus("OUT", PIN_SDA_OUT, errOut, readerOut);

  manager.addReader(&readerIn);
  manager.addReader(&readerOut);

  Serial.println("San sang. Hay dua the vao 1 trong 2 dau doc...");
}

void loop() {
  RC522Reader *active = manager.update();
  if (active != nullptr) {
    RC522CardEvent ev;
    while (active->pollEvent(ev)) {
      if (ev.type == RC522EventType::CardTapped) {
        const int sdaPin = active->hardware().getConfig().pins.csPin;
        Serial.println(sdaPin);
        // Bo comment dong duoi neu muon xem them cong va UID:
        // Serial.printf("[%s] SDA=%d UID=%s\n", ev.readerId, sdaPin, ev.uid.hex);
      }
    }
  }
  delay(5);
}
