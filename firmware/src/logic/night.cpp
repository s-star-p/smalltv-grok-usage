#include "night.h"

#include "london.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

bool take_num(const char*& p, int* out) {
  if (!std::isdigit(static_cast<unsigned char>(*p))) return false;
  int value = 0;
  int digits = 0;
  while (std::isdigit(static_cast<unsigned char>(*p))) {
    value = value * 10 + (*p - '0');
    ++p;
    ++digits;
    if (digits > 2) return false;
  }
  *out = value;
  return true;
}

bool parse_bounded(const char* text, int lo, int hi, int* out) {
  if (!text || !out) return false;
  while (*text == ' ' || *text == '\t') ++text;
  if (!std::isdigit(static_cast<unsigned char>(*text))) return false;
  char* end = nullptr;
  const long value = std::strtol(text, &end, 10);
  if (end == text) return false;
  while (*end == ' ' || *end == '\t') ++end;
  if (*end != 0) return false;
  if (value < lo || value > hi) return false;
  *out = static_cast<int>(value);
  return true;
}

}  // namespace

NightChoice night_from_remote(const RemoteConfig& cfg) {
  NightChoice choice;
  choice.enabled = cfg.night_mode;
  choice.start_sec = cfg.night_start_sec;
  choice.end_sec = cfg.night_end_sec;
  choice.night_brightness = cfg.night_brightness;
  choice.day_brightness = cfg.day_brightness;
  return choice;
}

NightChoice night_resolve(const RemoteConfig& cfg, const NightLocal& local) {
  if (local.present) return local.choice;
  return night_from_remote(cfg);
}

bool night_in_window(int tod_sec, const NightChoice& choice) {
  if (!choice.enabled) return false;
  if (tod_sec < 0 || tod_sec >= 24 * 3600) return false;
  if (choice.start_sec == choice.end_sec) return false;
  if (choice.start_sec < choice.end_sec) {
    return tod_sec >= choice.start_sec && tod_sec < choice.end_sec;
  }
  return tod_sec >= choice.start_sec || tod_sec < choice.end_sec;
}

bool night_scheduled(int64_t unix_sec, const NightChoice& choice) {
  if (unix_sec < 1700000000LL) return false;
  const CivilTime local = unix_to_london(unix_sec);
  const int tod = local.hour * 3600 + local.min * 60 + local.sec;
  return night_in_window(tod, choice);
}

bool night_parse_hhmm(const char* text, int* sec_out) {
  if (!text || !sec_out) return false;
  while (*text == ' ' || *text == '\t') ++text;
  int hour = 0;
  int minute = 0;
  if (!take_num(text, &hour) || *text != ':') return false;
  ++text;
  if (!take_num(text, &minute)) return false;
  if (*text == ':') {
    ++text;
    int second = 0;
    if (!take_num(text, &second) || second > 59) return false;
  }
  while (*text == ' ' || *text == '\t') ++text;
  if (*text != 0) return false;
  if (hour > 23 || minute > 59) return false;
  *sec_out = hour * 3600 + minute * 60;
  return true;
}

void night_format_hhmm(int sec, char* out, size_t n) {
  if (!out || n == 0) return;
  if (sec < 0) sec = 0;
  sec %= 24 * 3600;
  std::snprintf(out, n, "%02d:%02d", sec / 3600, (sec % 3600) / 60);
}

bool night_parse_local(const char* text, NightChoice* out) {
  if (!text || !out) return false;
  NightChoice choice;
  bool have_enabled = false;
  bool have_start = false;
  bool have_end = false;
  bool have_night = false;
  bool have_day = false;
  const char* cursor = text;
  while (*cursor) {
    const char* line = cursor;
    const char* nl = std::strchr(cursor, '\n');
    size_t len = nl ? static_cast<size_t>(nl - cursor) : std::strlen(cursor);
    if (len && line[len - 1] == '\r') --len;
    if (!nl) cursor += len;
    else cursor = nl + 1;
    if (len == 0) continue;
    char row[48];
    if (len >= sizeof row) return false;
    std::memcpy(row, line, len);
    row[len] = 0;
    char* eq = std::strchr(row, '=');
    if (!eq || eq == row) continue;
    *eq = 0;
    const char* value = eq + 1;
    if (std::strcmp(row, "enabled") == 0) {
      if (std::strcmp(value, "1") == 0 || std::strcmp(value, "true") == 0) choice.enabled = true;
      else if (std::strcmp(value, "0") == 0 || std::strcmp(value, "false") == 0) choice.enabled = false;
      else return false;
      have_enabled = true;
    } else if (std::strcmp(row, "start") == 0) {
      if (!night_parse_hhmm(value, &choice.start_sec)) return false;
      have_start = true;
    } else if (std::strcmp(row, "end") == 0) {
      if (!night_parse_hhmm(value, &choice.end_sec)) return false;
      have_end = true;
    } else if (std::strcmp(row, "night") == 0) {
      if (!parse_bounded(value, 0, 255, &choice.night_brightness)) return false;
      have_night = true;
    } else if (std::strcmp(row, "day") == 0) {
      if (!parse_bounded(value, 1, 255, &choice.day_brightness)) return false;
      have_day = true;
    }
  }
  if (!have_enabled || !have_start || !have_end || !have_night || !have_day) return false;
  *out = choice;
  return true;
}

bool night_parse_form(bool enabled, const char* start, const char* end, const char* mode,
                      const char* night_brightness, const char* day_brightness, NightChoice* out,
                      char* err, size_t err_n) {
  auto fail = [&](const char* msg) {
    if (err && err_n) std::snprintf(err, err_n, "%s", msg);
    return false;
  };
  if (!out) return fail("bad");
  NightChoice choice;
  choice.enabled = enabled;
  if (!night_parse_hhmm(start ? start : "", &choice.start_sec) ||
      !night_parse_hhmm(end ? end : "", &choice.end_sec)) {
    return fail("bad time");
  }
  const char* screen = mode ? mode : "";
  while (*screen == ' ' || *screen == '\t') ++screen;
  if (!parse_bounded(day_brightness, 1, 255, &choice.day_brightness)) return fail("bad brightness");
  if (std::strcmp(screen, "off") == 0) {
    choice.night_brightness = 0;
  } else if (std::strcmp(screen, "dim") == 0) {
    if (!parse_bounded(night_brightness, 1, 255, &choice.night_brightness)) return fail("bad brightness");
  } else {
    return fail("bad mode");
  }
  *out = choice;
  if (err && err_n) err[0] = 0;
  return true;
}
