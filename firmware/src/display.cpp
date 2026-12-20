#include "console.h"
#include "display.h"

#include "pins.h"

#include <Arduino.h>
#include <SPI.h>

namespace {

SPISettings spi_settings(40000000, MSBFIRST, SPI_MODE3);

uint16_t pack(Rgb color) {
  return static_cast<uint16_t>(((color.r & 0xF8) << 8) | ((color.g & 0xFC) << 3) | (color.b >> 3));
}

void cs_low() {
  if (PIN_CS >= 0) digitalWrite(PIN_CS, LOW);
}

void cs_high() {
  if (PIN_CS >= 0) digitalWrite(PIN_CS, HIGH);
}

void write_cmd(uint8_t cmd) {
  digitalWrite(PIN_DC, LOW);
  SPI.transfer(cmd);
}

void write_data(const uint8_t* data, size_t n) {
  digitalWrite(PIN_DC, HIGH);
  while (n) {
    const size_t chunk = n > 64 ? 64 : n;
    SPI.writeBytes(data, chunk);
    data += chunk;
    n -= chunk;
  }
}

void command(uint8_t cmd, const uint8_t* data = nullptr, size_t n = 0) {
  SPI.beginTransaction(spi_settings);
  cs_low();
  write_cmd(cmd);
  if (n) write_data(data, n);
  cs_high();
  SPI.endTransaction();
}

void set_window(int x, int y, int w, int h) {
  x += PANEL_OFFSET_X;
  y += PANEL_OFFSET_Y;
  const int x2 = x + w - 1;
  const int y2 = y + h - 1;
  const uint8_t col[] = {static_cast<uint8_t>(x >> 8), static_cast<uint8_t>(x),
                         static_cast<uint8_t>(x2 >> 8), static_cast<uint8_t>(x2)};
  const uint8_t row[] = {static_cast<uint8_t>(y >> 8), static_cast<uint8_t>(y),
                         static_cast<uint8_t>(y2 >> 8), static_cast<uint8_t>(y2)};
  write_cmd(0x2A);
  write_data(col, 4);
  write_cmd(0x2B);
  write_data(row, 4);
  write_cmd(0x2C);
}

class PanelCanvas : public Canvas {
 public:
  void fill(Rgb color) override { fill_rect(0, 0, kWidth, kHeight, color); }

  void fill_rect(int x, int y, int w, int h, Rgb color) override {
    if (w <= 0 || h <= 0) return;
    if (x < 0) {
      w += x;
      x = 0;
    }
    if (y < 0) {
      h += y;
      y = 0;
    }
    if (x + w > kWidth) w = kWidth - x;
    if (y + h > kHeight) h = kHeight - y;
    if (w <= 0 || h <= 0) return;

    const uint16_t packed = pack(color);
    uint8_t block[128];
    for (int i = 0; i < 64; ++i) {
      block[i * 2] = static_cast<uint8_t>(packed >> 8);
      block[i * 2 + 1] = static_cast<uint8_t>(packed);
    }
    SPI.beginTransaction(spi_settings);
    cs_low();
    set_window(x, y, w, h);
    digitalWrite(PIN_DC, HIGH);
    const int pixels = w * h;
    int left = pixels;
    while (left > 0) {
      const int n = left > 64 ? 64 : left;
      SPI.writeBytes(block, static_cast<uint32_t>(n * 2));
      left -= n;
      if ((left & 0x3fff) == 0) yield();
    }
    cs_high();
    SPI.endTransaction();
  }

  void span(int x, int y, const Rgb* pixels, int n) override {
    if (y < 0 || y >= kHeight || n <= 0 || !pixels) return;
    int src = 0;
    if (x < 0) {
      src = -x;
      n -= src;
      x = 0;
    }
    if (x + n > kWidth) n = kWidth - x;
    if (n <= 0) return;

    uint8_t bytes[kWidth * 2];
    for (int i = 0; i < n; ++i) {
      const uint16_t packed = pack(pixels[src + i]);
      bytes[i * 2] = static_cast<uint8_t>(packed >> 8);
      bytes[i * 2 + 1] = static_cast<uint8_t>(packed);
    }
    SPI.beginTransaction(spi_settings);
    cs_low();
    set_window(x, y, n, 1);
    write_data(bytes, static_cast<size_t>(n * 2));
    cs_high();
    SPI.endTransaction();
    yield();
  }
};

PanelCanvas g_panel;
bool g_asleep = false;
bool g_pwm = false;
bool g_pwm_failed = false;
int g_level = -1;

void pwm_stop() {
  if (PIN_BL < 0) return;
  if (g_pwm) {
#if defined(ESP8266)
    digitalWrite(PIN_BL, BL_ACTIVE_LOW ? HIGH : LOW);
#elif ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcDetach(PIN_BL);
#else
    ledcDetachPin(PIN_BL);
#endif
    g_pwm = false;
  }
  pinMode(PIN_BL, OUTPUT);
}

void backlight_off() {
  if (PIN_BL < 0) return;
  pwm_stop();
  digitalWrite(PIN_BL, BL_ACTIVE_LOW ? HIGH : LOW);
}

void backlight_full() {
  if (PIN_BL < 0) return;
  pwm_stop();
  digitalWrite(PIN_BL, BL_ACTIVE_LOW ? LOW : HIGH);
}

bool backlight_pwm(int brightness) {
  if (PIN_BL < 0) return false;
  if (brightness < 1) brightness = 1;
  if (brightness > 254) brightness = 254;
  const int duty = BL_ACTIVE_LOW ? (255 - brightness) : brightness;
#if defined(ESP8266)
  analogWriteRange(255);
  analogWriteFreq(5000);
  analogWrite(PIN_BL, duty);
  g_pwm = true;
  return true;
#elif ESP_ARDUINO_VERSION_MAJOR >= 3
  if (!g_pwm) {
    if (!ledcAttach(PIN_BL, 5000, 8)) return false;
    g_pwm = true;
  }
  return ledcWrite(PIN_BL, static_cast<uint32_t>(duty));
#else
  if (!g_pwm) {
    ledcSetup(0, 5000, 8);
    ledcAttachPin(PIN_BL, 0);
    g_pwm = true;
  }
  ledcWrite(0, duty);
  return true;
#endif
}

void panel_sleep() {
  if (g_asleep) return;
  command(0x28);
  command(0x10);
  g_asleep = true;
}

void panel_wake() {
  if (!g_asleep) return;
  command(0x11);
  delay(120);
  command(0x29);
  g_asleep = false;
}

int apply_brightness(int brightness) {
  if (PIN_BL < 0) return 255;
  if (brightness < 0) brightness = 0;
  if (brightness > 255) brightness = 255;
  if (g_pwm_failed && brightness > 0 && brightness < 255) brightness = 255;
  if (brightness == g_level) return g_level;
  if (brightness == 0) {
    backlight_off();
    panel_sleep();
    g_level = 0;
    return 0;
  }
  panel_wake();
  if (brightness >= 255) {
    backlight_full();
    g_level = 255;
    return 255;
  }
  if (!backlight_pwm(brightness)) {
    g_pwm_failed = true;
    console_println("backlight pwm failed");
    backlight_full();
    g_level = 255;
    return 255;
  }
  g_level = brightness;
  return brightness;
}

}  // namespace

void display_begin() {
  console_println("display init");
  Serial.flush();
  pinMode(PIN_BL, OUTPUT);
  // Off until DISPON. A cold ST7789 stays black if the backlight is forced on
  // while the controller is still in sleep; a soft reboot leaves it awake.
  digitalWrite(PIN_BL, BL_ACTIVE_LOW ? HIGH : LOW);
  pinMode(PIN_DC, OUTPUT);
  digitalWrite(PIN_DC, HIGH);
  if (PIN_CS >= 0) {
    pinMode(PIN_CS, OUTPUT);
    digitalWrite(PIN_CS, HIGH);
  }
  if (PIN_RST >= 0) {
    pinMode(PIN_RST, OUTPUT);
    digitalWrite(PIN_RST, HIGH);
    delay(200);
    digitalWrite(PIN_RST, LOW);
    delay(20);
    digitalWrite(PIN_RST, HIGH);
    delay(200);
  }

#if defined(ESP8266)
  SPI.begin();
#else
  SPI.begin(PIN_SCLK, -1, PIN_MOSI, PIN_CS >= 0 ? PIN_CS : -1);
#endif
  SPI.setFrequency(40000000);

  const uint8_t madctl = PANEL_BGR ? 0x08 : 0x00;
  command(0x01);
  delay(150);
  command(0x11);
  delay(150);
  const uint8_t colmod[] = {0x55};
  command(0x3A, colmod, 1);
  command(0x36, &madctl, 1);
  const uint8_t porch[] = {0x0C, 0x0C, 0x00, 0x33, 0x33};
  command(0xB2, porch, 5);
  const uint8_t gctrl[] = {0x35};
  command(0xB7, gctrl, 1);
  const uint8_t vcom[] = {0x19};
  command(0xBB, vcom, 1);
  const uint8_t lcm[] = {0x2C};
  command(0xC0, lcm, 1);
  const uint8_t vdv[] = {0x01};
  command(0xC2, vdv, 1);
  const uint8_t vrh[] = {0x12};
  command(0xC3, vrh, 1);
  const uint8_t vds[] = {0x20};
  command(0xC4, vds, 1);
  const uint8_t frame[] = {0x0F};
  command(0xC6, frame, 1);
  const uint8_t power[] = {0xA4, 0xA1};
  command(0xD0, power, 2);
  const uint8_t gamma_p[] = {0xD0, 0x04, 0x0D, 0x11, 0x13, 0x2B, 0x3F,
                             0x54, 0x4C, 0x18, 0x0D, 0x0B, 0x1F, 0x23};
  command(0xE0, gamma_p, sizeof gamma_p);
  const uint8_t gamma_n[] = {0xD0, 0x04, 0x0C, 0x11, 0x13, 0x2C, 0x3F,
                             0x44, 0x51, 0x2F, 0x1F, 0x1F, 0x20, 0x23};
  command(0xE1, gamma_n, sizeof gamma_n);
  command(PANEL_INVERT ? 0x21 : 0x20);
  command(0x13);
  command(0x29);
  delay(120);
  digitalWrite(PIN_BL, BL_ACTIVE_LOW ? LOW : HIGH);
  g_level = 255;
  g_panel.fill(Rgb{14, 16, 22});
}

Canvas& display() { return g_panel; }

int display_brightness(int brightness) { return apply_brightness(brightness); }
