#pragma once

#include "remote.h"

#include <cstddef>
#include <cstdint>

// Screen-off window. Times are seconds from local midnight.
// A window may cross midnight. The end is exclusive, so 07:00 is day.
// start == end is an empty window.
struct NightChoice {
  bool enabled = true;
  int start_sec = 23 * 3600;
  int end_sec = 7 * 3600;
  int night_brightness = 0;
  int day_brightness = 255;
};

// present means the device page saved a full set, which wins over GitHub.
struct NightLocal {
  bool present = false;
  NightChoice choice{};
};

NightChoice night_from_remote(const RemoteConfig& cfg);
NightChoice night_resolve(const RemoteConfig& cfg, const NightLocal& local);

// Local time of day. enabled false, or an empty window, is never night.
bool night_in_window(int tod_sec, const NightChoice& choice);

// False when the clock is not set (unix < 1700000000): the screen stays on.
bool night_scheduled(int64_t unix_sec, const NightChoice& choice);

bool night_parse_hhmm(const char* text, int* sec_out);
void night_format_hhmm(int sec, char* out, size_t n);

// A complete /night.txt. False leaves *out unchanged.
bool night_parse_local(const char* text, NightChoice* out);

// Form fields. mode is "off" or "dim". On failure *out is unchanged.
bool night_parse_form(bool enabled, const char* start, const char* end, const char* mode,
                      const char* night_brightness, const char* day_brightness, NightChoice* out,
                      char* err, size_t err_n);
