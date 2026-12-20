#pragma once

#include <cstddef>
#include <cstdint>

// Saved on the device. Never commit a filled-in copy.

struct Settings {
  char token[181] = {0};
  char ota[41] = {0};
  char owner[49] = {0};
  char repo[49] = {0};
  char path[65] = {0};
};

static constexpr char kDefaultOwner[] = "";  // blank: the user enters their own repo
static constexpr char kDefaultRepo[] = "";
static constexpr char kDefaultPath[] = "usage.json";
static constexpr uint32_t kPollOkMs = 20UL * 60UL * 1000UL;
static constexpr uint32_t kPollRetryMs = 3UL * 60UL * 1000UL;

bool storage_begin();
bool load_settings(Settings* out);
bool save_settings(const Settings& settings);
bool load_cached_usage(char* buf, size_t cap);
bool save_cached_usage(const char* json);

// Separate from /cfg.txt so a night save does not rewrite the token or reboot.
bool load_night_file(char* buf, size_t cap);
bool save_night_file(const char* text);
void clear_night_file();
