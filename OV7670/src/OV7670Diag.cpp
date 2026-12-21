#include "OV7670Diag.h"

#include <Arduino.h>
#include <Wire.h>
#include "driver/gpio.h"
#include "OV7670Regs.h"

namespace {

int sccbDiagRead(uint8_t addr, uint8_t reg) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  // SCCB does not support repeated start: issue STOP before reading
  if (Wire.endTransmission(true) != 0) {
    return -1;
  }
  if (Wire.requestFrom(addr, static_cast<uint8_t>(1)) != 1) {
    return -1;
  }
  return Wire.read();
}

void testPullLine(int drivePin, int otherPin, const char *driveName, const char *otherName, Print &out) {
  gpio_set_drive_capability(static_cast<gpio_num_t>(drivePin), GPIO_DRIVE_CAP_0);
  gpio_set_direction(static_cast<gpio_num_t>(drivePin), GPIO_MODE_INPUT_OUTPUT_OD);
  gpio_set_level(static_cast<gpio_num_t>(drivePin), 0);
  delayMicroseconds(50);
  const int self = gpio_get_level(static_cast<gpio_num_t>(drivePin));
  const int other = digitalRead(otherPin);
  gpio_set_level(static_cast<gpio_num_t>(drivePin), 1);
  gpio_set_direction(static_cast<gpio_num_t>(drivePin), GPIO_MODE_INPUT);
  out.printf("[DIAG] Pull %s LOW: %s=%d (expect 0), %s=%d (expect 1; 0 means %s-%s short)\n",
             driveName, driveName, self, otherName, other, driveName, otherName);
}

}  // namespace

void OV7670Diag::diagnoseSccb(const OV7670PinConfig &pins, int xclkFreqHz, Print &out) {
  out.println("[DIAG] ===== OV7670 Hardware & SCCB Diagnostics =====");

  bool xclkAttached = false;
  if (pins.xclk >= 0) {
    if (!ledcAttach(pins.xclk, static_cast<uint32_t>(xclkFreqHz > 0 ? xclkFreqHz : 10000000), 1)) {
      out.println("[DIAG] Failed to attach LEDC for XCLK.");
    } else {
      ledcWrite(pins.xclk, 1);
      xclkAttached = true;
    }
    delay(50);
  } else {
    out.println("[DIAG] XCLK pin < 0: skipping XCLK generation.");
  }

  // 1) Check if camera outputs PCLK/VSYNC/HREF/D0..D7 when powered + clocked
  const int sigPins[] = {
      pins.pclk, pins.vsync, pins.href,
      pins.d0, pins.d1, pins.d2, pins.d3, pins.d4, pins.d5, pins.d6, pins.d7
  };
  const char *sigNames[] = {
      "PCLK", "VSYNC", "HREF",
      "D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7"
  };
  constexpr int SIG_N = static_cast<int>(sizeof(sigPins) / sizeof(sigPins[0]));
  uint32_t edges[SIG_N] = {0};
  int last[SIG_N] = {0};

  for (int i = 0; i < SIG_N; ++i) {
    if (sigPins[i] >= 0) {
      pinMode(sigPins[i], INPUT_PULLDOWN);
    }
  }
  delay(5);
  for (int i = 0; i < SIG_N; ++i) {
    if (sigPins[i] >= 0) {
      last[i] = digitalRead(sigPins[i]);
    }
  }
  const uint32_t t0 = millis();
  while (millis() - t0 < 300) {
    for (int i = 0; i < SIG_N; ++i) {
      if (sigPins[i] < 0) {
        continue;
      }
      const int v = digitalRead(sigPins[i]);
      if (v != last[i]) {
        ++edges[i];
        last[i] = v;
      }
    }
  }

  out.print("[DIAG] Edges in 300 ms:");
  for (int i = 0; i < SIG_N; ++i) {
    if (sigPins[i] >= 0) {
      out.printf(" %s=%lu", sigNames[i], static_cast<unsigned long>(edges[i]));
    }
  }
  out.println();

  if (edges[0] == 0 && edges[1] == 0 && edges[2] == 0) {
    out.println("[DIAG] => No PCLK/VSYNC/HREF activity: check 3.3V/GND, PWDN=GND, RESET=3.3V, XCLK wiring.");
  } else {
    out.println("[DIAG] => Camera is powered and receiving XCLK (pixel signals active).");
  }

  // 2) Probe SIOD/SIOC pins if configured directly
  if (pins.siod < 0 || pins.sioc < 0) {
    out.println("[DIAG] SIOD/SIOC < 0 (external I2C mode): skipping direct SDA/SCL pin probe.");
    if (xclkAttached) {
      ledcDetach(pins.xclk);
    }
    return;
  }

  pinMode(pins.siod, INPUT_PULLDOWN);
  pinMode(pins.sioc, INPUT_PULLDOWN);
  delay(2);
  const int sdaPd = digitalRead(pins.siod);
  const int sclPd = digitalRead(pins.sioc);
  out.printf("[DIAG] Internal pull-down check: SDA(GPIO%d)=%d, SCL(GPIO%d)=%d (1=external pull-up present)\n",
             pins.siod, sdaPd, pins.sioc, sclPd);

  pinMode(pins.siod, INPUT);
  pinMode(pins.sioc, INPUT);
  {
    uint32_t eSda = 0;
    uint32_t eScl = 0;
    int lSda = digitalRead(pins.siod);
    int lScl = digitalRead(pins.sioc);
    const uint32_t ts = millis();
    while (millis() - ts < 200) {
      const int a = digitalRead(pins.siod);
      const int b = digitalRead(pins.sioc);
      if (a != lSda) {
        ++eSda;
        lSda = a;
      }
      if (b != lScl) {
        ++eScl;
        lScl = b;
      }
    }
    out.printf("[DIAG] Idle transitions (200 ms): SDA=%lu, SCL=%lu (expect 0)\n",
               static_cast<unsigned long>(eSda), static_cast<unsigned long>(eScl));
  }

  testPullLine(pins.siod, pins.sioc, "SDA", "SCL", out);
  testPullLine(pins.sioc, pins.siod, "SCL", "SDA", out);

  // 3) Scan I2C in normal and swapped pin order
  int found = 0;
  for (int pass = 0; pass < 2; ++pass) {
    const int sda = (pass == 0) ? pins.siod : pins.sioc;
    const int scl = (pass == 0) ? pins.sioc : pins.siod;
    Wire.begin(sda, scl, 50000);
    for (uint8_t addr = 0x08; addr < 0x78; ++addr) {
      Wire.beginTransmission(addr);
      if (Wire.endTransmission(true) == 0) {
        out.printf("[DIAG] %s: device ACK at 0x%02X%s\n",
                   pass == 0 ? "Normal (SDA/SCL)" : "SWAPPED (SCL/SDA)",
                   addr, addr == ov7670::reg::DEFAULT_SCCB_ADDR ? " (OV7670)" : "");
        if (pass == 0) {
          ++found;
        } else {
          out.println("[DIAG] => SDA and SCL wires appear swapped!");
        }
      }
    }
    Wire.end();
  }

  if (found == 0) {
    out.println("[DIAG] No I2C/SCCB device responded in normal SDA/SCL orientation.");
  }

  Wire.begin(pins.siod, pins.sioc, 50000);
  for (int i = 0; i < 3; ++i) {
    const int pid = sccbDiagRead(ov7670::reg::DEFAULT_SCCB_ADDR, ov7670::reg::PID);
    const int ver = sccbDiagRead(ov7670::reg::DEFAULT_SCCB_ADDR, ov7670::reg::VER);
    const int midh = sccbDiagRead(ov7670::reg::DEFAULT_SCCB_ADDR, ov7670::reg::MIDH);
    const int midl = sccbDiagRead(ov7670::reg::DEFAULT_SCCB_ADDR, ov7670::reg::MIDL);
    out.printf("[DIAG] Read #%d: PID=0x%02X VER=0x%02X MID=0x%02X%02X (expect PID=0x76 VER=0x73 MID=0x7FA2)\n",
               i + 1, pid & 0xFF, ver & 0xFF, midh & 0xFF, midl & 0xFF);
    delay(20);
  }
  Wire.end();

  if (xclkAttached) {
    ledcDetach(pins.xclk);
  }
}

void OV7670Diag::dumpRegisters(uint8_t sccbAddr, Print &out) {
  out.println("OV7670 register dump:");
  out.print("     ");
  for (int c = 0; c < 16; ++c) {
    out.printf(" %X  ", c);
  }
  for (int reg = 0; reg <= 0xC9; ++reg) {
    if ((reg & 0x0F) == 0) {
      out.printf("\n0x%02X:", reg);
    }
    out.printf(" %02X ", ov7670::sccb::read(sccbAddr, static_cast<uint8_t>(reg)));
  }
  out.println();
}

uint32_t OV7670Diag::measureVsyncHz(int vsyncPin, uint32_t windowMs) {
  if (vsyncPin < 0 || windowMs == 0) {
    return 0;
  }
  uint32_t edges = 0;
  int lastV = digitalRead(vsyncPin);
  const uint32_t start = millis();
  while (millis() - start < windowMs) {
    const int v = digitalRead(vsyncPin);
    if (v != 0 && lastV == 0) {
      ++edges;
    }
    lastV = v;
  }
  if (windowMs == 1000) {
    return edges;
  }
  return static_cast<uint32_t>((static_cast<uint64_t>(edges) * 1000ULL + (windowMs / 2)) / windowMs);
}
