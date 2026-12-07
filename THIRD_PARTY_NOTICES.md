# Third-party notices

The published app and firmware contain the libraries below. The full source of this project is in
this repository.

## Display firmware

| Library | Licence |
| --- | --- |
| arduino-esp32 (Arduino core for the ESP32) | LGPL-2.1, as declared by the project |
| ESP-IDF (including mbedTLS), used by arduino-esp32 | Apache-2.0, as declared by the project |
| ESP32-HUB75-MatrixPanel-DMA | MIT |
| Adafruit GFX Library | BSD 2-Clause |
| Adafruit BusIO (used by Adafruit GFX) | MIT |
| ArduinoJson | MIT |
| TJpg_Decoder | BSD 2-Clause ("FreeBSD License") |
| TJpgDec (Tiny JPEG Decompressor by ChaN, bundled in TJpg_Decoder) | ChaN's own permissive licence: free to use, modify and redistribute, no warranty, copyright notice kept |

The LGPL covers arduino-esp32. The complete source of this firmware is in this repository, so
anyone can rebuild it against a modified arduino-esp32.

## Android app

| Library | Licence |
| --- | --- |
| AndroidX (core-ktx, activity, lifecycle, navigation, DataStore) | Apache-2.0 |
| Jetpack Compose (UI, Material 3, icons, Google Fonts support) | Apache-2.0 |
| Kotlin standard library | Apache-2.0 |
| kotlinx.serialization | Apache-2.0 |
| kotlinx.coroutines | Apache-2.0 |
| OkHttp | Apache-2.0 |
| AppAuth for Android | Apache-2.0 |
| ESP-IDF provisioning library for Android (Espressif) | Apache-2.0 |
| GreenRobot EventBus | Apache-2.0 |
| Google Play services code scanner | Android Software Development Kit License, as declared by the project |
