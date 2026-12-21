// ============================================================================
// 03_HardwareDiagnostics - Cong cu kiem tra chan noi, thanh ghi va FPS OV7670
//
// Go lenh vao Serial Monitor (115200 baud, Newline):
//   status        : xem trang thai, timing, exposure, gain
//   regs          : dump toan bo thanh ghi 0x00..0xC9
//   diag          : dung driver, do tin hieu SDA/SCL/PCLK/VSYNC/D0..D7, roi khoi tao lai
//   fps           : do tan so VSYNC thuc te trong 1 giay
//   tp <0..3>     : bat/tat test pattern (0=tat, 2=8 thanh mau)
//   vga / qvga    : doi do phan giai luc dang chay
//   flip          : dao thu trang thai hmirror / vflip
//   reg <a > [v]  : doc hoac ghi 1 thanh ghi (vd: reg 0x11 hoac reg 0x11 0x01)
//   help          : in danh sach lenh
// ============================================================================
#include <Arduino.h>
#include <OV7670Camera.h>

OV7670Camera camera;
static OV7670Config g_cfg;
static bool g_flipped = false;

static void printHelp() {
  Serial.println("\nLenh ho tro: status | regs | diag | fps | tp <0..3> | vga | qvga | flip | reg <addr> [val] | help");
}

static void printStatus() {
  const OV7670Status st = camera.getStatus();
  Serial.printf("ready=%s | err=%s | PID=0x%02X | SCCB=0x%02X | size=%s\n",
                st.ready ? "true" : "false",
                ov7670ErrorToString(st.lastError),
                st.sensorPid,
                st.sccbAddr,
                ov7670FrameSizeName(st.frameSize));
  Serial.printf("clk=%.2f MHz | row=%.1f us | frame=%.1f ms (~%.1f fps) | exp=%lu rows (%.1f ms) | gain=%.2fx\n",
                st.timing.internalClkHz / 1e6f,
                st.timing.rowTimeUs,
                st.timing.frameMs,
                st.timing.fpsEst,
                static_cast<unsigned long>(st.exposureRows),
                st.exposureMs,
                st.gainX);
}

static void processCommand(const String &cmd) {
  if (cmd.equalsIgnoreCase("help")) {
    printHelp();
  } else if (cmd.equalsIgnoreCase("status")) {
    printStatus();
  } else if (cmd.equalsIgnoreCase("regs")) {
    camera.dumpRegisters(Serial);
  } else if (cmd.equalsIgnoreCase("diag")) {
    camera.diagnoseHardware(Serial);
    Serial.println("[DIAG] Reinitializing camera after probe...");
    const OV7670Error err = camera.begin(g_cfg);
    Serial.printf("[DIAG] begin() -> %s\n", ov7670ErrorToString(err));
  } else if (cmd.equalsIgnoreCase("fps")) {
    const uint32_t hz = camera.measureVsyncHz(1000);
    Serial.printf("[FPS] Measured VSYNC rising edges: %lu Hz\n", static_cast<unsigned long>(hz));
  } else if (cmd.equalsIgnoreCase("vga")) {
    Serial.printf("[RES] VGA -> %s\n", ov7670ErrorToString(camera.setFrameSize(FRAMESIZE_VGA)));
  } else if (cmd.equalsIgnoreCase("qvga")) {
    Serial.printf("[RES] QVGA -> %s\n", ov7670ErrorToString(camera.setFrameSize(FRAMESIZE_QVGA)));
  } else if (cmd.equalsIgnoreCase("flip")) {
    g_flipped = !g_flipped;
    Serial.printf("[ORI] mirror=%d vflip=%d -> %s\n", g_flipped, g_flipped,
                  ov7670ErrorToString(camera.setMirrorFlip(g_flipped, g_flipped)));
  } else if (cmd.startsWith("tp ")) {
    const long mode = strtol(cmd.c_str() + 3, nullptr, 0);
    Serial.printf("[TP] mode=%ld -> %s\n", mode,
                  ov7670ErrorToString(camera.setTestPattern(static_cast<uint8_t>(mode))));
  } else if (cmd.startsWith("reg ")) {
    char *endPtr = nullptr;
    const long addr = strtol(cmd.c_str() + 4, &endPtr, 0);
    if (addr < 0 || addr > 0xFF) {
      Serial.println("Invalid register address (0..0xFF).");
      return;
    }
    while (*endPtr == ' ') {
      ++endPtr;
    }
    if (*endPtr != '\0') {
      const long val = strtol(endPtr, nullptr, 0);
      if (val < 0 || val > 0xFF) {
        Serial.println("Invalid register value (0..0xFF).");
        return;
      }
      const uint8_t before = camera.readReg(static_cast<uint8_t>(addr));
      camera.writeReg(static_cast<uint8_t>(addr), static_cast<uint8_t>(val));
      const uint8_t after = camera.readReg(static_cast<uint8_t>(addr));
      Serial.printf("[REG] 0x%02lX: 0x%02X -> 0x%02X\n", addr, before, after);
    } else {
      const uint8_t val = camera.readReg(static_cast<uint8_t>(addr));
      Serial.printf("[REG] 0x%02lX = 0x%02X\n", addr, val);
    }
  } else {
    Serial.printf("Unknown command: '%s'\n", cmd.c_str());
    printHelp();
  }
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== OV7670Camera 03_HardwareDiagnostics ===");

  g_cfg.pins = OV7670PinConfig::esp32s3Default();
  g_cfg.frameSize = FRAMESIZE_VGA;
  g_cfg.pixelFormat = PIXFORMAT_YUV422;
  g_cfg.logStream = &Serial;
  g_cfg.logLevel = OV7670LogLevel::Debug;

  const OV7670Error err = camera.begin(g_cfg);
  if (err != OV7670Error::Ok) {
    Serial.printf("[INIT] Failed: %s -> running SCCB hardware diagnostics...\n",
                  ov7670ErrorToString(err));
    camera.diagnoseHardware(Serial);
  } else {
    printStatus();
  }
  printHelp();
}

void loop() {
  static String line;
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r') {
      continue;
    }
    if (c != '\n') {
      if (line.length() < 64) {
        line += c;
      }
      continue;
    }
    line.trim();
    if (line.length() > 0) {
      processCommand(line);
    }
    line = "";
  }
  delay(5);
}
