#include "console.h"
#include "display.h"
#include "logic/github.h"
#include "logic/london.h"
#include "logic/night.h"
#include "logic/remote.h"
#include "logic/render.h"
#include "logic/usage.h"
#include "net.h"
#include "night.h"
#include "pins.h"
#include "settings.h"
#include "version.h"

#include <Arduino.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#if !defined(ESP8266)
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// 8 KB. 1.0.5 measured about 7.1 KB used (1,060 free) because the fetch buffers
// sat under mbedtls_ssl_handshake. Those buffers are heap now, and only after
// the handshake, so the same 8 KB leaves the 3 KB margin. 10 KB would come
// straight out of the heap minimum.
size_t getArduinoLoopTaskStackSize(void) { return 8 * 1024; }

unsigned loop_stack_min() {
  return static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr));
}
#endif

namespace {

Settings g_settings;
RemoteConfig g_config = default_remote();
Usage g_usage;
bool g_have_usage = false;
char g_detail[16] = {0};
char g_logged_ip[20] = {0};
uint32_t g_next_fetch = 0;
uint32_t g_next_update = 0;
uint32_t g_next_draw = 0;
bool g_portal = false;
bool g_force_full = true;
enum class NightHold { Follow, ForceOn, ForceOff };
NightHold g_hold = NightHold::Follow;
bool g_night_on = false;
bool g_dark = false;

void set_detail(const char* text) {
  std::snprintf(g_detail, sizeof g_detail, "%s", text ? text : "");
}

void load_cache() {
  char raw[1024];
  if (!load_cached_usage(raw, sizeof raw)) return;
  Usage parsed;
  double used = 0;
  if (parse_usage(raw, &parsed) && shown_used_percent(parsed, &used)) {
    g_usage = parsed;
    g_have_usage = true;
  }
}

void draw() {
  View view;
  view.style = g_config;
  if (g_have_usage) view.usage = g_usage;
  const time_t now = time(nullptr);
  view.now_unix = now > 1700000000 ? static_cast<int64_t>(now) : 0;
  if (!g_have_usage) {
    view.fresh = Freshness::NoData;
    std::snprintf(view.detail, sizeof view.detail, "%s", g_detail[0] ? g_detail : "NO READING");
  } else {
    view.fresh = freshness_of(g_usage, view.now_unix, g_config.schedule);
    if (g_detail[0]) std::snprintf(view.detail, sizeof view.detail, "%s", g_detail);
  }
  static bool painted = false;
  Paint paint = (!g_force_full && painted) ? Paint::Content : Paint::Full;
  render_view(display(), view, paint);
  g_force_full = false;
  painted = true;
}

void note_station_ip() {
  if (!wifi_connected()) return;
  char ip[20];
  copy_ip(ip, sizeof ip);
  if (!ip[0] || std::strcmp(ip, g_logged_ip) == 0) return;
  std::snprintf(g_logged_ip, sizeof g_logged_ip, "%s", ip);
  console_printf("ip %s\n", ip);
}

void fetch_now() {
  if (!wifi_connected()) {
    set_detail("OFFLINE");
    g_next_fetch = millis() + kPollRetryMs;
    return;
  }
  if (!github_repo_configured(g_settings.owner, g_settings.repo)) {
    set_detail("ADD REPO");
    g_next_fetch = millis() + static_cast<uint32_t>(g_config.poll_minutes) * 60UL * 1000UL;
    return;
  }
  if (time(nullptr) < 1700000000) {
    if (!sync_clock()) {
      set_detail("TIME?");
      g_next_fetch = millis() + kPollRetryMs;
      return;
    }
  }
  char* raw = nullptr;
  const FetchResult settings_result =
      fetch_repo_file(g_settings, "firmware/device-settings.json", &raw);
  if (settings_result.ok && raw) {
    RemoteConfig parsed_cfg = default_remote();
    if (parse_remote_config(raw, &parsed_cfg)) {
      g_config = parsed_cfg;
      console_printf("settings poll %d min, bands %d/%d\n", g_config.poll_minutes, g_config.grey_at,
                    g_config.orange_at);
    } else {
      console_println("settings invalid, compiled defaults");
    }
  } else {
    console_printf("settings http %d, compiled defaults\n", settings_result.http_status);
  }
  std::free(raw);
  raw = nullptr;
  const uint32_t poll_ms = static_cast<uint32_t>(g_config.poll_minutes) * 60UL * 1000UL;
  Usage parsed;
  const FetchResult result = fetch_usage(g_settings, &parsed, &raw);
  if (result.ok) {
    g_usage = parsed;
    g_have_usage = true;
    set_detail("");
    if (raw) save_cached_usage(raw);
    g_next_fetch = millis() + poll_ms;
    double used = 0;
    shown_used_percent(parsed, &used);
    console_printf("usage used %.1f%% http %d\n", used, result.http_status);
  } else {
    if (std::strcmp(result.error, "auth") == 0) set_detail("BAD TOKEN");
    else if (std::strcmp(result.error, "parse") == 0) set_detail("BAD DATA");
    else set_detail("OFFLINE");
    const uint32_t wait = (std::strcmp(result.error, "auth") == 0) ? poll_ms : kPollRetryMs;
    g_next_fetch = millis() + wait;
    console_printf("fetch %s http %d\n", result.error, result.http_status);
  }
  std::free(raw);
}

void sync_night(bool announce) {
  const NightChoice choice = night_resolve(g_config, night_local_state());
  const time_t now = time(nullptr);
  const bool clock_ok = now > 1700000000;
  bool scheduled = false;
  int hour = 0;
  int minute = 0;
  if (clock_ok) {
    const CivilTime local = unix_to_london(static_cast<int64_t>(now));
    hour = local.hour;
    minute = local.min;
    scheduled = night_scheduled(static_cast<int64_t>(now), choice);
  }
  bool want = scheduled;
  if (g_hold == NightHold::ForceOn) want = true;
  else if (g_hold == NightHold::ForceOff) want = false;
  const bool was_on = g_night_on;
  const bool was_dark = g_dark;
  const int requested = want ? choice.night_brightness : choice.day_brightness;
  const int applied = display_brightness(requested);
  g_night_on = want;
  g_dark = applied <= 0;
  if (was_dark && !g_dark) {
    g_force_full = true;
    g_next_draw = millis();
  }
  if (announce || want != was_on) console_println(g_night_on ? "night on" : "night off");
  NightView view;
  view.active = g_night_on;
  view.clock_ok = clock_ok;
  view.hour = hour;
  view.min = minute;
  view.applied = applied;
  view.local_override = night_local_state().present;
  view.serial_override = g_hold != NightHold::Follow;
  night_note(choice, view);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  console_begin();
  console_println("app started");
  Serial.flush();
  console_printf("grok usage meter %s %s\n", FW_ENV, FW_VERSION);
  Serial.flush();
  // Network before the panel. A cold panel init must not be what keeps the
  // cube off the air. The setup AP stays up if the later portal never runs.
  wifi_hold_setup_ap();
  display_begin();
  console_println("display ready");
  Serial.flush();
  if (!storage_begin()) console_println("filesystem failed");
  load_settings(&g_settings);
  if (g_settings.ota[0]) {
    std::memset(g_settings.ota, 0, sizeof g_settings.ota);
    if (save_settings(g_settings)) console_println("ota password cleared");
    else console_println("ota clear failed");
  }
  console_note_secret(g_settings.token);
  night_boot();
  load_cache();
  console_printf("token %s, repo %s/%s\n", g_settings.token[0] ? "set" : "none (public repo)", g_settings.owner,
                g_settings.repo);
  run_setup_portal(&g_settings);
  services_start(&g_settings);
  if (wifi_connected()) {
    set_detail("NTP");
    if (sync_clock()) set_detail("FETCH");
    else set_detail("TIME?");
  } else {
    set_detail("OFFLINE");
  }
  note_station_ip();
  fetch_now();
  sync_night(false);
  if (!g_dark) draw();
  g_next_draw = millis() + 1000;
}

void loop() {
  services_handle();
  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == 'p') g_portal = true;
    if (c == 'n') {
      if (g_hold == NightHold::Follow) g_hold = g_night_on ? NightHold::ForceOff : NightHold::ForceOn;
      else g_hold = NightHold::Follow;
      sync_night(true);
    }
    if (c == 'f') {
      queue_fetch_cycle();
      console_println("fetch queued");
    }
  }
  if (g_portal) {
    g_portal = false;
    display_brightness(255);
    services_stop();
    run_setup_portal(&g_settings, true);
    services_start(&g_settings);
    g_force_full = true;
    note_station_ip();
    g_next_fetch = millis();
    g_next_draw = millis();
  }
  sync_night(false);

  const uint32_t now_ms = millis();
  const bool forced = take_fetch_cycle();
  if (forced || static_cast<int32_t>(now_ms - g_next_fetch) >= 0) fetch_now();
  // After fetch_now returns, so this TLS call does not share its frame.
  // Once after the clock is up, then once a day. Serial f and GET /fetch run it now.
  const bool update_due = static_cast<int32_t>(now_ms - g_next_update) >= 0;
  if ((forced || update_due) && wifi_connected() && github_repo_configured(g_settings.owner, g_settings.repo) && time(nullptr) > 1700000000) {
    g_next_update = now_ms + 24UL * 60UL * 60UL * 1000UL;
    self_update(g_settings);
    console_printf("cycle heap %u min %u maxblk %u\n", heap_free(), min_free_heap(), heap_max_block());
#if !defined(ESP8266)
    console_printf("loop stack min %u\n", loop_stack_min());
#endif
  }
  sync_night(false);
  if (static_cast<int32_t>(now_ms - g_next_draw) >= 0) {
    if (g_dark) {
      g_next_draw = now_ms + 1000;
    } else {
      note_station_ip();
      draw();
      g_next_draw = now_ms + 30000;
    }
  }
  delay(10);
}
