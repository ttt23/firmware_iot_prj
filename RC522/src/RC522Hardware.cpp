#include "RC522Hardware.h"

#include <Arduino.h>
#include <SPI.h>
#include <string.h>
#include "RC522Regs.h"

namespace {

constexpr uint8_t spiWriteAddr(uint8_t reg) {
  return static_cast<uint8_t>((reg << 1) & 0x7E);
}

constexpr uint8_t spiReadAddr(uint8_t reg) {
  return static_cast<uint8_t>(0x80U | ((reg << 1) & 0x7E));
}

bool hasDuplicatePin(const int *pins, size_t count) {
  for (size_t i = 0; i < count; ++i) {
    if (pins[i] < 0) {
      continue;
    }
    for (size_t j = i + 1; j < count; ++j) {
      if (pins[j] >= 0 && pins[i] == pins[j]) {
        return true;
      }
    }
  }
  return false;
}

}  // namespace

const char *rc522ErrorToString(RC522Error err) {
  switch (err) {
    case RC522Error::Ok:              return "Ok";
    case RC522Error::NotInitialized:  return "NotInitialized";
    case RC522Error::InvalidPin:      return "InvalidPin";
    case RC522Error::InvalidConfig:   return "InvalidConfig";
    case RC522Error::ChipNotDetected: return "ChipNotDetected";
    case RC522Error::NoCard:          return "NoCard";
    case RC522Error::Timeout:         return "Timeout";
    case RC522Error::Collision:       return "Collision";
    case RC522Error::CrcError:        return "CrcError";
    case RC522Error::ProtocolError:   return "ProtocolError";
    case RC522Error::BufferOverflow:  return "BufferOverflow";
    case RC522Error::HardwareFault:   return "HardwareFault";
    default:                          return "Unknown";
  }
}

RC522PiccType rc522PiccTypeFromSak(uint8_t sak) {
  const uint8_t masked = static_cast<uint8_t>(sak & 0x7F);
  if (masked & 0x04U) {
    return RC522PiccType::UidIncomplete;
  }
  switch (masked) {
    case 0x09: return RC522PiccType::MifareMini;
    case 0x08: return RC522PiccType::Mifare1K;
    case 0x18: return RC522PiccType::Mifare4K;
    case 0x00: return RC522PiccType::MifareUL;
    case 0x10:
    case 0x11: return RC522PiccType::MifarePlus;
    case 0x20: return RC522PiccType::Iso14443_4;
    case 0x40: return RC522PiccType::Iso18092;
    default:   return RC522PiccType::Unknown;
  }
}

const char *rc522PiccTypeToString(RC522PiccType type) {
  switch (type) {
    case RC522PiccType::UidIncomplete: return "UID Incomplete";
    case RC522PiccType::MifareMini:    return "MIFARE Mini";
    case RC522PiccType::Mifare1K:      return "MIFARE 1K";
    case RC522PiccType::Mifare4K:      return "MIFARE 4K";
    case RC522PiccType::MifareUL:      return "MIFARE Ultralight/NTAG";
    case RC522PiccType::MifarePlus:    return "MIFARE Plus";
    case RC522PiccType::Iso14443_4:    return "ISO 14443-4";
    case RC522PiccType::Iso18092:      return "ISO 18092 (NFC)";
    case RC522PiccType::Unknown:
    default:                           return "Unknown";
  }
}

RC522PinConfig RC522PinConfig::esp32s3Default() {
  RC522PinConfig pins;
  pins.sckPin  = 18;
  pins.mosiPin = 21;
  pins.misoPin = 42;
  pins.csPin   = 47;
  pins.rstPin  = 48;
  return pins;
}

bool RC522Uid::isValid() const {
  return size == 4 || size == 7 || size == 10;
}

bool RC522Uid::equals(const RC522Uid &other) const {
  if (size == 0 || size != other.size) {
    return false;
  }
  return memcmp(bytes, other.bytes, size) == 0;
}

void RC522Uid::clear() {
  memset(bytes, 0, sizeof(bytes));
  size = 0;
  sak = 0;
  piccType = RC522PiccType::Unknown;
  memset(hex, 0, sizeof(hex));
}

void RC522Uid::formatHex(bool uppercase, char separator) {
  static const char kUpperDigits[] = "0123456789ABCDEF";
  static const char kLowerDigits[] = "0123456789abcdef";
  const char *digits = uppercase ? kUpperDigits : kLowerDigits;

  memset(hex, 0, sizeof(hex));
  const uint8_t count = (size <= MAX_UID_BYTES) ? size : MAX_UID_BYTES;
  size_t pos = 0;

  for (uint8_t i = 0; i < count; ++i) {
    if (separator != '\0' && i > 0) {
      if (pos + 1 >= MAX_HEX_LEN) {
        break;
      }
      hex[pos++] = separator;
    }
    if (pos + 2 >= MAX_HEX_LEN) {
      break;
    }
    hex[pos++] = digits[(bytes[i] >> 4) & 0x0FU];
    hex[pos++] = digits[bytes[i] & 0x0FU];
  }
  hex[pos] = '\0';
}

RC522Error RC522Hardware::begin(const RC522HardwareConfig &config) {
  if (config.pins.csPin < 0) {
    ready_ = false;
    lastError_ = RC522Error::InvalidPin;
    return lastError_;
  }

  if (config.initSpiBus) {
    const int customCount = (config.pins.sckPin >= 0 ? 1 : 0) +
                            (config.pins.mosiPin >= 0 ? 1 : 0) +
                            (config.pins.misoPin >= 0 ? 1 : 0);
    if (customCount != 0 && customCount != 3) {
      ready_ = false;
      lastError_ = RC522Error::InvalidPin;
      return lastError_;
    }
  }

  const int pinList[5] = {
      config.pins.sckPin,
      config.pins.mosiPin,
      config.pins.misoPin,
      config.pins.csPin,
      config.pins.rstPin,
  };
  if (hasDuplicatePin(pinList, 5)) {
    ready_ = false;
    lastError_ = RC522Error::InvalidPin;
    return lastError_;
  }

  if (config.spiFreqHz == 0 || config.spiFreqHz > 10000000UL ||
      config.requestTimeoutMs == 0 || config.transceiveTimeoutMs == 0) {
    ready_ = false;
    lastError_ = RC522Error::InvalidConfig;
    return lastError_;
  }

  config_ = config;
  spi_ = (config_.spi != nullptr) ? config_.spi : &SPI;

  pinMode(config_.pins.csPin, OUTPUT);
  digitalWrite(config_.pins.csPin, HIGH);

  if (config_.pins.rstPin >= 0) {
    pinMode(config_.pins.rstPin, OUTPUT);
    digitalWrite(config_.pins.rstPin, HIGH);
  }

  if (config_.initSpiBus) {
    if (config_.pins.sckPin >= 0 && config_.pins.misoPin >= 0 && config_.pins.mosiPin >= 0) {
#if defined(ESP32)
      spi_->begin(config_.pins.sckPin, config_.pins.misoPin, config_.pins.mosiPin, -1);
#else
      spi_->begin();
#endif
    } else {
      spi_->begin();
    }
  }

  return initChip_();
}

void RC522Hardware::end() {
  if (ready_) {
    setAntennaOn(false);
  }
  if (config_.pins.csPin >= 0) {
    digitalWrite(config_.pins.csPin, HIGH);
  }
  ready_ = false;
  antennaExpectedOn_ = false;
  firmwareVersion_ = 0;
  lastError_ = RC522Error::NotInitialized;
}

RC522Error RC522Hardware::reinit() {
  if (spi_ == nullptr || config_.pins.csPin < 0) {
    ready_ = false;
    lastError_ = RC522Error::NotInitialized;
    return lastError_;
  }
  digitalWrite(config_.pins.csPin, HIGH);
  return initChip_();
}

RC522Error RC522Hardware::initChip_() {
  hardReset();
  if (!softReset()) {
    ready_ = false;
    firmwareVersion_ = 0;
    lastError_ = RC522Error::ChipNotDetected;
    return lastError_;
  }

  uint8_t version = 0;
  for (uint8_t attempt = 0; attempt < 3; ++attempt) {
    version = readReg(rc522_regs::VersionReg);
    if (version != 0x00 && version != 0xFF) {
      break;
    }
    delay(2);
  }

  firmwareVersion_ = version;
  if (version == 0x00 || version == 0xFF) {
    ready_ = false;
    lastError_ = RC522Error::ChipNotDetected;
    return lastError_;
  }

  // Configure MFRC522 for ISO 14443A @ 106 kbps, 25 us timer resolution
  writeReg(rc522_regs::TxModeReg, 0x00);
  writeReg(rc522_regs::RxModeReg, 0x00);
  writeReg(rc522_regs::ModWidthReg, 0x26);
  writeReg(rc522_regs::TModeReg, 0x80);
  writeReg(rc522_regs::TPrescalerReg, 0xA9);
  setTimerMs_(config_.requestTimeoutMs);
  writeReg(rc522_regs::TxASKReg, 0x40);
  writeReg(rc522_regs::ModeReg, 0x3D);
  clearRegMask(rc522_regs::Status2Reg, rc522_regs::STATUS2_MF_CRYPTO1_ON);

  setAntennaGain(config_.rxGain);
  antennaExpectedOn_ = true;
  setAntennaOn(true);

  ready_ = true;
  lastError_ = RC522Error::Ok;
  return lastError_;
}

bool RC522Hardware::checkHealth() {
  if (!ready_ || spi_ == nullptr) {
    return false;
  }

  const uint8_t ver = readReg(rc522_regs::VersionReg);
  if (ver == 0x00 || ver == 0xFF) {
    lastError_ = RC522Error::ChipNotDetected;
    return false;
  }
  firmwareVersion_ = ver;

  if (antennaExpectedOn_ && !isAntennaOn()) {
    lastError_ = RC522Error::HardwareFault;
    return false;
  }

  return true;
}

void RC522Hardware::hardReset() {
  if (config_.pins.rstPin < 0) {
    return;
  }
  digitalWrite(config_.pins.rstPin, LOW);
  delay(2);
  digitalWrite(config_.pins.rstPin, HIGH);
  delay(50);
}

bool RC522Hardware::softReset() {
  writeReg(rc522_regs::CommandReg, rc522_regs::PCD_SoftReset);
  const uint32_t startMs = millis();
  while (static_cast<uint32_t>(millis() - startMs) < 50U) {
    const uint8_t cmd = readReg(rc522_regs::CommandReg);
    if ((cmd & rc522_regs::COMMAND_POWERDOWN) == 0U && cmd != 0xFF) {
      return true;
    }
    delayMicroseconds(200);
  }
  return false;
}

void RC522Hardware::setAntennaOn(bool on) {
  antennaExpectedOn_ = on;
  if (on) {
    const uint8_t val = readReg(rc522_regs::TxControlReg);
    if ((val & rc522_regs::TXCONTROL_ANTENNA_MASK) != rc522_regs::TXCONTROL_ANTENNA_MASK) {
      setRegMask(rc522_regs::TxControlReg, rc522_regs::TXCONTROL_ANTENNA_MASK);
    }
  } else {
    clearRegMask(rc522_regs::TxControlReg, rc522_regs::TXCONTROL_ANTENNA_MASK);
  }
}

bool RC522Hardware::isAntennaOn() {
  const uint8_t val = readReg(rc522_regs::TxControlReg);
  return (val & rc522_regs::TXCONTROL_ANTENNA_MASK) == rc522_regs::TXCONTROL_ANTENNA_MASK;
}

void RC522Hardware::setAntennaGain(RC522RxGain gain) {
  config_.rxGain = gain;
  const uint8_t regVal = static_cast<uint8_t>((static_cast<uint8_t>(gain) & 0x07U) << 4);
  writeReg(rc522_regs::RFCfgReg, regVal);
}

RC522RxGain RC522Hardware::getAntennaGain() {
  const uint8_t raw = static_cast<uint8_t>((readReg(rc522_regs::RFCfgReg) >> 4) & 0x07U);
  return static_cast<RC522RxGain>(raw);
}

uint8_t RC522Hardware::readReg(uint8_t reg) {
  if (spi_ == nullptr || config_.pins.csPin < 0) {
    return 0;
  }
  const SPISettings settings(config_.spiFreqHz, MSBFIRST, SPI_MODE0);
  spi_->beginTransaction(settings);
  digitalWrite(config_.pins.csPin, LOW);
  spi_->transfer(spiReadAddr(reg));
  const uint8_t value = spi_->transfer(0x00);
  digitalWrite(config_.pins.csPin, HIGH);
  spi_->endTransaction();
  return value;
}

void RC522Hardware::writeReg(uint8_t reg, uint8_t value) {
  if (spi_ == nullptr || config_.pins.csPin < 0) {
    return;
  }
  const SPISettings settings(config_.spiFreqHz, MSBFIRST, SPI_MODE0);
  spi_->beginTransaction(settings);
  digitalWrite(config_.pins.csPin, LOW);
  spi_->transfer(spiWriteAddr(reg));
  spi_->transfer(value);
  digitalWrite(config_.pins.csPin, HIGH);
  spi_->endTransaction();
}

void RC522Hardware::setRegMask(uint8_t reg, uint8_t mask) {
  const uint8_t cur = readReg(reg);
  writeReg(reg, static_cast<uint8_t>(cur | mask));
}

void RC522Hardware::clearRegMask(uint8_t reg, uint8_t mask) {
  const uint8_t cur = readReg(reg);
  writeReg(reg, static_cast<uint8_t>(cur & ~mask));
}

void RC522Hardware::setTimerMs_(uint16_t ms) {
  uint32_t ticks = static_cast<uint32_t>(ms) * 40UL;
  if (ticks < 1UL) {
    ticks = 1UL;
  } else if (ticks > 65535UL) {
    ticks = 65535UL;
  }
  writeReg(rc522_regs::TReloadRegH, static_cast<uint8_t>((ticks >> 8) & 0xFFU));
  writeReg(rc522_regs::TReloadRegL, static_cast<uint8_t>(ticks & 0xFFU));
}

void RC522Hardware::writeFifo_(const uint8_t *data, size_t len) {
  if (spi_ == nullptr || config_.pins.csPin < 0 || data == nullptr || len == 0) {
    return;
  }
  const SPISettings settings(config_.spiFreqHz, MSBFIRST, SPI_MODE0);
  spi_->beginTransaction(settings);
  digitalWrite(config_.pins.csPin, LOW);
  spi_->transfer(spiWriteAddr(rc522_regs::FIFODataReg));
  for (size_t i = 0; i < len; ++i) {
    spi_->transfer(data[i]);
  }
  digitalWrite(config_.pins.csPin, HIGH);
  spi_->endTransaction();
}

void RC522Hardware::readFifo_(uint8_t *data, size_t len, uint8_t rxAlign) {
  if (spi_ == nullptr || config_.pins.csPin < 0 || data == nullptr || len == 0) {
    return;
  }
  const uint8_t addr = spiReadAddr(rc522_regs::FIFODataReg);
  const SPISettings settings(config_.spiFreqHz, MSBFIRST, SPI_MODE0);
  spi_->beginTransaction(settings);
  digitalWrite(config_.pins.csPin, LOW);
  spi_->transfer(addr);
  for (size_t i = 0; i < len; ++i) {
    const uint8_t txByte = (i + 1 < len) ? addr : 0x00U;
    const uint8_t val = spi_->transfer(txByte);
    if (i == 0 && rxAlign != 0) {
      const uint8_t mask = static_cast<uint8_t>(0xFFU << (rxAlign & 0x07U));
      data[0] = static_cast<uint8_t>((data[0] & ~mask) | (val & mask));
    } else {
      data[i] = val;
    }
  }
  digitalWrite(config_.pins.csPin, HIGH);
  spi_->endTransaction();
}

RC522Error RC522Hardware::calculateCrcA(const uint8_t *data, size_t len, uint8_t outCrc[2]) {
  if (!ready_) {
    lastError_ = RC522Error::NotInitialized;
    return lastError_;
  }
  if (data == nullptr || outCrc == nullptr || len == 0) {
    lastError_ = RC522Error::InvalidConfig;
    return lastError_;
  }
  if (len > 64) {
    lastError_ = RC522Error::BufferOverflow;
    return lastError_;
  }

  writeReg(rc522_regs::CommandReg, rc522_regs::PCD_Idle);
  writeReg(rc522_regs::DivIrqReg, rc522_regs::DIVIRQ_CRC);
  writeReg(rc522_regs::FIFOLevelReg, rc522_regs::FIFO_FLUSH_BUFFER);
  writeFifo_(data, len);
  writeReg(rc522_regs::CommandReg, rc522_regs::PCD_CalcCRC);

  const uint32_t startUs = micros();
  while (true) {
    const uint8_t divIrq = readReg(rc522_regs::DivIrqReg);
    if (divIrq & rc522_regs::DIVIRQ_CRC) {
      writeReg(rc522_regs::CommandReg, rc522_regs::PCD_Idle);
      outCrc[0] = readReg(rc522_regs::CRCResultRegL);
      outCrc[1] = readReg(rc522_regs::CRCResultRegH);
      lastError_ = RC522Error::Ok;
      return lastError_;
    }
    if (static_cast<uint32_t>(micros() - startUs) >= 5000UL) {
      writeReg(rc522_regs::CommandReg, rc522_regs::PCD_Idle);
      lastError_ = RC522Error::HardwareFault;
      return lastError_;
    }
  }
}

RC522Error RC522Hardware::transceive(const uint8_t *sendData,
                                     size_t sendLen,
                                     uint8_t *recvData,
                                     size_t *recvLen,
                                     uint8_t *validBits,
                                     uint8_t rxAlign,
                                     uint16_t hwTimeoutMs,
                                     bool checkCrc) {
  if (!ready_) {
    lastError_ = RC522Error::NotInitialized;
    return lastError_;
  }
  if (sendData == nullptr || sendLen == 0) {
    lastError_ = RC522Error::InvalidConfig;
    return lastError_;
  }
  if (sendLen > 64) {
    lastError_ = RC522Error::BufferOverflow;
    return lastError_;
  }

  const uint16_t effectiveTimeoutMs =
      (hwTimeoutMs > 0) ? hwTimeoutMs : config_.transceiveTimeoutMs;
  const uint8_t txLastBits = (validBits != nullptr) ? (*validBits & 0x07U) : 0U;

  setTimerMs_(effectiveTimeoutMs);
  writeReg(rc522_regs::CommandReg, rc522_regs::PCD_Idle);
  writeReg(rc522_regs::ComIrqReg, 0x7F);
  writeReg(rc522_regs::FIFOLevelReg, rc522_regs::FIFO_FLUSH_BUFFER);
  writeFifo_(sendData, sendLen);
  writeReg(rc522_regs::BitFramingReg,
           static_cast<uint8_t>(((rxAlign & 0x07U) << 4) | txLastBits));
  writeReg(rc522_regs::CommandReg, rc522_regs::PCD_Transceive);
  setRegMask(rc522_regs::BitFramingReg, rc522_regs::BITFRAMING_START_SEND);

  const uint32_t swTimeoutUs = (static_cast<uint32_t>(effectiveTimeoutMs) + 10U) * 1000UL;
  const uint32_t startUs = micros();
  uint8_t irq = 0;
  bool swTimedOut = false;

  while (true) {
    irq = readReg(rc522_regs::ComIrqReg);
    if (irq & (rc522_regs::COMIRQ_RX | rc522_regs::COMIRQ_IDLE | rc522_regs::COMIRQ_TIMER)) {
      break;
    }
    if (static_cast<uint32_t>(micros() - startUs) >= swTimeoutUs) {
      swTimedOut = true;
      break;
    }
  }

  clearRegMask(rc522_regs::BitFramingReg, rc522_regs::BITFRAMING_START_SEND);

  if (swTimedOut) {
    writeReg(rc522_regs::CommandReg, rc522_regs::PCD_Idle);
    lastError_ = RC522Error::HardwareFault;
    return lastError_;
  }

  const uint8_t errReg = readReg(rc522_regs::ErrorReg);
  if (errReg & rc522_regs::ERR_BUFFER_OVFL) {
    lastError_ = RC522Error::BufferOverflow;
    return lastError_;
  }
  if (errReg & (rc522_regs::ERR_PROTOCOL | rc522_regs::ERR_PARITY)) {
    lastError_ = RC522Error::ProtocolError;
    return lastError_;
  }
  if (errReg & rc522_regs::ERR_COLL) {
    lastError_ = RC522Error::Collision;
    return lastError_;
  }

  if ((irq & rc522_regs::COMIRQ_TIMER) &&
      !(irq & (rc522_regs::COMIRQ_RX | rc522_regs::COMIRQ_IDLE))) {
    lastError_ = RC522Error::Timeout;
    return lastError_;
  }

  const size_t fifoBytes =
      static_cast<size_t>(readReg(rc522_regs::FIFOLevelReg) & rc522_regs::FIFO_LEVEL_MASK);

  if (recvLen != nullptr) {
    if (fifoBytes > *recvLen) {
      *recvLen = fifoBytes;
      lastError_ = RC522Error::BufferOverflow;
      return lastError_;
    }
    if (recvData != nullptr && fifoBytes > 0) {
      readFifo_(recvData, fifoBytes, rxAlign);
    }
    *recvLen = fifoBytes;
  }

  const uint8_t rxLastBits = readReg(rc522_regs::ControlReg) & rc522_regs::CONTROL_RX_LAST_BITS;
  if (validBits != nullptr) {
    *validBits = rxLastBits;
  }

  if (checkCrc) {
    if (recvData == nullptr || recvLen == nullptr || *recvLen < 3 || rxLastBits != 0) {
      lastError_ = RC522Error::ProtocolError;
      return lastError_;
    }
    uint8_t crc[2] = {};
    const RC522Error crcErr = calculateCrcA(recvData, *recvLen - 2, crc);
    if (crcErr != RC522Error::Ok) {
      return crcErr;
    }
    if (crc[0] != recvData[*recvLen - 2] || crc[1] != recvData[*recvLen - 1]) {
      lastError_ = RC522Error::CrcError;
      return lastError_;
    }
  }

  lastError_ = RC522Error::Ok;
  return lastError_;
}

RC522Error RC522Hardware::requestOrWakeup_(uint8_t piccCmd, uint8_t atqa[2]) {
  if (!ready_) {
    lastError_ = RC522Error::NotInitialized;
    return lastError_;
  }
  if (atqa == nullptr) {
    lastError_ = RC522Error::InvalidConfig;
    return lastError_;
  }

  clearRegMask(rc522_regs::CollReg, rc522_regs::COLL_VALUES_AFTER_COLL);

  uint8_t validBits = 7;
  uint8_t rxBuf[2] = {};
  size_t rxLen = sizeof(rxBuf);

  const RC522Error err = transceive(&piccCmd,
                                    1,
                                    rxBuf,
                                    &rxLen,
                                    &validBits,
                                    0,
                                    config_.requestTimeoutMs,
                                    false);
  if (err == RC522Error::Timeout) {
    lastError_ = RC522Error::NoCard;
    return lastError_;
  }
  if (err != RC522Error::Ok) {
    return err;
  }
  if (rxLen != 2 || validBits != 0) {
    lastError_ = RC522Error::ProtocolError;
    return lastError_;
  }

  atqa[0] = rxBuf[0];
  atqa[1] = rxBuf[1];
  lastError_ = RC522Error::Ok;
  return lastError_;
}

RC522Error RC522Hardware::requestA(uint8_t atqa[2]) {
  return requestOrWakeup_(rc522_regs::PICC_REQA, atqa);
}

RC522Error RC522Hardware::wakeupA(uint8_t atqa[2]) {
  return requestOrWakeup_(rc522_regs::PICC_WUPA, atqa);
}

RC522Error RC522Hardware::selectCard(RC522Uid &uidOut) {
  if (!ready_) {
    lastError_ = RC522Error::NotInitialized;
    return lastError_;
  }

  uidOut.clear();
  clearRegMask(rc522_regs::CollReg, rc522_regs::COLL_VALUES_AFTER_COLL);

  static const uint8_t kCascadeCmds[3] = {
      rc522_regs::PICC_SEL_CL1,
      rc522_regs::PICC_SEL_CL2,
      rc522_regs::PICC_SEL_CL3,
  };

  for (uint8_t level = 0; level < 3; ++level) {
    const uint8_t selCmd = kCascadeCmds[level];

    // Step 1: Anticollision (NVB = 0x20)
    const uint8_t antiCmd[2] = {selCmd, 0x20U};
    uint8_t antiResp[5] = {};
    size_t antiLen = sizeof(antiResp);
    uint8_t validBits = 0;

    RC522Error err = transceive(antiCmd,
                                sizeof(antiCmd),
                                antiResp,
                                &antiLen,
                                &validBits,
                                0,
                                config_.transceiveTimeoutMs,
                                false);
    if (err != RC522Error::Ok) {
      return err;
    }
    if (antiLen != 5 || validBits != 0) {
      lastError_ = RC522Error::ProtocolError;
      return lastError_;
    }

    const uint8_t bcc = static_cast<uint8_t>(
        antiResp[0] ^ antiResp[1] ^ antiResp[2] ^ antiResp[3]);
    if (bcc != antiResp[4]) {
      lastError_ = RC522Error::ProtocolError;
      return lastError_;
    }

    // Step 2: Select (NVB = 0x70) + CRC_A
    uint8_t selBuf[9] = {};
    selBuf[0] = selCmd;
    selBuf[1] = 0x70U;
    memcpy(&selBuf[2], antiResp, 5);

    err = calculateCrcA(selBuf, 7, &selBuf[7]);
    if (err != RC522Error::Ok) {
      return err;
    }

    uint8_t sakResp[3] = {};
    size_t sakLen = sizeof(sakResp);
    validBits = 0;

    err = transceive(selBuf,
                     sizeof(selBuf),
                     sakResp,
                     &sakLen,
                     &validBits,
                     0,
                     config_.transceiveTimeoutMs,
                     true);
    if (err != RC522Error::Ok) {
      return err;
    }
    if (sakLen != 3 || validBits != 0) {
      lastError_ = RC522Error::ProtocolError;
      return lastError_;
    }

    const uint8_t sak = sakResp[0];
    const bool cascadeMore = (sak & 0x04U) != 0U;

    if (cascadeMore) {
      if (level >= 2 || antiResp[0] != rc522_regs::PICC_CT ||
          uidOut.size + 3U > RC522Uid::MAX_UID_BYTES) {
        lastError_ = RC522Error::ProtocolError;
        return lastError_;
      }
      uidOut.bytes[uidOut.size++] = antiResp[1];
      uidOut.bytes[uidOut.size++] = antiResp[2];
      uidOut.bytes[uidOut.size++] = antiResp[3];
    } else {
      if (uidOut.size + 4U > RC522Uid::MAX_UID_BYTES) {
        lastError_ = RC522Error::ProtocolError;
        return lastError_;
      }
      uidOut.bytes[uidOut.size++] = antiResp[0];
      uidOut.bytes[uidOut.size++] = antiResp[1];
      uidOut.bytes[uidOut.size++] = antiResp[2];
      uidOut.bytes[uidOut.size++] = antiResp[3];
      uidOut.sak = sak;
      uidOut.piccType = rc522PiccTypeFromSak(sak);
      uidOut.formatHex(config_.uppercaseHex, config_.uidSeparator);
      lastError_ = RC522Error::Ok;
      return lastError_;
    }
  }

  lastError_ = RC522Error::ProtocolError;
  return lastError_;
}

RC522Error RC522Hardware::haltA() {
  if (!ready_) {
    lastError_ = RC522Error::NotInitialized;
    return lastError_;
  }

  uint8_t cmd[4] = {rc522_regs::PICC_HLTA, 0x00U, 0x00U, 0x00U};
  const RC522Error crcErr = calculateCrcA(cmd, 2, &cmd[2]);
  if (crcErr != RC522Error::Ok) {
    return crcErr;
  }

  uint8_t rxBuf[4] = {};
  size_t rxLen = sizeof(rxBuf);
  uint8_t validBits = 0;

  const RC522Error err = transceive(cmd,
                                    sizeof(cmd),
                                    rxBuf,
                                    &rxLen,
                                    &validBits,
                                    0,
                                    config_.requestTimeoutMs,
                                    false);
  if (err == RC522Error::Timeout) {
    lastError_ = RC522Error::Ok;
    return lastError_;
  }
  if (err == RC522Error::Ok) {
    lastError_ = RC522Error::ProtocolError;
    return lastError_;
  }
  return err;
}

RC522Error RC522Hardware::pollCardOnce(RC522Uid &uidOut, bool useWakeup) {
  uint8_t atqa[2] = {};
  RC522Error err = useWakeup ? wakeupA(atqa) : requestA(atqa);
  if (err != RC522Error::Ok) {
    return err;
  }

  err = selectCard(uidOut);
  if (err != RC522Error::Ok) {
    return err;
  }

  const RC522Error haltErr = haltA();
  if (haltErr == RC522Error::HardwareFault || haltErr == RC522Error::ChipNotDetected) {
    return haltErr;
  }

  lastError_ = RC522Error::Ok;
  return lastError_;
}
