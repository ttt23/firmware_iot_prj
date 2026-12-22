#include "GateTask.h"

#include <Arduino.h>
#include <SPI.h>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include "CameraModule.h"
#include "Config.h"
#include "FeedbackModule.h"
#include "Logger.h"
#include "NetworkApi.h"
#include "RC522.h"
#include "ServoModule.h"
#include "SharedState.h"

namespace {

RC522Reader  s_rfidReaders[NUM_RFID_READERS];
RC522Manager s_rfidManager(RFID_INTER_READER_DELAY_MS, RFID_MULTIPLEX_ANTENNA);

}  // namespace

bool initRfid() {
  bool allReady = true;
  int  readyCount = 0;

  s_rfidManager.clear();

  // 1. Keo HIGH tat ca chan CS (SDA) truoc khi reset/mo SPI de tranh tranh chap MISO
  for (int i = 0; i < NUM_RFID_READERS; ++i) {
    if (RFID_PIN_MAPPING[i].csPin >= 0) {
      pinMode(RFID_PIN_MAPPING[i].csPin, OUTPUT);
      digitalWrite(RFID_PIN_MAPPING[i].csPin, HIGH);
    }
  }

  // 2. Phat 1 xung hard-reset chung duy nhat len chan RST
  if (RFID_RST_SHARED_PIN >= 0) {
    pinMode(RFID_RST_SHARED_PIN, OUTPUT);
    digitalWrite(RFID_RST_SHARED_PIN, LOW);
    delay(2);
    digitalWrite(RFID_RST_SHARED_PIN, HIGH);
    delay(50);
  }

  // 3. Mo bus SPI dung chung dung 1 lan duy nhat
  SPI.begin(RFID_SCK_PIN, RFID_MISO_PIN, RFID_MOSI_PIN, -1);

  // 4. Khoi tao tung dau doc va dang ky vao RC522Manager
  for (int i = 0; i < NUM_RFID_READERS; ++i) {
    RC522ReaderConfig cfg;
    cfg.readerId              = RFID_PIN_MAPPING[i].readerId;
    cfg.hardware.pins.sckPin  = RFID_SCK_PIN;
    cfg.hardware.pins.mosiPin = RFID_MOSI_PIN;
    cfg.hardware.pins.misoPin = RFID_MISO_PIN;
    cfg.hardware.pins.csPin   = RFID_PIN_MAPPING[i].csPin;
    cfg.hardware.pins.rstPin  = -1;     // Da hard-reset chung o tren, tranh reset cheo nhau
    cfg.hardware.spi          = &SPI;
    cfg.hardware.initSpiBus   = false;  // Bus SPI da mo san o buoc 3
    cfg.hardware.spiFreqHz    = RFID_SPI_FREQ_HZ;
    cfg.hardware.rxGain       = RC522RxGain::Gain33dB;

    cfg.cardRemoveTimeoutMs   = RFID_CARD_REMOVE_TIMEOUT_MS;
    cfg.sameCardCooldownMs    = RFID_SAME_CARD_COOLDOWN_MS;
    cfg.globalCooldownMs      = RFID_GLOBAL_COOLDOWN_MS;
    cfg.healthCheckIntervalMs = RFID_HEALTH_CHECK_INTERVAL_MS;
    cfg.emitRecoveryEvent     = true;

    const RC522Error err = s_rfidReaders[i].begin(cfg);

    if (err == RC522Error::Ok) {
      if (s_rfidManager.addReader(&s_rfidReaders[i])) {
        ++readyCount;
        LOG_I("RFID", "%s san sang (CS=%d, ver=0x%02X)",
              cfg.readerId,
              cfg.hardware.pins.csPin,
              s_rfidReaders[i].getStatus().firmwareVersion);
      } else {
        allReady = false;
        LOG_E("RFID", "Khong the them %s vao rfidManager", cfg.readerId);
      }
    } else if (err == RC522Error::InvalidPin || err == RC522Error::InvalidConfig) {
      allReady = false;
      LOG_E("RFID", "Cau hinh %s khong hop le (CS=%d): %s",
            cfg.readerId, cfg.hardware.pins.csPin, rc522ErrorToString(err));
    } else {
      // Loi chip/day (vd ChipNotDetected): van add vao Manager de tu phuc hoi ngam moi 3s
      allReady = false;
      if (s_rfidManager.addReader(&s_rfidReaders[i])) {
        LOG_W("RFID", "%s chua san sang (CS=%d, ver=0x%02X): %s -> da them vao Manager de tu phuc hoi",
              cfg.readerId,
              cfg.hardware.pins.csPin,
              s_rfidReaders[i].getStatus().firmwareVersion,
              rc522ErrorToString(err));
      } else {
        LOG_E("RFID", "%s loi (%s) va khong the them vao rfidManager",
              cfg.readerId, rc522ErrorToString(err));
      }
    }
  }

  if (allReady) {
    LOG_I("RFID", "Khoi tao thanh cong %d/%d dau doc (multiplexAntenna=%s)",
          readyCount, NUM_RFID_READERS, RFID_MULTIPLEX_ANTENNA ? "ON" : "OFF");
  } else {
    LOG_W("RFID", "Chi san sang %d/%d dau doc (da dang ky %u/%d vao Manager)",
          readyCount, NUM_RFID_READERS,
          static_cast<unsigned>(s_rfidManager.count()), NUM_RFID_READERS);
  }

  return allReady;
}

void gateInTask(void* pvParameters) {
  (void)pvParameters;
  RC522CardEvent ev;
  GateAction action = GateAction::In;
  while (true) {
    if (xQueueReceive(gateInQueue, &ev, portMAX_DELAY) == pdTRUE) {
      LOG_I("IN", "Quet the UID=%s (%u bytes, %s) luc %lu ms",
            ev.uid.hex,
            static_cast<unsigned>(ev.uid.size),
            rc522PiccTypeToString(ev.uid.piccType),
            static_cast<unsigned long>(ev.timestampMs));
      playFeedback(FeedbackPattern::CardTapped);

      // TODO (Tuong lai): cap nhat LCD
      OV7670Image img;
      bool validImg = capturePhoto(img);
      if (validImg) {
        if (xSemaphoreTake(slotMutex, portMAX_DELAY) == pdTRUE) {
          if (emptySlots > 0) {
            BackendResponse beRes;
            bool ok = postBackendServer(action, ev.uid.hex, img.data, img.len, beRes);
            if (!ok) {
              LOG_E("IN", "Gui den server that bai co the do loi wifi, tham so, timeout");
              playFeedback(FeedbackPattern::Fail);
            } else if (beRes.status >= 200 && beRes.status < 300) {
              LOG_I("IN", "Server da ghi nhan xe vao he thong");
              --emptySlots;
              playFeedback(FeedbackPattern::Success);
              openGateBarrier("XE VAO");
            } else {
              LOG_W("IN", "Server phan hoi khong hop le, ma loi: %s", beRes.code);
              playFeedback(FeedbackPattern::Fail);
            }
          } else {
            LOG_W("IN", "Bai da day, tu choi xe vao");
            playFeedback(FeedbackPattern::Fail);
          }
          xSemaphoreGive(slotMutex);
        }
      } else {
        LOG_E("IN", "Anh chup khong hop le kiem tra camera");
        playFeedback(FeedbackPattern::Fail);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

void gateOutTask(void* pvParameters) {
  (void)pvParameters;
  RC522CardEvent ev;
  GateAction action = GateAction::Out;
  while (true) {
    if (xQueueReceive(gateOutQueue, &ev, portMAX_DELAY) == pdTRUE) {
      LOG_I("OUT", "Quet the UID=%s (%u bytes, %s) luc %lu ms",
            ev.uid.hex,
            static_cast<unsigned>(ev.uid.size),
            rc522PiccTypeToString(ev.uid.piccType),
            static_cast<unsigned long>(ev.timestampMs));
      playFeedback(FeedbackPattern::CardTapped);

      // TODO (Tuong lai): cap nhat LCD
      OV7670Image img;
      bool validImg = capturePhoto(img);
      if (validImg) {
        BackendResponse beRes;
        bool ok = postBackendServer(action, ev.uid.hex, img.data, img.len, beRes);
        if (!ok) {
          LOG_E("OUT", "Gui den server that bai co the do loi wifi, tham so, timeout");
          playFeedback(FeedbackPattern::Fail);
        } else if (beRes.status >= 200 && beRes.status < 300) {
          LOG_I("OUT", "Server da xoa xe khoi he thong");
          if (xSemaphoreTake(slotMutex, portMAX_DELAY) == pdTRUE) {
            if (emptySlots < TOTAL_SLOTS) {
              ++emptySlots;
            }
            xSemaphoreGive(slotMutex);
          }
          playFeedback(FeedbackPattern::Success);
          openGateBarrier("XE RA");
        } else {
          LOG_W("OUT", "Server phan hoi khong hop le, ma loi: %s", beRes.code);
          playFeedback(FeedbackPattern::Fail);
        }
      } else {
        LOG_E("OUT", "Anh chup khong hop le kiem tra camera");
        playFeedback(FeedbackPattern::Fail);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

void rfidScanTask(void* pvParameters) {
  (void)pvParameters;
  while (true) {
    s_rfidManager.update();

    RC522CardEvent ev;
    while (s_rfidManager.pollEvent(ev)) {
      if (ev.type == RC522EventType::HardwareRecovered) {
        LOG_I("RFID", "%s da tu phuc hoi thanh cong", ev.readerId);
        continue;
      }
      if (ev.type != RC522EventType::CardTapped) {
        continue;
      }

      if (strcmp(ev.readerId, "IN") == 0) {
        if (gateInQueue == nullptr || xQueueSend(gateInQueue, &ev, 0) != pdTRUE) {
          LOG_W("RFID", "gateInQueue day, bo qua the %s", ev.uid.hex);
        }
      } else if (strcmp(ev.readerId, "OUT") == 0) {
        if (gateOutQueue == nullptr || xQueueSend(gateOutQueue, &ev, 0) != pdTRUE) {
          LOG_W("RFID", "gateOutQueue day, bo qua the %s", ev.uid.hex);
        }
      }
    }

    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
