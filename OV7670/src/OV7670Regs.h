#pragma once

#include <stdint.h>
#include "sdkconfig.h"

#if defined(CONFIG_SCCB_HARDWARE_I2C_DRIVER_NEW) && CONFIG_SCCB_HARDWARE_I2C_DRIVER_NEW
#include "driver/i2c_master.h"
#endif

// Direct SCCB access from libespressif__esp32-camera.a
// (esp32-camera's ov7670.c leaves sensor->set_reg = NULL)
#ifdef __cplusplus
extern "C" {
#endif
uint8_t SCCB_Read(uint8_t slv_addr, uint8_t reg);
uint8_t SCCB_Write(uint8_t slv_addr, uint8_t reg, uint8_t data);
#ifdef __cplusplus
}
#endif

namespace ov7670 {
namespace reg {

constexpr uint8_t DEFAULT_SCCB_ADDR = 0x21;

constexpr uint8_t GAIN        = 0x00;  // AGC[7:0]
constexpr uint8_t BLUE        = 0x01;  // AWB Blue gain
constexpr uint8_t RED         = 0x02;  // AWB Red gain
constexpr uint8_t VREF        = 0x03;  // AGC[9:8], VSTOP[1:0], VSTART[1:0]
constexpr uint8_t COM1        = 0x04;  // AEC[1:0] in bits[1:0]
constexpr uint8_t AECHH       = 0x07;  // AEC[15:10]
constexpr uint8_t COM2        = 0x09;  // Output drive capability bits[1:0]
constexpr uint8_t PID         = 0x0A;  // Product ID MSB (0x76)
constexpr uint8_t VER         = 0x0B;  // Product ID LSB (0x73)
constexpr uint8_t COM3        = 0x0C;  // Scale / DCW enable
constexpr uint8_t AECH        = 0x10;  // AEC[9:2]
constexpr uint8_t CLKRC       = 0x11;  // Internal clock prescaler
constexpr uint8_t COM7        = 0x12;  // Common control 7 (reset / format)
constexpr uint8_t COM8        = 0x13;  // AEC / AGC / AWB / Banding filter
constexpr uint8_t COM9        = 0x14;  // AGC gain ceiling
constexpr uint8_t COM10       = 0x15;  // PCLK / HREF / VSYNC polarity
constexpr uint8_t MIDH        = 0x1C;  // Manufacturer ID MSB (0x7F)
constexpr uint8_t MIDL        = 0x1D;  // Manufacturer ID LSB (0xA2)
constexpr uint8_t MVFP        = 0x1E;  // Mirror (bit5) / VFlip (bit4)
constexpr uint8_t EXHCH       = 0x2A;  // Dummy pixel insert MSB
constexpr uint8_t EXHCL       = 0x2B;  // Dummy pixel insert LSB
constexpr uint8_t ADVFL       = 0x2D;  // Dummy row insert LSB
constexpr uint8_t ADVFH       = 0x2E;  // Dummy row insert MSB
constexpr uint8_t COM11       = 0x3B;  // Night mode, 50/60Hz banding select
constexpr uint8_t COM13       = 0x3D;  // Gamma, UV saturation, UV swap (bit0)
constexpr uint8_t EDGE        = 0x3F;  // Edge enhancement factor (0..31)
constexpr uint8_t COM16       = 0x41;  // Denoise (bit4), AWB gain (bit3), edge auto (bit5)
constexpr uint8_t BRIGHT      = 0x55;  // Brightness
constexpr uint8_t CONTRAS     = 0x56;  // Contrast
constexpr uint8_t DBLV        = 0x6B;  // PLL control bits[7:6]
constexpr uint8_t SCALING_XSC = 0x70;  // Test pattern bit0 (bit7)
constexpr uint8_t SCALING_YSC = 0x71;  // Test pattern bit1 (bit7)
constexpr uint8_t REG76       = 0x76;  // Black/white pixel correction bits[7:6]
constexpr uint8_t BD50ST      = 0x9D;  // 50Hz banding filter step
constexpr uint8_t BD60ST      = 0x9E;  // 60Hz banding filter step
constexpr uint8_t BD50MAX     = 0xA5;  // 50Hz banding filter max steps
constexpr uint8_t BD60MAX     = 0xAB;  // 60Hz banding filter max steps

constexpr uint8_t MVFP_MIRROR_BIT = 0x20;
constexpr uint8_t MVFP_VFLIP_BIT  = 0x10;

}  // namespace reg

namespace sccb {

inline int &activePort() {
#if defined(CONFIG_SCCB_HARDWARE_I2C_PORT1) && CONFIG_SCCB_HARDWARE_I2C_PORT1
  static int port = 1;
#else
  static int port = 0;
#endif
  return port;
}

inline void setPort(int port) {
#if defined(CONFIG_SCCB_HARDWARE_I2C_DRIVER_NEW) && CONFIG_SCCB_HARDWARE_I2C_DRIVER_NEW
  if (port >= 0) {
    activePort() = port;
  }
#else
  (void)port;
#endif
}

inline uint8_t read(uint8_t sccbAddr, uint8_t regAddr) {
#if defined(CONFIG_SCCB_HARDWARE_I2C_DRIVER_NEW) && CONFIG_SCCB_HARDWARE_I2C_DRIVER_NEW
  i2c_master_bus_handle_t bus = nullptr;
  if (i2c_master_get_bus_handle(static_cast<i2c_port_num_t>(activePort()), &bus) == ESP_OK &&
      bus != nullptr) {
    i2c_device_config_t devCfg = {};
    devCfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    devCfg.device_address = sccbAddr;
#ifdef CONFIG_SCCB_CLK_FREQ
    devCfg.scl_speed_hz = CONFIG_SCCB_CLK_FREQ;
#else
    devCfg.scl_speed_hz = 100000;
#endif
    devCfg.flags.disable_ack_check = 0;

    i2c_master_dev_handle_t dev = nullptr;
    if (i2c_master_bus_add_device(bus, &devCfg, &dev) == ESP_OK && dev != nullptr) {
      uint8_t val = 0;
      const esp_err_t txErr = i2c_master_transmit(dev, &regAddr, 1, 1000);
      const esp_err_t rxErr = (txErr == ESP_OK) ? i2c_master_receive(dev, &val, 1, 1000) : txErr;
      i2c_master_bus_rm_device(dev);
      if (rxErr == ESP_OK) {
        return val;
      }
    }
  }
#endif
  return SCCB_Read(sccbAddr, regAddr);
}

inline void write(uint8_t sccbAddr, uint8_t regAddr, uint8_t val) {
  SCCB_Write(sccbAddr, regAddr, val);
}

inline void update(uint8_t sccbAddr, uint8_t regAddr, uint8_t mask, uint8_t val) {
  const uint8_t cur = read(sccbAddr, regAddr);
  write(sccbAddr, regAddr, static_cast<uint8_t>((cur & ~mask) | (val & mask)));
}

}  // namespace sccb
}  // namespace ov7670
