#pragma once
#include "shared_state.h"

// Local HTTP API on port 80 (contract: docs/api.md). Call begin() once after Wi-Fi/mDNS are up
// (state.mutex must already exist) and loop() frequently from the task that owns it.
namespace web_api {

void begin(SharedState& state);
void loop();

}  // namespace web_api
