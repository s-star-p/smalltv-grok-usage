#pragma once

#include "canvas.h"
#include "usage.h"

// Values the cube can pick up from firmware/device-settings.json.
// Anything missing or out of range stays at the compiled default.
struct RemoteConfig {
  // Used-percent bands, inclusive upper bounds. 0–grey_at is grey,
  // grey_at+1–orange_at is orange, and above that is red.
  int grey_at = 60;
  int orange_at = 80;
  Rgb band_grey{180, 184, 190};
  Rgb band_orange{184, 116, 70};
  Rgb band_red{168, 84, 80};
  Rgb accent{176, 158, 120};
  int poll_minutes = 20;
  Schedule schedule{};
  // Europe/London. The end is exclusive and may be earlier than the start.
  bool night_mode = true;
  int night_start_sec = 23 * 3600;
  int night_end_sec = 7 * 3600;
  int night_brightness = 0;
  int day_brightness = 255;
};

RemoteConfig default_remote();

// Overlays valid fields onto *io (start from default_remote()).
// Returns false when json is not an object. Invalid fields are left alone.
bool parse_remote_config(const char* json, RemoteConfig* io);

// -1 if a<b, 0 if equal, 1 if a>b, -2 if either side is not major.minor.patch.
// A leading 'v' is ignored.
int compare_versions(const char* a, const char* b);

struct UpdateOffer {
  char version[24] = {0};
  char sha256[65] = {0};
  int size = 0;
  bool ok = false;
};

// env is "esp8266" or "esp32". sha256 must be 64 hex digits.
bool parse_update_manifest(const char* json, const char* env, UpdateOffer* out);

// Finds a release asset id by its "name". The id is the nearest preceding "id".
bool find_release_asset(const char* release_json, const char* name, long* id);
