// ============================================================================
// 02_TapDebounceSerial - Minh hoa RC522Reader non-blocking voi FSM chong lap,
//                        cooldown va tu phuc hoi khi loi phan cung.
//
// Lenh qua Serial Monitor (115200 baud, Newline):
//   status      : xem thong ke dau doc
//   reinit      : khoi tao lai MFRC522
//   gain <0..7> : doi do loi thu song (0=18dB .. 7=48dB, mac dinh 4=33dB)
// ============================================================================
#include <Arduino.h>
#include <RC522.h>
#include <SPI.h>

RC522Reader reader;

static void onRfidEvent(const RC522CardEvent &ev, void *) {
  switch (ev.type) {
    case RC522EventType::CardTapped:
      Serial.printf("[%lu ms][%s] TAPPED UID=%s (%uB, %s)\n",
                    static_cast<unsigned long>(ev.timestampMs),
                    ev.readerId,
                    ev.uid.hex,
                    static_cast<unsigned>(ev.uid.size),
                    rc522PiccTypeToString(ev.uid.piccType));
      break;
    case RC522EventType::CardRemoved:
      Serial.printf("[%lu ms][%s] REMOVED UID=%s\n",
                    static_cast<unsigned long>(ev.timestampMs),
                    ev.readerId,
                    ev.uid.hex);
      break;
    case RC522EventType::HardwareRecovered:
      Serial.printf("[%lu ms][%s] HARDWARE RECOVERED\n",
                    static_cast<unsigned long>(ev.timestampMs),
                    ev.readerId);
      break;
    default:
      break;
  }
}

static void printStatus() {
  const RC522Status st = reader.getStatus();
  Serial.printf(
      "[STAT] id=%s ready=%d healthy=%d present=%d ver=0x%02X err=%s | "
      "polls=%lu taps=%lu suppressed=%lu hwErr=%lu recov=%lu\n",
      st.readerId,
      st.ready ? 1 : 0,
      st.healthy ? 1 : 0,
      st.cardPresent ? 1 : 0,
      st.firmwareVersion,
      rc522ErrorToString(st.lastError),
      static_cast<unsigned long>(st.totalPolls),
      static_cast<unsigned long>(st.tapCount),
      static_cast<unsigned long>(st.suppressedCount),
      static_cast<unsigned long>(st.hardwareErrorCount),
      static_cast<unsigned long>(st.recoveryCount));
}

static void handleSerial() {
  static String line;
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r') {
      continue;
    }
    if (c != '\n') {
      if (line.length() < 32) {
        line += c;
      }
      continue;
    }
    line.trim();
    if (line.equalsIgnoreCase("status")) {
      printStatus();
    } else if (line.equalsIgnoreCase("reinit")) {
      Serial.printf("[CMD] reinit -> %s\n", rc522ErrorToString(reader.reinit()));
    } else if (line.startsWith("gain ")) {
      const int g = line.substring(5).toInt();
      if (g >= 0 && g <= 7) {
        reader.setAntennaGain(static_cast<RC522RxGain>(g));
        Serial.printf("[CMD] rxGain set to %d\n", g);
      } else {
        Serial.println("[CMD] gain phai nam trong 0..7");
      }
    }
    line = "";
  }
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== RC522 02_TapDebounceSerial ===");

  RC522ReaderConfig cfg;
  cfg.readerId = "GATE1";
  cfg.hardware.pins = RC522PinConfig::esp32s3Default();
  cfg.hardware.spi = &SPI;
  cfg.hardware.rxGain = RC522RxGain::Gain33dB;
  cfg.pollIntervalMs = 40;
  cfg.cardRemoveTimeoutMs = 300;
  cfg.sameCardCooldownMs = 2000;
  cfg.globalCooldownMs = 300;
  cfg.healthCheckIntervalMs = 3000;
  cfg.emitRemoveEvent = true;
  cfg.emitRecoveryEvent = true;

  reader.setCallback(onRfidEvent);
  const RC522Error err = reader.begin(cfg);
  Serial.printf("[INIT] %s (ver=0x%02X)\n",
                rc522ErrorToString(err),
                reader.getStatus().firmwareVersion);
  Serial.println("Commands: status | reinit | gain <0..7>");
}

void loop() {
  handleSerial();
  reader.update();
  delay(5);
}
