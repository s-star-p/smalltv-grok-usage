#pragma once

// One place for the panel wiring. Pick a board with a build flag.
// Signal names match the ST7789. CS of -1 means the panel select is tied to
// ground and must not be driven. Backlight active-low means LOW is lit.
// SPI is mode 3 on every board (required when chip-select stays low).
//
// Colour: PANEL_BGR 1 sets the MADCTL BGR bit. PANEL_INVERT 1 sends INVON.
// If red and blue are swapped, flip PANEL_BGR. If the picture looks like a
// negative, flip PANEL_INVERT.

#if defined(BOARD_ESP8266_ULTRA)
// SmallTV / SmallTV Ultra / SD Pro clone: ESP-12F, 4 MB.
// Sources: giovi321/smalltv-mod hardware page and the ESP8266 pinout in the
// task (CLK 14, MOSI 13, DC 0, RST 2, CS 15, backlight 5 active-low).
// DC is GPIO0 and RST is GPIO2; both are boot straps. Do not hold them.
static constexpr int PIN_SCLK = 14;
static constexpr int PIN_MOSI = 13;
static constexpr int PIN_DC = 0;
static constexpr int PIN_RST = 2;
static constexpr int PIN_CS = 15;
static constexpr int PIN_BL = 5;
static constexpr bool BL_ACTIVE_LOW = true;
static constexpr bool PANEL_BGR = true;
static constexpr bool PANEL_INVERT = true;
static constexpr int PANEL_OFFSET_X = 0;
static constexpr int PANEL_OFFSET_Y = 0;

#elif defined(BOARD_ESP32_PRO)
// SmallTV Pro: classic ESP32, 8 MB.
// CLK 18, MOSI 23, DC 2, RST 4, CS tied to GND, backlight 25 active-low.
static constexpr int PIN_SCLK = 18;
static constexpr int PIN_MOSI = 23;
static constexpr int PIN_DC = 2;
static constexpr int PIN_RST = 4;
static constexpr int PIN_CS = -1;
static constexpr int PIN_BL = 25;
static constexpr bool BL_ACTIVE_LOW = true;
static constexpr bool PANEL_BGR = false;
static constexpr bool PANEL_INVERT = true;
static constexpr int PANEL_OFFSET_X = 0;
static constexpr int PANEL_OFFSET_Y = 0;

#elif defined(BOARD_ESP32C2_HA)
// The other ESP8684 cube: CH340C next to USB-C, so USB-C speaks serial.
// Microscope table in the Home Assistant thread "Installing ESPHome on
// new Smart Weather Clock" (J0k3r2k1, 2026-04-21), which is the board
// dumped as backup-smartwc.bin. A different pin map from the SDC2 board. Build with
// -D BOARD_ESP32C2_HA (env esp32c2_ha). That YAML is BGR, inverted,
// SPI mode 3, offsets 0.
static constexpr int PIN_SCLK = 4;
static constexpr int PIN_MOSI = 6;
static constexpr int PIN_DC = 5;
static constexpr int PIN_RST = 1;
static constexpr int PIN_CS = -1;
static constexpr int PIN_BL = 18;
static constexpr bool BL_ACTIVE_LOW = true;
static constexpr bool PANEL_BGR = true;
static constexpr bool PANEL_INVERT = true;
static constexpr int PANEL_OFFSET_X = 0;
static constexpr int PANEL_OFFSET_Y = 0;

#elif defined(BOARD_ESP32C2)
// SDC2: bare ESP8684, USB-C is power only, stock updater wants SDC2_*.bin.
// Pins confirmed on hardware in giovi321/smalltv-mod issue #173 and the
// hardware page: CLK 1, MOSI 2, DC 0, RST 3, CS tied to GND, backlight 5
// active-low. DC is GPIO0, a boot strap; do not hold it.
// Panel settings from src/board_esp32c2.h and src/Gfx.cpp in that repo:
// SPI mode 3, RGB (TFT_BGR 0), INVON via the IPS init path, offsets 0
// at rotation 0. See FIRMWARE.md.
static constexpr int PIN_SCLK = 1;
static constexpr int PIN_MOSI = 2;
static constexpr int PIN_DC = 0;
static constexpr int PIN_RST = 3;
static constexpr int PIN_CS = -1;
static constexpr int PIN_BL = 5;
static constexpr bool BL_ACTIVE_LOW = true;
static constexpr bool PANEL_BGR = false;
static constexpr bool PANEL_INVERT = true;
static constexpr int PANEL_OFFSET_X = 0;
static constexpr int PANEL_OFFSET_Y = 0;

#else
#error "Define one of BOARD_ESP8266_ULTRA, BOARD_ESP32_PRO, BOARD_ESP32C2, BOARD_ESP32C2_HA"
#endif
