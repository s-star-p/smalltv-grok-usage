#include "remote.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

const char* skip_ws(const char* p) {
  while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
  return p;
}

const char* find_value(const char* json, const char* key) {
  const size_t key_len = std::strlen(key);
  bool in_string = false;
  bool escape = false;
  for (const char* p = json; *p; ++p) {
    if (in_string) {
      if (escape) {
        escape = false;
      } else if (*p == '\\') {
        escape = true;
      } else if (*p == '"') {
        in_string = false;
      }
      continue;
    }
    if (*p != '"') continue;
    const char* start = p + 1;
    const char* end = start;
    while (*end && *end != '"') ++end;
    if (!*end) return nullptr;
    const bool match =
        static_cast<size_t>(end - start) == key_len && std::memcmp(start, key, key_len) == 0;
    p = end;
    if (!match) continue;
    const char* after = skip_ws(end + 1);
    if (*after != ':') continue;
    return skip_ws(after + 1);
  }
  return nullptr;
}

bool parse_int(const char* p, int* out) {
  if (!p) return false;
  char* end = nullptr;
  const long v = std::strtol(p, &end, 10);
  if (end == p) return false;
  *out = static_cast<int>(v);
  return true;
}

bool parse_bool_word(const char* p, const char* word) {
  const size_t n = std::strlen(word);
  if (!p || std::strncmp(p, word, n) != 0) return false;
  const char next = p[n];
  return next == 0 || next == ',' || next == '}' || next == ' ' || next == '\n' || next == '\r' ||
         next == '\t';
}

bool parse_bool(const char* p, bool* out) {
  if (!p || !out) return false;
  if (parse_bool_word(p, "true")) {
    *out = true;
    return true;
  }
  if (parse_bool_word(p, "false")) {
    *out = false;
    return true;
  }
  return false;
}

int hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool parse_color(const char* p, Rgb* out) {
  if (!p || *p != '"') return false;
  ++p;
  if (*p == '#') ++p;
  uint8_t bytes[3];
  for (int i = 0; i < 3; ++i) {
    const int hi = hex_val(p[0]);
    const int lo = hex_val(p[1]);
    if (hi < 0 || lo < 0) return false;
    bytes[i] = static_cast<uint8_t>((hi << 4) | lo);
    p += 2;
  }
  if (*p != '"') return false;
  *out = Rgb{bytes[0], bytes[1], bytes[2]};
  return true;
}

bool parse_hhmm(const char* p, int* sec) {
  if (!p || *p != '"') return false;
  int h = 0;
  int m = 0;
  if (std::sscanf(p + 1, "%d:%d", &h, &m) != 2) return false;
  if (h < 0 || h > 23 || m < 0 || m > 59) return false;
  *sec = h * 3600 + m * 60;
  return true;
}

bool parse_version_parts(const char* s, int* major, int* minor, int* patch) {
  if (!s || !*s) return false;
  if (*s == 'v' || *s == 'V') ++s;
  int a = 0;
  int b = 0;
  int c = 0;
  const char* p = s;
  char* end = nullptr;
  a = static_cast<int>(std::strtol(p, &end, 10));
  if (end == p || *end != '.') return false;
  p = end + 1;
  b = static_cast<int>(std::strtol(p, &end, 10));
  if (end == p || *end != '.') return false;
  p = end + 1;
  c = static_cast<int>(std::strtol(p, &end, 10));
  if (end == p || *end != 0) return false;
  if (a < 0 || b < 0 || c < 0 || a > 999 || b > 999 || c > 999) return false;
  *major = a;
  *minor = b;
  *patch = c;
  return true;
}

bool hex64(const char* p, char* dest) {
  if (!p || *p != '"') return false;
  ++p;
  for (int i = 0; i < 64; ++i) {
    if (hex_val(p[i]) < 0) return false;
    dest[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(p[i])));
  }
  if (p[64] != '"') return false;
  dest[64] = 0;
  return true;
}

}  // namespace

RemoteConfig default_remote() { return RemoteConfig{}; }

bool parse_remote_config(const char* json, RemoteConfig* io) {
  if (!json || !io) return false;
  const char* body = skip_ws(json);
  if (*body != '{') return false;

  int number = 0;
  int grey = io->grey_at;
  int orange = io->orange_at;
  bool have_grey = false;
  bool have_orange = false;
  if (parse_int(find_value(json, "grey_at"), &number) && number >= 0 && number <= 99) {
    grey = number;
    have_grey = true;
  }
  if (parse_int(find_value(json, "orange_at"), &number) && number >= 1 && number <= 100) {
    orange = number;
    have_orange = true;
  }
  // Orange must sit strictly above grey. A pair that does not is left alone.
  if (orange > grey) {
    if (have_grey) io->grey_at = grey;
    if (have_orange) io->orange_at = orange;
  }
  Rgb color;
  if (parse_color(find_value(json, "color_grey"), &color)) io->band_grey = color;
  if (parse_color(find_value(json, "color_orange"), &color)) io->band_orange = color;
  if (parse_color(find_value(json, "color_red"), &color)) io->band_red = color;
  if (parse_color(find_value(json, "color_accent"), &color)) io->accent = color;
  if (parse_int(find_value(json, "poll_minutes"), &number) && number >= 5 && number <= 120) {
    io->poll_minutes = number;
  }
  if (parse_int(find_value(json, "day_stale_minutes"), &number) && number >= 15 && number <= 24 * 60) {
    io->schedule.day_max_age_sec = number * 60;
  }
  if (parse_int(find_value(json, "night_margin_minutes"), &number) && number >= 0 && number <= 90) {
    io->schedule.night_margin_sec = number * 60;
  }
  int start = 0;
  int end = 0;
  int last = 0;
  if (parse_hhmm(find_value(json, "day_start"), &start) &&
      parse_hhmm(find_value(json, "day_end"), &end) &&
      parse_hhmm(find_value(json, "last_publish"), &last) && start < end) {
    io->schedule.day_start_sec = start;
    io->schedule.day_end_sec = end;
    io->schedule.last_publish_sec = last;
  }
  bool flag = false;
  if (parse_bool(find_value(json, "night_mode"), &flag)) io->night_mode = flag;
  int clock = 0;
  if (parse_hhmm(find_value(json, "night_start"), &clock)) io->night_start_sec = clock;
  if (parse_hhmm(find_value(json, "night_end"), &clock)) io->night_end_sec = clock;
  if (parse_int(find_value(json, "night_brightness"), &number) && number >= 0 && number <= 255) {
    io->night_brightness = number;
  }
  if (parse_int(find_value(json, "day_brightness"), &number) && number >= 1 && number <= 255) {
    io->day_brightness = number;
  }
  return true;
}

int compare_versions(const char* a, const char* b) {
  int a0, a1, a2, b0, b1, b2;
  if (!parse_version_parts(a, &a0, &a1, &a2) || !parse_version_parts(b, &b0, &b1, &b2)) return -2;
  if (a0 != b0) return a0 < b0 ? -1 : 1;
  if (a1 != b1) return a1 < b1 ? -1 : 1;
  if (a2 != b2) return a2 < b2 ? -1 : 1;
  return 0;
}

bool parse_update_manifest(const char* json, const char* env, UpdateOffer* out) {
  if (!json || !env || !out) return false;
  *out = UpdateOffer{};
  if (*skip_ws(json) != '{') return false;
  char version[24];
  const char* ver = find_value(json, "version");
  if (!ver || *ver != '"') return false;
  ++ver;
  size_t n = 0;
  while (ver[n] && ver[n] != '"' && n + 1 < sizeof version) {
    version[n] = ver[n];
    ++n;
  }
  if (ver[n] != '"') return false;
  version[n] = 0;
  int dummy[3];
  if (!parse_version_parts(version, &dummy[0], &dummy[1], &dummy[2])) return false;

  const char* block = find_value(json, env);
  if (!block || *block != '{') return false;
  const char* close = std::strchr(block, '}');
  if (!close) return false;
  char slice[256];
  const size_t slice_n = static_cast<size_t>(close - block + 1);
  if (slice_n >= sizeof slice) return false;
  std::memcpy(slice, block, slice_n);
  slice[slice_n] = 0;

  char hash[65];
  if (!hex64(find_value(slice, "sha256"), hash)) return false;
  int size = 0;
  if (!parse_int(find_value(slice, "size"), &size) || size <= 0 || size > 2000000) return false;
  std::snprintf(out->version, sizeof out->version, "%s", version);
  std::snprintf(out->sha256, sizeof out->sha256, "%s", hash);
  out->size = size;
  out->ok = true;
  return true;
}

bool find_release_asset(const char* release_json, const char* name, long* id) {
  if (!release_json || !name || !id || !name[0]) return false;
  char needle[96];
  std::snprintf(needle, sizeof needle, "\"name\": \"%s\"", name);
  const char* hit = std::strstr(release_json, needle);
  if (!hit) {
    std::snprintf(needle, sizeof needle, "\"name\":\"%s\"", name);
    hit = std::strstr(release_json, needle);
  }
  if (!hit) return false;
  const char* start = hit;
  while (start > release_json && *start != '{') --start;
  const char* last = nullptr;
  for (const char* p = start; p + 5 < hit; ++p) {
    if (std::strncmp(p, "\"id\"", 4) == 0) last = p + 4;
  }
  if (!last) return false;
  last = skip_ws(last);
  if (*last != ':') return false;
  last = skip_ws(last + 1);
  char* end = nullptr;
  const long value = std::strtol(last, &end, 10);
  if (end == last || value <= 0) return false;
  *id = value;
  return true;
}
