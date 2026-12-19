#pragma once

#include <stddef.h>
#include <stdint.h>

class SPIClass;

enum class RC522Error : uint8_t {
  Ok = 0,
  NotInitialized,
  InvalidPin,
  InvalidConfig,
  ChipNotDetected,
  NoCard,
  Timeout,
  Collision,
  CrcError,
  ProtocolError,
  BufferOverflow,
  HardwareFault
};

const char *rc522ErrorToString(RC522Error err);

enum class RC522PiccType : uint8_t {
  Unknown = 0,
  UidIncomplete,
  MifareMini,
  Mifare1K,
  Mifare4K,
  MifareUL,
  MifarePlus,
  Iso14443_4,
  Iso18092
};

RC522PiccType rc522PiccTypeFromSak(uint8_t sak);
const char *rc522PiccTypeToString(RC522PiccType type);

enum class RC522RxGain : uint8_t {
  Gain18dB     = 0x00,
  Gain23dB     = 0x01,
  Gain18dB_Alt = 0x02,
  Gain23dB_Alt = 0x03,
  Gain33dB     = 0x04,
  Gain38dB     = 0x05,
  Gain43dB     = 0x06,
  Gain48dB     = 0x07
};

enum class RC522EventType : uint8_t {
  None = 0,
  CardTapped,
  CardRemoved,
  HardwareRecovered
};

const char *rc522EventTypeToString(RC522EventType type);

struct RC522PinConfig {
  int sckPin  = 18;
  int mosiPin = 21;
  int misoPin = 42;
  int csPin   = 47;
  int rstPin  = 48;

  static RC522PinConfig esp32s3Default();
};

struct RC522HardwareConfig {
  RC522PinConfig pins;
  SPIClass *spi = nullptr;
  uint32_t spiFreqHz = 4000000UL;
  RC522RxGain rxGain = RC522RxGain::Gain33dB;
  bool initSpiBus = true;
  uint16_t requestTimeoutMs = 4;
  uint16_t transceiveTimeoutMs = 15;
  bool uppercaseHex = true;
  char uidSeparator = '\0';
};

struct RC522Uid {
  static constexpr uint8_t MAX_UID_BYTES = 10;
  static constexpr size_t MAX_HEX_LEN = 30;

  uint8_t bytes[MAX_UID_BYTES] = {};
  uint8_t size = 0;
  uint8_t sak = 0;
  RC522PiccType piccType = RC522PiccType::Unknown;
  char hex[MAX_HEX_LEN] = {};

  bool isValid() const;
  bool equals(const RC522Uid &other) const;
  void clear();
  void formatHex(bool uppercase = true, char separator = '\0');
};

struct RC522CardEvent {
  static constexpr size_t MAX_READER_ID_LEN = 12;

  RC522EventType type = RC522EventType::None;
  char readerId[MAX_READER_ID_LEN] = {};
  RC522Uid uid;
  uint32_t timestampMs = 0;
};

struct RC522ReaderConfig {
  const char *readerId = "GATE1";
  RC522HardwareConfig hardware;
  uint32_t pollIntervalMs = 40;
  uint32_t cardRemoveTimeoutMs = 300;
  uint32_t sameCardCooldownMs = 2000;
  uint32_t globalCooldownMs = 300;
  uint32_t healthCheckIntervalMs = 3000;
  uint8_t maxConsecutiveErrors = 5;
  bool emitRemoveEvent = false;
  bool emitRecoveryEvent = false;
};

struct RC522Status {
  const char *readerId = "";
  bool ready = false;
  bool healthy = false;
  bool cardPresent = false;
  uint8_t firmwareVersion = 0;
  RC522Error lastError = RC522Error::NotInitialized;
  uint32_t totalPolls = 0;
  uint32_t tapCount = 0;
  uint32_t suppressedCount = 0;
  uint32_t hardwareErrorCount = 0;
  uint32_t recoveryCount = 0;
  uint32_t lastPollMs = 0;
  uint32_t lastTapMs = 0;
};

using RC522EventCallback = void (*)(const RC522CardEvent &event, void *userData);
