#include "console.h"

#include "logic/logbuf.h"

#include <Arduino.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

#if !defined(ESP8266)
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

namespace {

LogBuf<6144> g_log;
bool g_in_hook = false;
// Static so a log line never sits on loopTask or the 2096-byte ISR stack.
char g_hook_line[192];
char g_print_line[192];

struct Lock {
  Lock() {
#if defined(ESP32)
    portENTER_CRITICAL(&mux);
#elif defined(ESP8266)
    noInterrupts();
#endif
  }
  ~Lock() {
#if defined(ESP32)
    portEXIT_CRITICAL(&mux);
#elif defined(ESP8266)
    interrupts();
#endif
  }
#if defined(ESP32)
  static portMUX_TYPE mux;
#endif
};

#if defined(ESP32)
portMUX_TYPE Lock::mux = portMUX_INITIALIZER_UNLOCKED;
#endif

void append_masked(const char* data, size_t n) {
  if (!data || n == 0) return;
  Lock lock;
  g_log.append(data, n);
}

class Tee : public Print {
 public:
  size_t write(uint8_t c) override {
    Serial.write(c);
    char ch = static_cast<char>(c);
    append_masked(&ch, 1);
    return 1;
  }

  size_t write(const uint8_t* buffer, size_t size) override {
    if (!buffer || size == 0) return 0;
    Serial.write(buffer, size);
    append_masked(reinterpret_cast<const char*>(buffer), size);
    return size;
  }
};

Tee g_tee;

#if !defined(ESP8266)
int log_hook(const char* fmt, va_list ap) {
  if (!fmt) return 0;
  // The ISR stack is 2096 bytes. Formatting here overflowed it during SHA.
  if (g_in_hook || xPortInIsrContext()) return std::vprintf(fmt, ap);
  g_in_hook = true;
  va_list copy;
  va_copy(copy, ap);
  const int n = std::vsnprintf(g_hook_line, sizeof g_hook_line, fmt, copy);
  va_end(copy);
  if (n > 0) {
    size_t use = static_cast<size_t>(n);
    if (use >= sizeof g_hook_line) use = sizeof g_hook_line - 1;
    append_masked(g_hook_line, use);
  }
  const int wrote = std::vprintf(fmt, ap);
  g_in_hook = false;
  return wrote;
}
#endif

}  // namespace

void console_begin() {
#if !defined(ESP8266)
  esp_log_set_vprintf(log_hook);
#else
  (void)0;
#endif
}

void console_printf(const char* fmt, ...) {
  if (!fmt) return;
  va_list ap;
  va_start(ap, fmt);
  const int n = std::vsnprintf(g_print_line, sizeof g_print_line, fmt, ap);
  va_end(ap);
  if (n <= 0) return;
  size_t use = static_cast<size_t>(n);
  if (use >= sizeof g_print_line) use = sizeof g_print_line - 1;
  Serial.write(reinterpret_cast<const uint8_t*>(g_print_line), use);
  append_masked(g_print_line, use);
}

void console_println(const char* line) {
  console_printf("%s\n", line ? line : "");
}

void console_note_secret(const char* secret) {
  Lock lock;
  g_log.add_secret(secret);
}

size_t console_copy(char* dst, size_t cap) {
  Lock lock;
  return g_log.copy(dst, cap);
}

void console_clear() {
  Lock lock;
  g_log.clear();
}

Print& console_print() { return g_tee; }
