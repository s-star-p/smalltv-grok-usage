#include "console.h"
#include "settings.h"

#include <Arduino.h>
#include <LittleFS.h>

#include <cstdio>
#include <cstring>

namespace {

bool read_file(const char* path, char* buf, size_t cap) {
  if (!buf || cap < 2) return false;
  File file = LittleFS.open(path, "r");
  if (!file) return false;
  const size_t n = file.read(reinterpret_cast<uint8_t*>(buf), cap - 1);
  file.close();
  buf[n] = 0;
  return n > 0;
}

bool write_file(const char* path, const char* text) {
  File file = LittleFS.open(path, "w");
  if (!file) return false;
  const size_t n = std::strlen(text);
  const bool ok = file.write(reinterpret_cast<const uint8_t*>(text), n) == n;
  file.close();
  return ok;
}

void copy_fit(char* dst, size_t cap, const char* src) {
  if (!dst || cap == 0) return;
  if (!src) {
    dst[0] = 0;
    return;
  }
  std::snprintf(dst, cap, "%s", src);
}

void apply_line(Settings* out, const char* key, const char* value) {
  if (std::strcmp(key, "token") == 0) copy_fit(out->token, sizeof out->token, value);
  else if (std::strcmp(key, "ota") == 0) copy_fit(out->ota, sizeof out->ota, value);
  else if (std::strcmp(key, "owner") == 0) copy_fit(out->owner, sizeof out->owner, value);
  else if (std::strcmp(key, "repo") == 0) copy_fit(out->repo, sizeof out->repo, value);
  else if (std::strcmp(key, "path") == 0) copy_fit(out->path, sizeof out->path, value);
}

}  // namespace

bool storage_begin() {
#if defined(ESP8266)
  if (LittleFS.begin()) return true;
  console_println("formatting filesystem");
  if (!LittleFS.format()) return false;
  return LittleFS.begin();
#else
  return LittleFS.begin(true);
#endif
}

bool load_settings(Settings* out) {
  if (!out) return false;
  *out = Settings{};
  copy_fit(out->owner, sizeof out->owner, kDefaultOwner);
  copy_fit(out->repo, sizeof out->repo, kDefaultRepo);
  copy_fit(out->path, sizeof out->path, kDefaultPath);
  char buf[768];
  if (!read_file("/cfg.txt", buf, sizeof buf)) return false;
  char* cursor = buf;
  while (*cursor) {
    char* end = std::strchr(cursor, '\n');
    if (end) *end = 0;
    char* cr = std::strchr(cursor, '\r');
    if (cr) *cr = 0;
    char* eq = std::strchr(cursor, '=');
    if (eq && eq != cursor) {
      *eq = 0;
      apply_line(out, cursor, eq + 1);
    }
    if (!end) break;
    cursor = end + 1;
  }
  if (!out->owner[0]) copy_fit(out->owner, sizeof out->owner, kDefaultOwner);
  if (!out->repo[0]) copy_fit(out->repo, sizeof out->repo, kDefaultRepo);
  if (!out->path[0]) copy_fit(out->path, sizeof out->path, kDefaultPath);
  return true;
}

bool save_settings(const Settings& settings) {
  char buf[768];
  std::snprintf(buf, sizeof buf, "token=%s\nota=%s\nowner=%s\nrepo=%s\npath=%s\n", settings.token,
                settings.ota, settings.owner, settings.repo, settings.path);
  return write_file("/cfg.txt", buf);
}

bool load_cached_usage(char* buf, size_t cap) { return read_file("/last.json", buf, cap); }

bool save_cached_usage(const char* json) {
  if (!json) return false;
  return write_file("/last.json", json);
}

bool load_night_file(char* buf, size_t cap) { return read_file("/night.txt", buf, cap); }

bool save_night_file(const char* text) {
  if (!text) return false;
  return write_file("/night.txt", text);
}

void clear_night_file() {
  if (LittleFS.exists("/night.txt")) LittleFS.remove("/night.txt");
}
