#pragma once

#include <stdint.h>

namespace rc522_regs {

// Page 0: Command and status
constexpr uint8_t CommandReg     = 0x01;
constexpr uint8_t ComIEnReg      = 0x02;
constexpr uint8_t DivIEnReg      = 0x03;
constexpr uint8_t ComIrqReg      = 0x04;
constexpr uint8_t DivIrqReg      = 0x05;
constexpr uint8_t ErrorReg       = 0x06;
constexpr uint8_t Status1Reg     = 0x07;
constexpr uint8_t Status2Reg     = 0x08;
constexpr uint8_t FIFODataReg    = 0x09;
constexpr uint8_t FIFOLevelReg   = 0x0A;
constexpr uint8_t WaterLevelReg  = 0x0B;
constexpr uint8_t ControlReg     = 0x0C;
constexpr uint8_t BitFramingReg  = 0x0D;
constexpr uint8_t CollReg        = 0x0E;

// Page 1: Command
constexpr uint8_t ModeReg        = 0x11;
constexpr uint8_t TxModeReg      = 0x12;
constexpr uint8_t RxModeReg      = 0x13;
constexpr uint8_t TxControlReg   = 0x14;
constexpr uint8_t TxASKReg       = 0x15;
constexpr uint8_t TxSelReg       = 0x16;
constexpr uint8_t RxSelReg       = 0x17;
constexpr uint8_t RxThresholdReg = 0x18;
constexpr uint8_t DemodReg       = 0x19;
constexpr uint8_t MfTxReg        = 0x1C;
constexpr uint8_t MfRxReg        = 0x1D;
constexpr uint8_t SerialSpeedReg = 0x1F;

// Page 2: Configuration
constexpr uint8_t CRCResultRegH  = 0x21;
constexpr uint8_t CRCResultRegL  = 0x22;
constexpr uint8_t ModWidthReg    = 0x24;
constexpr uint8_t RFCfgReg       = 0x26;
constexpr uint8_t GsNReg         = 0x27;
constexpr uint8_t CWGsPReg       = 0x28;
constexpr uint8_t ModGsPReg      = 0x29;
constexpr uint8_t TModeReg       = 0x2A;
constexpr uint8_t TPrescalerReg  = 0x2B;
constexpr uint8_t TReloadRegH    = 0x2C;
constexpr uint8_t TReloadRegL    = 0x2D;
constexpr uint8_t TCounterValH   = 0x2E;
constexpr uint8_t TCounterValL   = 0x2F;

// Page 3: Test register
constexpr uint8_t TestSel1Reg    = 0x31;
constexpr uint8_t TestSel2Reg    = 0x32;
constexpr uint8_t TestPinEnReg   = 0x33;
constexpr uint8_t TestPinValReg  = 0x34;
constexpr uint8_t TestBusReg     = 0x35;
constexpr uint8_t AutoTestReg    = 0x36;
constexpr uint8_t VersionReg     = 0x37;
constexpr uint8_t AnalogTestReg  = 0x38;
constexpr uint8_t TestDAC1Reg    = 0x39;
constexpr uint8_t TestDAC2Reg    = 0x3A;
constexpr uint8_t TestADCReg     = 0x3B;

// MFRC522 PCD commands
constexpr uint8_t PCD_Idle             = 0x00;
constexpr uint8_t PCD_Mem              = 0x01;
constexpr uint8_t PCD_GenerateRandomID = 0x02;
constexpr uint8_t PCD_CalcCRC          = 0x03;
constexpr uint8_t PCD_Transmit         = 0x04;
constexpr uint8_t PCD_NoCmdChange      = 0x07;
constexpr uint8_t PCD_Receive          = 0x08;
constexpr uint8_t PCD_Transceive       = 0x0C;
constexpr uint8_t PCD_MFAuthent        = 0x0E;
constexpr uint8_t PCD_SoftReset        = 0x0F;

// ISO 14443A PICC commands
constexpr uint8_t PICC_REQA    = 0x26;
constexpr uint8_t PICC_WUPA    = 0x52;
constexpr uint8_t PICC_HLTA    = 0x50;
constexpr uint8_t PICC_CT      = 0x88;
constexpr uint8_t PICC_SEL_CL1 = 0x93;
constexpr uint8_t PICC_SEL_CL2 = 0x95;
constexpr uint8_t PICC_SEL_CL3 = 0x97;

// Register bit masks
constexpr uint8_t COMMAND_MASK           = 0x0F;
constexpr uint8_t COMMAND_POWERDOWN      = 0x10;
constexpr uint8_t COMIRQ_RX              = 0x20;
constexpr uint8_t COMIRQ_IDLE            = 0x10;
constexpr uint8_t COMIRQ_ERR             = 0x02;
constexpr uint8_t COMIRQ_TIMER           = 0x01;
constexpr uint8_t DIVIRQ_CRC             = 0x04;
constexpr uint8_t ERR_BUFFER_OVFL        = 0x10;
constexpr uint8_t ERR_COLL               = 0x08;
constexpr uint8_t ERR_PARITY             = 0x02;
constexpr uint8_t ERR_PROTOCOL           = 0x01;
constexpr uint8_t ERR_CRC                = 0x04;
constexpr uint8_t FIFO_FLUSH_BUFFER      = 0x80;
constexpr uint8_t FIFO_LEVEL_MASK        = 0x7F;
constexpr uint8_t CONTROL_RX_LAST_BITS   = 0x07;
constexpr uint8_t BITFRAMING_START_SEND  = 0x80;
constexpr uint8_t COLL_VALUES_AFTER_COLL = 0x80;
constexpr uint8_t TXCONTROL_ANTENNA_MASK = 0x03;
constexpr uint8_t STATUS2_MF_CRYPTO1_ON  = 0x08;

}  // namespace rc522_regs
