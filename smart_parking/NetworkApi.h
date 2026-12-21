#pragma once

#include <stddef.h>
#include <stdint.h>

enum class GateAction : uint8_t {
  In,   // POST /sessions/in?card_id=...
  Out   // POST /sessions/out?card_id=...
};

struct BackendResponse {
  int status = 0;              // >0: HTTP status (200, 403, 409...); <=0: loi HTTPClient / 0 = chua co WiFi / tham so sai
  const char* code = nullptr;  // Hang chuoi tinh: "SUCCESS", "CARD_NOT_FOUND", ..., "VALIDATION_ERROR", "UNKNOWN", hoac nullptr
};

void initWiFi();

/**
 * @brief Send a raw JPEG image to POST /sessions/in or /sessions/out.
 * @return true if an HTTP response was received (including 4xx/5xx), false on transport/WiFi/arg error.
 */
bool postBackendServer(GateAction action,
                       const char* cardId,
                       const uint8_t* jpgData,
                       size_t jpgLen,
                       BackendResponse& outResp);

/**
 * @brief Send spot state update via POST /spots/{spotId}/{in|out}.
 * @param backendState 1 = occupied ("in"), 0 = empty ("out").
 */
bool postSpotState(const char* spotId, int8_t backendState);
