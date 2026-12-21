#include "SpotTask.h"

#include <Arduino.h>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <stdio.h>
#include <vector>
#include "Config.h"
#include "HCSR04.h"
#include "Logger.h"
#include "NetworkApi.h"

namespace {

HCSR04Spot s_spots[NUM_SPOTS];
HCSR04SpotManager s_spotManager;

const char* s_activeSpots[NUM_SPOTS] = {};
int s_currActiveSpot = 0;
std::vector<const char*> s_spotNeedSync;
uint32_t s_lastSyncRetryMs = 0;

void printSnapshot() {
  char buf[LOG_BUFFER_SIZE];
  size_t pos = 0;
  buf[0] = '\0';

  int printedCount = 0;
  for (int i = 0; i < s_currActiveSpot; ++i) {
    HCSR04Spot* spot = s_spotManager.findSpot(s_activeSpots[i]);
    if (spot != nullptr) {
      const float distCm = spot->getLastDistanceCm();
      if (pos < sizeof(buf) - 1) {
        int written = 0;
        if (distCm >= 0.0f) {
          written = snprintf(buf + pos, sizeof(buf) - pos, "%s%s=%s(%.1fcm)",
                             (printedCount > 0) ? ", " : "",
                             spot->getSpotId(),
                             hcsr04SpotStateToString(spot->getState()),
                             distCm);
        } else {
          written = snprintf(buf + pos, sizeof(buf) - pos, "%s%s=%s(--)",
                             (printedCount > 0) ? ", " : "",
                             spot->getSpotId(),
                             hcsr04SpotStateToString(spot->getState()));
        }
        if (written > 0) {
          const size_t remaining = sizeof(buf) - 1 - pos;
          pos += (static_cast<size_t>(written) < remaining)
                     ? static_cast<size_t>(written)
                     : remaining;
        }
      }
      ++printedCount;
    }
  }

  LOG_I("SPOT", "%s", buf);
}

void addToNeedSyncList(const char* spotId) {
  for (size_t i = 0; i < s_spotNeedSync.size(); ++i) {
    if (strcmp(spotId, s_spotNeedSync[i]) == 0) {
      return;
    }
  }
  s_spotNeedSync.push_back(spotId);
}

void removeFromNeedSyncList(const char* spotId) {
  if (spotId == nullptr) {
    return;
  }
  for (size_t i = 0; i < s_spotNeedSync.size(); ++i) {
    if (s_spotNeedSync[i] != nullptr && strcmp(spotId, s_spotNeedSync[i]) == 0) {
      s_spotNeedSync.erase(s_spotNeedSync.begin() + i);
      break;
    }
  }
}

void syncSpotOnChange(HCSR04Spot* spot) {
  const int8_t backendState = spot->toBackendState();

  const char* spotId = spot->getSpotId();
  if (spotId == nullptr || spotId[0] == '\0') {
    return;
  }

  const bool ok = postSpotState(spotId, backendState);
  if (!ok) {
    s_lastSyncRetryMs = millis();
    addToNeedSyncList(spotId);
    LOG_W("HTTP", "Danh dau %s cho gui lai sau %lu ms",
          spot->getSpotId(), static_cast<unsigned long>(SPOT_SYNC_RETRY_INTERVAL_MS));
  } else {
    removeFromNeedSyncList(spotId);
    LOG_I("HTTP", "Cap nhat trang thai vi tri %s len server thanh cong", spotId);
  }
}

void processPendingSyncs() {
  if (s_spotNeedSync.empty()) {
    return;
  }

  const uint32_t now = millis();
  if (now - s_lastSyncRetryMs < SPOT_SYNC_RETRY_INTERVAL_MS) {
    return;
  }

  size_t i = 0;
  while (i < s_spotNeedSync.size()) {
    const char* spotId = s_spotNeedSync[i];
    HCSR04Spot* spot = (spotId != nullptr) ? s_spotManager.findSpot(spotId) : nullptr;
    if (spot == nullptr) {
      LOG_W("HTTP", "Khong tim thay spot '%s', xoa khoi danh sach cho dong bo",
            (spotId != nullptr) ? spotId : "null");
      s_spotNeedSync.erase(s_spotNeedSync.begin() + i);
      continue;
    }

    const int8_t backendState = spot->toBackendState();
    if (backendState != 0 && backendState != 1) {
      LOG_D("HTTP", "Bo qua gui lai %s vi trang thai chua xac dinh", spotId);
      ++i;
      continue;
    }

    const bool ok = postSpotState(spotId, backendState);
    if (ok) {
      s_spotNeedSync.erase(s_spotNeedSync.begin() + i);
      LOG_I("HTTP", "Gui lai trang thai vi tri %s len server thanh cong", spotId);
    } else {
      LOG_W("HTTP", "Gui lai %s that bai, se thu lai sau %lu ms",
            spotId, static_cast<unsigned long>(SPOT_SYNC_RETRY_INTERVAL_MS));
      break;
    }
  }

  if (!s_spotNeedSync.empty()) {
    s_lastSyncRetryMs = millis();
  }
}

}  // namespace

bool initSpots() {
  bool success = true;
  int activeIdx = 0;

  s_spotManager.clear();
  s_currActiveSpot = 0;
  s_spotNeedSync.clear();
  s_spotNeedSync.reserve(NUM_SPOTS + 1);

  for (int i = 0; i < NUM_SPOTS; ++i) {
    HCSR04SpotConfig spotConfig;
    spotConfig.spotId = SPOT_PIN_MAPPING[i].spotId;
    spotConfig.sensor.trigPin = SPOT_PIN_MAPPING[i].trigPin;
    spotConfig.sensor.echoPin = SPOT_PIN_MAPPING[i].echoPin;

    const HCSR04Error e = s_spots[i].begin(spotConfig);
    if (e == HCSR04Error::Ok && s_spotManager.addSpot(&s_spots[i])) {
      LOG_I("SPOT", "%s san sang (TRIG = %d, ECHO = %d)",
            spotConfig.spotId, spotConfig.sensor.trigPin, spotConfig.sensor.echoPin);
      s_activeSpots[activeIdx++] = SPOT_PIN_MAPPING[i].spotId;
      ++s_currActiveSpot;
    } else if (e != HCSR04Error::Ok) {
      success = false;
      LOG_E("SPOT", "Khoi tao spot %s that bai: %s", spotConfig.spotId, hcsr04ErrorToString(e));
    } else {
      success = false;
      LOG_E("SPOT", "Khong the them %s vao spotManager", spotConfig.spotId);
    }
  }

  if (success) {
    LOG_I("SPOT", "Khoi tao thanh cong %u/%d vi tri",
          static_cast<unsigned>(s_spotManager.count()), NUM_SPOTS);
  } else {
    LOG_W("SPOT", "Chi khoi tao duoc %u/%d vi tri",
          static_cast<unsigned>(s_spotManager.count()), NUM_SPOTS);
  }
  return success;
}

void spotTask(void* pvParameters) {
  (void)pvParameters;
  while (true) {
    HCSR04Spot* changed = s_spotManager.update();
    if (changed != nullptr) {
      printSnapshot();
      syncSpotOnChange(changed);
    }
    processPendingSyncs();
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}
