#pragma once

#include <stddef.h>
#include <stdint.h>
#include "RC522Types.h"

/**
 * @brief Low-level SPI & ISO 14443A hardware driver for a single MFRC522 reader.
 */
class RC522Hardware {
 public:
  RC522Hardware() = default;

  RC522Error begin(const RC522HardwareConfig &config);
  void end();
  RC522Error reinit();

  bool isReady() const { return ready_; }
  bool checkHealth();

  uint8_t getFirmwareVersion() const { return firmwareVersion_; }
  RC522Error getLastError() const { return lastError_; }
  const RC522HardwareConfig &getConfig() const { return config_; }

  void hardReset();
  bool softReset();

  void setAntennaOn(bool on);
  bool isAntennaOn();
  void setAntennaGain(RC522RxGain gain);
  RC522RxGain getAntennaGain();

  uint8_t readReg(uint8_t reg);
  void writeReg(uint8_t reg, uint8_t value);
  void setRegMask(uint8_t reg, uint8_t mask);
  void clearRegMask(uint8_t reg, uint8_t mask);

  RC522Error calculateCrcA(const uint8_t *data, size_t len, uint8_t outCrc[2]);

  RC522Error transceive(const uint8_t *sendData,
                        size_t sendLen,
                        uint8_t *recvData,
                        size_t *recvLen,
                        uint8_t *validBits = nullptr,
                        uint8_t rxAlign = 0,
                        uint16_t hwTimeoutMs = 0,
                        bool checkCrc = false);

  RC522Error requestA(uint8_t atqa[2]);
  RC522Error wakeupA(uint8_t atqa[2]);
  RC522Error selectCard(RC522Uid &uidOut);
  RC522Error haltA();

  /**
   * @brief Perform a complete single-shot ISO 14443A discovery: REQA/WUPA -> SELECT -> HLTA.
   */
  RC522Error pollCardOnce(RC522Uid &uidOut, bool useWakeup = true);

 private:
  RC522Error initChip_();
  RC522Error requestOrWakeup_(uint8_t piccCmd, uint8_t atqa[2]);
  void setTimerMs_(uint16_t ms);
  void writeFifo_(const uint8_t *data, size_t len);
  void readFifo_(uint8_t *data, size_t len, uint8_t rxAlign);

  RC522HardwareConfig config_;
  SPIClass *spi_ = nullptr;
  bool ready_ = false;
  bool antennaExpectedOn_ = true;
  uint8_t firmwareVersion_ = 0;
  RC522Error lastError_ = RC522Error::NotInitialized;
};
