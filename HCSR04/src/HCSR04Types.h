#pragma once

#include <stddef.h>
#include <stdint.h>

enum class HCSR04Error : uint8_t {
  Ok = 0,
  NotInitialized,
  InvalidPin,
  InvalidConfig,
  Timeout,
  NoResponse,
  OutOfRange,
  TooClose,
  EchoStuckHigh
};

const char *hcsr04ErrorToString(HCSR04Error err);

enum class HCSR04SpotState : uint8_t {
  Unknown = 0,
  Empty = 1,
  Occupied = 2
};

const char *hcsr04SpotStateToString(HCSR04SpotState state);
int8_t hcsr04SpotStateToBackend(HCSR04SpotState state);

struct HCSR04SensorConfig {
  int trigPin = -1;
  int echoPin = -1;
  float maxDistanceCm = 100.0f;
  float minValidDistanceCm = 0.5f;
  float temperatureC = 25.0f;
  uint16_t triggerPulseUs = 10;
  uint16_t echoReadyWaitUs = 2000;
  uint16_t echoStartTimeoutUs = 4000;
};

struct HCSR04Reading {
  float distanceCm = -1.0f;
  uint32_t echoUs = 0;
  HCSR04Error error = HCSR04Error::NotInitialized;
  uint32_t timestampMs = 0;

  bool ok() const { return error == HCSR04Error::Ok; }
};

struct HCSR04SpotConfig {
  const char *spotId = "";
  HCSR04SensorConfig sensor;
  float thresholdCm = 15.0f;
  float hysteresisCm = 1.5f;
  uint8_t medianWindow = 3;        // 1..9 rolling median samples
  uint8_t confirmCount = 3;        // Consecutive samples required to flip state
  uint32_t debounceMs = 400;       // Minimum stable time before flipping state
  uint32_t sampleIntervalMs = 60;  // Minimum interval for standalone update()
  bool treatTimeoutAsEmpty = true;
  bool fastInitialLock = true;
  bool emitInitialEvent = false;
};

struct HCSR04SpotStatus {
  const char *spotId = "";
  bool ready = false;
  HCSR04SpotState state = HCSR04SpotState::Unknown;
  HCSR04SpotState previousState = HCSR04SpotState::Unknown;
  float lastRawDistanceCm = -1.0f;
  float filteredDistanceCm = -1.0f;
  HCSR04Error lastError = HCSR04Error::Ok;
  uint32_t totalReads = 0;
  uint32_t validReads = 0;
  uint32_t timeoutReads = 0;
  uint32_t errorReads = 0;
  uint32_t stateChangeCount = 0;
  uint32_t lastUpdateMs = 0;
};

using HCSR04SpotCallback = void (*)(const char *spotId,
                                    HCSR04SpotState newState,
                                    HCSR04SpotState oldState,
                                    float distanceCm,
                                    void *userData);
