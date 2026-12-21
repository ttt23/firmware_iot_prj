// ============================================================================
// 01_BasicUidRead - Kiem tra phan cung MFRC522 va doc UID tho qua SPI
//
// So do chan mac dinh cho ESP32-S3 N16R8 (tranh OV7670 4..17, PSRAM 26..37, HC-SR04):
//   SCK=18, MOSI=21, MISO=42, CS=47, RST=48, Nguon=3.3V (KHONG dung 5V!)
// ============================================================================
#include <Arduino.h>
#include <RC522.h>
#include <SPI.h>

// Neu dang gan them module RC522 thu 2 chung bus SPI, khai bao chan CS/SDA cua no
// de keo HIGH (tranh tranh chap MISO). Dat -1 neu chi gan 1 module.
constexpr int PIN_OTHER_CS = 47;

RC522Hardware rfid;

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== RC522 01_BasicUidRead ===");
  
  // RC522PinConfig pins_config; 
  // pins_config.sckPin = 39;
  // pins_config.mosiPin = 40; 
  // pins_config.misoPin = 41; 
  // pins_config.rstPin = 38; 
  // pins_config.csPin = 42; 

  RC522HardwareConfig cfg;
  cfg.pins = RC522PinConfig::esp32s3Default();
  cfg.pins.csPin = 3; 
  // cfg.pins = pins_config;
  // cfg.pins.rstPin = -1; 
  cfg.spi = &SPI;
  cfg.spiFreqHz = 4000000UL;
  cfg.rxGain = RC522RxGain::Gain33dB;
  cfg.uppercaseHex = true;
  cfg.uidSeparator = '\0';

  // Keo HIGH chan CS cua module thu 2 (neu co) truoc khi khoi tao bus SPI
  if (PIN_OTHER_CS >= 0) {
    pinMode(PIN_OTHER_CS, OUTPUT);
    digitalWrite(PIN_OTHER_CS, HIGH);
  }

  const RC522Error err = rfid.begin(cfg);
  if (err != RC522Error::Ok) {
    Serial.printf("[INIT] Failed: %s (VersionReg=0x%02X)\n",
                  rc522ErrorToString(err), rfid.getFirmwareVersion());
    Serial.println("[INIT] Kiem tra day SPI, CS/RST va nguon 3.3V.");
    return;
  }

  Serial.printf("[INIT] MFRC522 ready! Firmware VersionReg = 0x%02X | Health = %s\n",
                rfid.getFirmwareVersion(),
                rfid.checkHealth() ? "OK" : "FAIL");
  Serial.println("Hay dua the RFID lai gan dau doc...");
}

void loop() {
  if (!rfid.isReady()) {
    delay(500);
    return;
  }

  RC522Uid uid;
  const RC522Error err = rfid.pollCardOnce(uid, true);
  if (err == RC522Error::Ok) {
    Serial.printf("[CARD] UID=%s (%u bytes) | SAK=0x%02X | Type=%s\n",
                  uid.hex,
                  static_cast<unsigned>(uid.size),
                  uid.sak,
                  rc522PiccTypeToString(uid.piccType));
    delay(300);
  } else if (err != RC522Error::NoCard && err != RC522Error::Timeout) {
    Serial.printf("[WARN] Read error: %s\n", rc522ErrorToString(err));
  }

  delay(40);
}
