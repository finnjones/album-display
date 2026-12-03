#include <Arduino.h>
#include "config.h"

void setup() {
  Serial.begin(115200);
  Serial.printf("album-display firmware %s\n", FIRMWARE_VERSION);
}

void loop() {}
