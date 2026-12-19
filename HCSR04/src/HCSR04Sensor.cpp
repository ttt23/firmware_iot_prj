#include "HCSR04Sensor.h"

#include <Arduino.h>

const char *hcsr04ErrorToString(HCSR04Error err) {
  switch (err) {
    case HCSR04Error::Ok:             return "Ok";
    case HCSR04Error::NotInitialized: return "NotInitialized";
    case HCSR04Error::InvalidPin:     return "InvalidPin";
    case HCSR04Error::InvalidConfig:  return "InvalidConfig";
    case HCSR04Error::Timeout:        return "Timeout";
    case HCSR04Error::NoResponse:     return "NoResponse";
    case HCSR04Error::OutOfRange:     return "OutOfRange";
    case HCSR04Error::TooClose:       return "TooClose";
    case HCSR04Error::EchoStuckHigh:  return "EchoStuckHigh";
    default:                          return "Unknown";
  }
}

void HCSR04Sensor::updateTiming_() {
  float speed = 331.3f + 0.606f * config_.temperatureC;
  if (speed < 100.0f) {
    speed = 331.3f;
  }
  speedOfSoundMps_ = speed;
  timeoutUs_ = static_cast<uint32_t>((config_.maxDistanceCm * 20000.0f / speedOfSoundMps_) * 1.25f) + 500U;
}

HCSR04Error HCSR04Sensor::begin(const HCSR04SensorConfig &config) {
  if (config.trigPin < 0 || config.echoPin < 0 || config.trigPin == config.echoPin) {
    ready_ = false;
    return HCSR04Error::InvalidPin;
  }
  if (config.maxDistanceCm <= 0.0f || config.minValidDistanceCm < 0.0f ||
      config.minValidDistanceCm >= config.maxDistanceCm || config.triggerPulseUs == 0) {
    ready_ = false;
    return HCSR04Error::InvalidConfig;
  }

  config_ = config;
  updateTiming_();

  pinMode(config_.trigPin, OUTPUT);
  digitalWrite(config_.trigPin, LOW);
  pinMode(config_.echoPin, INPUT);

  ready_ = true;
  return HCSR04Error::Ok;
}

void HCSR04Sensor::end() {
  if (ready_ && config_.trigPin >= 0) {
    digitalWrite(config_.trigPin, LOW);
  }
  ready_ = false;
}

HCSR04Reading HCSR04Sensor::readOnce() {
  HCSR04Reading result;
  result.timestampMs = millis();

  if (!ready_) {
    result.error = HCSR04Error::NotInitialized;
    return result;
  }

  if (digitalRead(config_.echoPin) == HIGH) {
    const uint32_t waitStart = micros();
    while (digitalRead(config_.echoPin) == HIGH) {
      if (static_cast<uint32_t>(micros() - waitStart) >= config_.echoReadyWaitUs) {
        result.error = HCSR04Error::EchoStuckHigh;
        return result;
      }
    }
  }

  digitalWrite(config_.trigPin, LOW);
  delayMicroseconds(2);
  digitalWrite(config_.trigPin, HIGH);
  delayMicroseconds(config_.triggerPulseUs);
  digitalWrite(config_.trigPin, LOW);

  const uint32_t trigEndUs = micros();
  while (digitalRead(config_.echoPin) == LOW) {
    if (static_cast<uint32_t>(micros() - trigEndUs) >= config_.echoStartTimeoutUs) {
      result.timestampMs = millis();
      result.echoUs = 0;
      result.error = HCSR04Error::NoResponse;
      return result;
    }
  }

  const uint32_t echoStartUs = micros();
  while (digitalRead(config_.echoPin) == HIGH) {
    if (static_cast<uint32_t>(micros() - echoStartUs) >= timeoutUs_) {
      result.timestampMs = millis();
      result.echoUs = timeoutUs_;
      result.error = HCSR04Error::Timeout;
      return result;
    }
  }

  const uint32_t dur = static_cast<uint32_t>(micros() - echoStartUs);
  result.timestampMs = millis();
  result.echoUs = dur;

  const float cm = static_cast<float>(dur) * (speedOfSoundMps_ / 20000.0f);
  result.distanceCm = cm;

  if (cm < config_.minValidDistanceCm) {
    result.error = HCSR04Error::TooClose;
    return result;
  }
  if (cm > config_.maxDistanceCm) {
    result.error = HCSR04Error::OutOfRange;
    return result;
  }

  result.error = HCSR04Error::Ok;
  return result;
}

HCSR04Reading HCSR04Sensor::readMedian(uint8_t samples, uint16_t gapMs) {
  if (!ready_) {
    HCSR04Reading r;
    r.error = HCSR04Error::NotInitialized;
    r.timestampMs = millis();
    return r;
  }

  if (samples < 1) {
    samples = 1;
  } else if (samples > MAX_MEDIAN_SAMPLES) {
    samples = MAX_MEDIAN_SAMPLES;
  }

  HCSR04Reading valid[MAX_MEDIAN_SAMPLES];
  uint8_t validCount = 0;
  HCSR04Reading lastReading;

  for (uint8_t i = 0; i < samples; ++i) {
    lastReading = readOnce();
    if (lastReading.ok()) {
      valid[validCount++] = lastReading;
    }
    if (i + 1 < samples && gapMs > 0) {
      delay(gapMs);
    }
  }

  if (validCount == 0) {
    return lastReading;
  }

  // Insertion sort on small stack array (<= 9 elements)
  for (uint8_t i = 1; i < validCount; ++i) {
    const HCSR04Reading key = valid[i];
    int j = static_cast<int>(i) - 1;
    while (j >= 0 && valid[j].distanceCm > key.distanceCm) {
      valid[j + 1] = valid[j];
      --j;
    }
    valid[j + 1] = key;
  }

  return valid[validCount / 2];
}

void HCSR04Sensor::setMaxDistanceCm(float maxCm) {
  if (maxCm > config_.minValidDistanceCm && maxCm > 0.0f) {
    config_.maxDistanceCm = maxCm;
    updateTiming_();
  }
}

void HCSR04Sensor::setTemperatureC(float tempC) {
  config_.temperatureC = tempC;
  updateTiming_();
}
