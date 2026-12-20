#pragma once

// Bump this when a release should install itself on the cubes.
// CI reads the same string when it publishes the firmware release.
#define FW_VERSION "1.0.8"

#if defined(BOARD_ESP8266_ULTRA)
#define FW_ENV "esp8266"
#elif defined(BOARD_ESP32_PRO)
#define FW_ENV "esp32"
#elif defined(BOARD_ESP32C2) || defined(BOARD_ESP32C2_HA)
#define FW_ENV "esp32c2"
#else
#define FW_ENV "unknown"
#endif
