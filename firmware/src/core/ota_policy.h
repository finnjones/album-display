#pragma once
#include <stdint.h>

// Rollback decision for a freshly OTA-flashed image (pure logic; hw/ota.cpp acts on it).
enum class OtaAction { None, MarkValid, Rollback };

constexpr uint32_t kOtaRollbackAfterMs = 120000;

// pending: the running image is in ESP_OTA_IMG_PENDING_VERIFY.
// ready: station online AND the update path is listening (so a later update can still be pushed).
// uptimeMs: milliseconds since boot.
OtaAction otaDecide(bool pending, bool ready, uint32_t uptimeMs);
