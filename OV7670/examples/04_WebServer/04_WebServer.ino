// ============================================================================
// 04_WebServer - Web Server tren ESP32-S3 truyen anh JPEG/BMP qua HTTP
//
// Tuong thich truc tiep voi client Python (web_viewer.py / capture_client.py):
//   - GET /capture                  -> tra ve anh JPEG
//   - GET /capture?format=bmp       -> tra ve anh BMP goc
//   - GET /capture?frames=4         -> khu nhieu da khung (1..16)
//   - GET /capture?quality=85       -> doi chat luong JPEG (1..100)
//   - GET /status                   -> JSON trang thai camera & bo nho
//   - GET /                         -> trang HTML xem nhanh & thu chup
// ============================================================================
#include <Arduino.h>
#include <OV7670Camera.h>
#include <WebServer.h>
#include <WiFi.h>

// ============================================================================
// CAU HINH WI-FI & CAMERA
// ============================================================================
const char *WIFI_SSID = "Hong Son 5G";
const char *WIFI_PASSWORD = "16082000";
constexpr uint16_t SERVER_PORT = 80;

// Doi sang FRAMESIZE_QVGA neu muon anh 320x240 nhe hon va toc do cao hon
constexpr framesize_t CAMERA_FRAME_SIZE = FRAMESIZE_VGA;
constexpr uint8_t JPEG_QUALITY = 90;
constexpr uint8_t DEFAULT_DENOISE_FRAMES = 1;

OV7670Camera camera;
WebServer server(SERVER_PORT);

static void sendText(int code, const char *contentType, const String &body) {
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Connection", "close");
  server.send(code, contentType, body);
}

static long parseLongArg(const char *name, long fallback) {
  if (!server.hasArg(name)) {
    return fallback;
  }
  return strtol(server.arg(name).c_str(), nullptr, 0);
}

static void sendImage(const OV7670Image &img, const char *contentType) {
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.sendHeader("Connection", "close");
  server.sendHeader("X-Image-Width", String(img.width));
  server.sendHeader("X-Image-Height", String(img.height));
  server.sendHeader("X-Capture-Ms", String(img.meta.captureMs));
  server.sendHeader("X-Encode-Ms", String(img.meta.encodeMs));
  server.sendHeader("X-Denoise-Frames", String(img.meta.framesUsed));
  server.setContentLength(img.len);
  server.send(200, contentType, "");

  NetworkClient client = server.client();
  size_t sent = 0;
  uint8_t zeroWriteRetries = 0;
  constexpr size_t CHUNK_SIZE = 4096;

  while (sent < img.len && client.connected()) {
    size_t toWrite = img.len - sent;
    if (toWrite > CHUNK_SIZE) {
      toWrite = CHUNK_SIZE;
    }
    const size_t written = client.write(img.data + sent, toWrite);
    if (written == 0) {
      ++zeroWriteRetries;
      if (zeroWriteRetries >= 100) {
        Serial.println("[HTTP] Client write timeout.");
        break;
      }
      delay(5);
      continue;
    }
    zeroWriteRetries = 0;
    sent += written;
  }

  client.flush();
  server.setContentLength(CONTENT_LENGTH_NOT_SET);
}

static void handleRoot() {
  const OV7670Status st = camera.getStatus();
  String html;
  html.reserve(1024);
  html += F("<!DOCTYPE html><html><head><meta charset='utf-8'>"
            "<title>ESP32-S3 OV7670 Web Server</title></head><body>"
            "<h2>ESP32-S3 + OV7670 (No-FIFO) Web Server</h2><ul>");
  html += F("<li>Ready: ");
  html += st.ready ? F("true") : F("false");
  html += F("</li><li>Sensor PID: 0x");
  html += String(st.sensorPid, HEX);
  html += F("</li><li>Frame size: ");
  html += ov7670FrameSizeName(st.frameSize);
  html += F("</li><li>Captures: ");
  html += String(st.captureCount);
  html += F("</li><li>Free PSRAM: ");
  html += String(ESP.getFreePsram());
  html += F(" bytes</li></ul>"
            "<p><a href='/capture'>JPEG</a> | "
            "<a href='/capture?format=bmp'>BMP</a> | "
            "<a href='/capture?frames=4'>JPEG (4-frame denoise)</a> | "
            "<a href='/status'>Status JSON</a></p>"
            "<p><img src='/capture' alt='Latest capture' style='max-width:100%;border:1px solid #ccc;'></p>"
            "</body></html>");
  sendText(200, "text/html; charset=utf-8", html);
}

static void handleCapture() {
  if (!camera.isReady()) {
    if (camera.reinit(1, 200) != OV7670Error::Ok) {
      sendText(503, "text/plain", "Camera not ready");
      return;
    }
  }

  const bool wantBmp = server.hasArg("format") && server.arg("format").equalsIgnoreCase("bmp");

  long framesArg = parseLongArg("frames", DEFAULT_DENOISE_FRAMES);
  if (framesArg < 1) {
    framesArg = 1;
  } else if (framesArg > 16) {
    framesArg = 16;
  }

  long qualityArg = parseLongArg("quality", JPEG_QUALITY);
  if (qualityArg < 1) {
    qualityArg = 1;
  } else if (qualityArg > 100) {
    qualityArg = 100;
  }

  OV7670CaptureOptions opts;
  opts.denoiseFrames = static_cast<uint8_t>(framesArg);
  opts.jpegQuality = static_cast<uint8_t>(qualityArg);

  OV7670Image img;
  const OV7670Error err = wantBmp ? camera.captureBmp(img, opts) : camera.captureJpeg(img, opts);
  if (err != OV7670Error::Ok) {
    Serial.printf("[HTTP] Capture failed: %s\n", ov7670ErrorToString(err));
    sendText(500, "text/plain", String("Capture failed: ") + ov7670ErrorToString(err));
    return;
  }

  Serial.printf("[HTTP] GET /capture -> %s %ux%u, %u bytes (cap %lums, enc %lums, freePSRAM %u)\n",
                wantBmp ? "BMP" : "JPEG",
                img.width,
                img.height,
                static_cast<unsigned>(img.len),
                static_cast<unsigned long>(img.meta.captureMs),
                static_cast<unsigned long>(img.meta.encodeMs),
                static_cast<unsigned>(ESP.getFreePsram()));

  sendImage(img, wantBmp ? "image/bmp" : "image/jpeg");
}

static void handleStatus() {
  const OV7670Status st = camera.getStatus();
  String json;
  json.reserve(512);
  json += F("{\"ready\":");
  json += st.ready ? F("true") : F("false");
  json += F(",\"ip\":\"");
  json += WiFi.localIP().toString();
  json += F("\",\"sensor_pid\":\"0x");
  json += String(st.sensorPid, HEX);
  json += F("\",\"frame_size\":\"");
  json += ov7670FrameSizeName(st.frameSize);
  json += F("\",\"fps_est\":");
  json += String(st.timing.fpsEst, 1);
  json += F(",\"exposure_ms\":");
  json += String(st.exposureMs, 1);
  json += F(",\"gain_x\":");
  json += String(st.gainX, 2);
  json += F(",\"capture_count\":");
  json += String(st.captureCount);
  json += F(",\"failed_count\":");
  json += String(st.failedCount);
  json += F(",\"free_psram\":");
  json += String(ESP.getFreePsram());
  json += F("}");
  sendText(200, "application/json", json);
}

static void handleNotFound() {
  sendText(404, "text/plain", "Not Found. Use /capture, /capture?format=bmp, or /status");
}

static void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.printf("[WIFI] Connecting to '%s'", WIFI_SSID);
  uint32_t startMs = millis();
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print('.');
    if (millis() - startMs > 20000) {
      Serial.println("\n[WIFI] Timeout, retrying...");
      WiFi.disconnect(true);
      delay(500);
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
      startMs = millis();
    }
  }

  const String ip = WiFi.localIP().toString();
  Serial.println();
  Serial.println("=================================================================");
  Serial.printf("[WIFI] Connected! ESP32-S3 IP: %s\n", ip.c_str());
  Serial.printf("[HTTP] Browser preview: http://%s/\n", ip.c_str());
  Serial.printf("[HTTP] Capture endpoint: http://%s/capture\n", ip.c_str());
  Serial.printf("[PC]   Run Python client: python web_viewer.py --ip %s\n", ip.c_str());
  Serial.println("=================================================================");
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n=== OV7670Camera 04_WebServer ===");

  OV7670Config cfg;
  cfg.pins = OV7670PinConfig::esp32s3Default();
  cfg.frameSize = CAMERA_FRAME_SIZE;
  cfg.pixelFormat = PIXFORMAT_YUV422;
  cfg.jpegQuality = JPEG_QUALITY;
  cfg.logStream = &Serial;
  cfg.logLevel = OV7670LogLevel::Info;

  const OV7670Error err = camera.begin(cfg);
  if (err != OV7670Error::Ok) {
    Serial.printf("[INIT] Failed: %s\n", ov7670ErrorToString(err));
    camera.diagnoseHardware(Serial);
    while (true) {
      delay(1000);
    }
  }

  connectWiFi();

  server.on("/", HTTP_GET, handleRoot);
  server.on("/capture", HTTP_GET, handleCapture);
  server.on("/status", HTTP_GET, handleStatus);
  server.onNotFound(handleNotFound);
  server.begin();

  Serial.printf("[HTTP] WebServer listening on port %u.\n", SERVER_PORT);
}

void loop() {
  server.handleClient();
  delay(2);
}
