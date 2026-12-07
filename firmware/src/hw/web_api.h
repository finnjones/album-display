#pragma once
#include "shared_state.h"

// Local HTTP API on port 80 (contract: docs/api.md). Call begin() once from setup() (state.mutex
// must already exist); it only registers routes. The server listens only after setListening(true),
// because the provisioning hotspot's own server also needs port 80. Call setListening() and loop()
// frequently from the one task that owns the API.
namespace web_api {

void begin(SharedState& state);
// Idempotent. true: start listening if not already (retried on later calls if the port is busy).
// false: stop listening. Logs once per real change.
void setListening(bool on);
// Serves requests while listening; also runs the delayed factory reset.
void loop();
// True while the HTTP server is listening on port 80.
bool listening();

}  // namespace web_api
