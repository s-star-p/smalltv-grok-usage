#include "github.h"
#include "logbuf.h"
#include "london.h"
#include "night.h"
#include "remote.h"
#include "sha256.h"
#include "usage.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace {

int g_failed = 0;

void check(bool ok, const char* expr, const char* file, int line) {
  if (ok) return;
  std::fprintf(stderr, "FAIL %s:%d  %s\n", file, line, expr);
  ++g_failed;
}

#define CHECK(expr) check(static_cast<bool>(expr), #expr, __FILE__, __LINE__)

int64_t utc(int y, int m, int d, int h, int mi, int s) {
  return civil_to_unix(y, m, d, h, mi, s);
}

Usage reading(double remaining, int64_t updated, int64_t resets = 0) {
  Usage u;
  u.has_remaining = true;
  u.remaining_percent = remaining;
  u.has_updated = updated != 0;
  u.updated_at = updated;
  if (resets) {
    u.has_resets = true;
    u.resets_at = resets;
  }
  return u;
}

}  // namespace

int main(int argc, char** argv) {
  CHECK(days_from_civil(1970, 1, 1) == 0);
  CHECK(weekday_sun0(1970, 1, 1) == 4);
  CHECK(weekday_sun0(2026, 12, 14) == 1);
  CHECK(last_sunday(2026, 3) == 29);
  CHECK(last_sunday(2026, 10) == 25);

  CivilTime epoch = unix_to_utc(0);
  CHECK(epoch.year == 1970 && epoch.month == 1 && epoch.day == 1);
  CHECK(epoch.wday == 4);

  CHECK(london_offset(utc(2026, 12, 14, 15, 0, 0)) == 0);
  CHECK(london_offset(utc(2026, 7, 1, 12, 0, 0)) == 3600);
  CHECK(london_offset(utc(2026, 3, 29, 0, 30, 0)) == 0);
  CHECK(london_offset(utc(2026, 3, 29, 1, 0, 0)) == 3600);
  CHECK(london_offset(utc(2026, 10, 25, 0, 30, 0)) == 3600);
  CHECK(london_offset(utc(2026, 10, 25, 1, 0, 0)) == 0);

  const int64_t summer_evening = london_to_unix(2026, 7, 14, 21, 0, 0);
  CHECK(summer_evening == utc(2026, 7, 14, 20, 0, 0));
  CivilTime back = unix_to_london(summer_evening);
  CHECK(back.hour == 21 && back.day == 14 && back.dst);

  CivilTime winter = unix_to_london(utc(2026, 12, 14, 15, 0, 0));
  CHECK(winter.hour == 15 && winter.wday == 1 && !winter.dst);
  CHECK(london_to_unix(2026, 12, 14, 21, 0, 0) == utc(2026, 12, 14, 21, 0, 0));

  const int64_t day = utc(2026, 12, 14, 15, 0, 0);
  CHECK(freshness_of(reading(82, utc(2026, 12, 14, 14, 0, 0)), day) == Freshness::Fresh);
  CHECK(freshness_of(reading(82, utc(2026, 12, 14, 13, 30, 0)), day) == Freshness::Fresh);
  CHECK(freshness_of(reading(82, utc(2026, 12, 14, 13, 29, 59)), day) == Freshness::Stale);

  const int64_t at_0930 = london_to_unix(2026, 12, 15, 9, 30, 0);
  const int64_t at_0929 = london_to_unix(2026, 12, 15, 9, 29, 59);
  const int64_t prev_21 = london_to_unix(2026, 12, 14, 21, 0, 0);
  const int64_t morning_ok = london_to_unix(2026, 12, 15, 9, 5, 0);
  CHECK(freshness_of(reading(40, prev_21), at_0929) == Freshness::Fresh);
  CHECK(freshness_of(reading(40, prev_21), at_0930) == Freshness::Stale);
  CHECK(freshness_of(reading(40, morning_ok), at_0930) == Freshness::Fresh);

  const int64_t at_2159 = london_to_unix(2026, 12, 14, 21, 59, 59);
  const int64_t at_2200 = london_to_unix(2026, 12, 14, 22, 0, 0);
  const int64_t at_2300 = london_to_unix(2026, 12, 14, 23, 0, 0);
  const int64_t pub_21 = london_to_unix(2026, 12, 14, 21, 0, 0);
  const int64_t pub_20 = london_to_unix(2026, 12, 14, 20, 0, 0);
  const int64_t pub_2040 = london_to_unix(2026, 12, 14, 20, 40, 0);
  const int64_t next_morning = london_to_unix(2026, 12, 15, 8, 0, 0);
  CHECK(freshness_of(reading(40, pub_21), at_2300) == Freshness::Fresh);
  CHECK(freshness_of(reading(40, pub_21), next_morning) == Freshness::Fresh);
  CHECK(freshness_of(reading(40, pub_20), at_2159) == Freshness::Stale);
  CHECK(freshness_of(reading(40, pub_20), at_2200) == Freshness::Stale);
  CHECK(freshness_of(reading(40, pub_20), next_morning) == Freshness::Stale);
  CHECK(freshness_of(reading(40, pub_2040), at_2300) == Freshness::Fresh);

  const int64_t july_morning = london_to_unix(2026, 7, 15, 8, 0, 0);
  const int64_t july_21 = london_to_unix(2026, 7, 14, 21, 0, 0);
  CHECK(freshness_of(reading(55, july_21), july_morning) == Freshness::Fresh);
  CHECK(freshness_of(reading(55, london_to_unix(2026, 7, 14, 19, 0, 0)), july_morning) ==
        Freshness::Stale);

  Usage blank;
  CHECK(freshness_of(blank, day) == Freshness::NoData);
  Usage zero = reading(0, utc(2026, 12, 14, 14, 50, 0));
  CHECK(freshness_of(zero, day) == Freshness::Fresh);
  Usage no_stamp = reading(10, 0);
  CHECK(freshness_of(no_stamp, day) == Freshness::Stale);
  CHECK(freshness_of(reading(10, utc(2026, 12, 14, 14, 50, 0)), 0) == Freshness::NoClock);

  int64_t parsed = 0;
  CHECK(parse_iso8601("2026-12-14T23:36:00Z", &parsed));
  CHECK(parsed == utc(2026, 12, 14, 23, 36, 0));
  CHECK(parse_iso8601("2026-12-14T23:36:00+00:00", &parsed));
  CHECK(parsed == utc(2026, 12, 14, 23, 36, 0));
  CHECK(parse_iso8601("2026-07-14T21:00:00+01:00", &parsed));
  CHECK(parsed == utc(2026, 7, 14, 20, 0, 0));

  const char* sample =
      "{\"remaining_percent\": 48.5, \"used_percent\": 51.5, "
      "\"resets_at\": \"2026-12-14T23:36:00Z\", "
      "\"updated_at\": \"2026-12-14T22:49:00Z\", \"plan\": \"Premium\", "
      "\"shared_with_other_apps\": true, \"extra_credits_usd\": 15.29}";
  Usage u;
  CHECK(parse_usage(sample, &u));
  CHECK(u.has_remaining && u.remaining_percent > 48.4 && u.remaining_percent < 48.6);
  CHECK(u.has_used && u.used_percent > 51.4 && u.used_percent < 51.6);
  CHECK(u.has_resets && u.resets_at == utc(2026, 12, 14, 23, 36, 0));
  CHECK(u.has_updated && u.updated_at == utc(2026, 12, 14, 22, 49, 0));
  CHECK(std::strcmp(u.plan, "Premium") == 0);
  CHECK(u.shared);
  CHECK(u.has_extra && u.extra_credits_usd > 15.2 && u.extra_credits_usd < 15.4);
  CHECK(parse_usage("{\"remaining_percent\": null}", &u) && !u.has_remaining);
  double shown = -1;
  CHECK(shown_used_percent(u, &shown) == false);
  Usage used_only;
  CHECK(parse_usage("{\"used_percent\": 13.4, \"plan\": \"Super\"}", &used_only));
  CHECK(!used_only.has_remaining && used_only.has_used);
  CHECK(shown_used_percent(used_only, &shown) && shown > 13.3 && shown < 13.5);
  CHECK(std::strcmp(used_only.plan, "Super") == 0);
  used_only.has_updated = true;
  used_only.updated_at = utc(2026, 12, 14, 14, 50, 0);
  CHECK(freshness_of(used_only, day) == Freshness::Fresh);
  Usage remain_only = reading(98.4, utc(2026, 12, 14, 14, 50, 0));
  CHECK(shown_used_percent(remain_only, &shown) && shown > 1.5 && shown < 1.7);

  const char* path = argc > 1 ? argv[1] : "usage.example.json";
  FILE* f = std::fopen(path, "rb");
  CHECK(f != nullptr);
  if (f) {
    std::string body;
    char buf[256];
    while (size_t n = std::fread(buf, 1, sizeof buf, f)) body.append(buf, n);
    std::fclose(f);
    Usage file;
    CHECK(parse_usage(body.c_str(), &file));
    CHECK(file.has_remaining);
    CHECK(file.shared);
    // The repo file is example data. The sample above is what locks the
    // parser to a known string.
    CHECK(file.plan[0] != 0);
  }

  char text[32];
  format_percent(82, text, sizeof text);
  CHECK(std::strcmp(text, "82") == 0);
  format_percent(48.5, text, sizeof text);
  CHECK(std::strcmp(text, "49") == 0);
  format_percent(48.4, text, sizeof text);
  CHECK(std::strcmp(text, "48") == 0);
  format_percent(19.5, text, sizeof text);
  CHECK(std::strcmp(text, "20") == 0);
  format_percent(100, text, sizeof text);
  CHECK(std::strcmp(text, "100") == 0);
  format_percent(0, text, sizeof text);
  CHECK(std::strcmp(text, "0") == 0);
  format_percent(7, text, sizeof text);
  CHECK(std::strcmp(text, "7") == 0);
  CHECK(std::strchr(text, '.') == nullptr);

  Usage countdown = reading(82, day, utc(2026, 12, 18, 0, 0, 0));
  format_reset_when(countdown, day, text, sizeof text);
  CHECK(std::strcmp(text, "RESETS FRI 00:00") == 0);
  format_reset_in(countdown, day, text, sizeof text);
  CHECK(std::strcmp(text, "3D 9H") == 0);
  countdown.resets_at = utc(2026, 12, 14, 18, 30, 0);
  format_reset_in(countdown, day, text, sizeof text);
  CHECK(std::strcmp(text, "3H 30M") == 0);
  countdown.resets_at = utc(2026, 12, 14, 15, 22, 0);
  format_reset_in(countdown, day, text, sizeof text);
  CHECK(std::strcmp(text, "22M") == 0);
  countdown.resets_at = day + 30;
  format_reset_in(countdown, day, text, sizeof text);
  CHECK(std::strcmp(text, "<1M") == 0);
  countdown.resets_at = day;
  format_reset_in(countdown, day, text, sizeof text);
  CHECK(std::strcmp(text, "NOW") == 0);
  countdown.has_resets = false;
  format_reset_in(countdown, day, text, sizeof text);
  CHECK(text[0] == 0);
  format_reset_in(countdown, 0, text, sizeof text);
  CHECK(text[0] == 0);

  Usage upd = reading(40, prev_21);
  format_updated(upd, next_morning, text, sizeof text);
  CHECK(std::strcmp(text, "UPDATED MON 21:00") == 0);
  format_updated(reading(40, utc(2026, 12, 14, 14, 40, 0)), day, text, sizeof text);
  CHECK(std::strcmp(text, "UPDATED 14:40") == 0);

  RemoteConfig cfg = default_remote();
  const char* settings_json =
      "{\"grey_at\": 55, \"orange_at\": 75, \"color_grey\": \"#112233\", "
      "\"color_accent\": \"#abcdef\", \"poll_minutes\": 30, "
      "\"day_stale_minutes\": 120, \"night_margin_minutes\": 20, "
      "\"day_start\": \"10:00\", \"day_end\": \"21:30\", \"last_publish\": \"21:00\", "
      "\"color_orange\": \"nope\", \"grey_at_ignored\": 1}";
  CHECK(parse_remote_config(settings_json, &cfg));
  CHECK(cfg.grey_at == 55);
  CHECK(cfg.orange_at == 75);
  CHECK(cfg.band_grey.r == 0x11 && cfg.band_grey.g == 0x22 && cfg.band_grey.b == 0x33);
  CHECK(cfg.accent.r == 0xab && cfg.accent.g == 0xcd && cfg.accent.b == 0xef);
  CHECK(cfg.band_orange.r == 184 && cfg.band_orange.g == 116);
  CHECK(cfg.poll_minutes == 30);
  CHECK(cfg.schedule.day_max_age_sec == 120 * 60);
  CHECK(cfg.schedule.night_margin_sec == 20 * 60);
  CHECK(cfg.schedule.day_start_sec == 10 * 3600);
  CHECK(cfg.schedule.day_end_sec == 21 * 3600 + 30 * 60);

  cfg = default_remote();
  CHECK(cfg.grey_at == 60 && cfg.orange_at == 80);
  CHECK(parse_remote_config("{\"grey_at\": 80, \"orange_at\": 40, \"poll_minutes\": 1}", &cfg));
  CHECK(cfg.grey_at == 60);
  CHECK(cfg.orange_at == 80);
  CHECK(cfg.poll_minutes == 20);
  CHECK(!parse_remote_config("[]", &cfg));
  CHECK(!parse_remote_config("not json", &cfg));

  FILE* settings_file = std::fopen("firmware/device-settings.json", "rb");
  CHECK(settings_file != nullptr);
  if (settings_file) {
    std::string body;
    char buf[256];
    while (size_t n = std::fread(buf, 1, sizeof buf, settings_file)) body.append(buf, n);
    std::fclose(settings_file);
    RemoteConfig file_cfg = default_remote();
    CHECK(parse_remote_config(body.c_str(), &file_cfg));
    CHECK(file_cfg.grey_at == 60);
    CHECK(file_cfg.orange_at == 80);
    CHECK(file_cfg.poll_minutes == 20);
    CHECK(file_cfg.schedule.day_max_age_sec == 90 * 60);
    CHECK(file_cfg.night_mode);
    CHECK(file_cfg.night_start_sec == 23 * 3600);
    CHECK(file_cfg.night_end_sec == 7 * 3600);
    CHECK(file_cfg.night_brightness == 0);
    CHECK(file_cfg.day_brightness == 255);
  }

  cfg = default_remote();
  CHECK(parse_remote_config(
      "{\"night_mode\": false, \"night_start\": \"22:15\", \"night_end\": \"06:45\", "
      "\"night_brightness\": 12, \"day_brightness\": 180}",
      &cfg));
  CHECK(!cfg.night_mode);
  CHECK(cfg.night_start_sec == 22 * 3600 + 15 * 60);
  CHECK(cfg.night_end_sec == 6 * 3600 + 45 * 60);
  CHECK(cfg.night_brightness == 12);
  CHECK(cfg.day_brightness == 180);
  cfg = default_remote();
  CHECK(parse_remote_config(
      "{\"night_start\": \"25:00\", \"night_end\": \"23:99\", \"night_brightness\": 300, "
      "\"day_brightness\": 0, \"night_mode\": \"yes\"}",
      &cfg));
  CHECK(cfg.night_mode);
  CHECK(cfg.night_start_sec == 23 * 3600);
  CHECK(cfg.night_end_sec == 7 * 3600);
  CHECK(cfg.night_brightness == 0);
  CHECK(cfg.day_brightness == 255);

  CHECK(compare_versions("1.0.0", "1.0.1") == -1);
  CHECK(compare_versions("1.0.1", "1.0.0") == 1);
  CHECK(compare_versions("1.2.0", "1.10.0") == -1);
  CHECK(compare_versions("2.0.0", "1.9.9") == 1);
  CHECK(compare_versions("v1.0.0", "1.0.0") == 0);
  CHECK(compare_versions("1.0", "1.0.0") == -2);
  CHECK(compare_versions("1.0.0", "1.0.0-beta") == -2);

  const char* manifest =
      "{\"version\":\"1.4.2\",\"esp8266\":{\"sha256\":"
      "\"0123456789abcdef0123456789ABCDEF0123456789abcdef0123456789abcdef\",\"size\":540000},"
      "\"esp32\":{\"sha256\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\","
      "\"size\":1100000}}";
  UpdateOffer offer;
  CHECK(parse_update_manifest(manifest, "esp8266", &offer));
  CHECK(offer.ok);
  CHECK(std::strcmp(offer.version, "1.4.2") == 0);
  CHECK(offer.size == 540000);
  CHECK(offer.sha256[0] == '0' && offer.sha256[32] == '0');
  CHECK(parse_update_manifest(manifest, "esp32", &offer));
  CHECK(offer.size == 1100000);
  CHECK(!parse_update_manifest(manifest, "esp32c2", &offer));
  CHECK(!parse_update_manifest("{\"version\":\"1.0.0\",\"esp8266\":{\"sha256\":\"zz\",\"size\":1}}",
                               "esp8266", &offer));

  const char* release =
      "{\"id\":9,\"assets\":[{\"url\":\"https://api.github.com/repos/a/b/releases/assets/11\","
      "\"id\":11,\"node_id\":\"RA_x\",\"name\":\"manifest.json\",\"size\":80},"
      "{\"id\":22,\"name\":\"firmware-esp8266.bin\",\"size\":500}]}";
  long asset = 0;
  CHECK(find_release_asset(release, "manifest.json", &asset) && asset == 11);
  CHECK(find_release_asset(release, "firmware-esp8266.bin", &asset) && asset == 22);
  CHECK(!find_release_asset(release, "missing.bin", &asset));

  Sha256 sha;
  const uint8_t abc[] = {'a', 'b', 'c'};
  sha.update(abc, 3);
  uint8_t dig[32];
  sha.final(dig);
  char hex[65];
  sha256_hex(dig, hex);
  CHECK(std::strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);

  LogBuf<32> ring;
  ring.append("START", 5);
  ring.append("0123456789", 10);
  ring.append("0123456789", 10);
  ring.append("0123456789", 10);
  ring.append("0123456789", 10);
  ring.append("END", 3);
  CHECK(ring.size() == 32);
  char copied[256];
  CHECK(ring.copy(copied, sizeof copied) == 32);
  CHECK(std::strstr(copied, "START") == nullptr);
  CHECK(std::strcmp(copied + 29, "END") == 0);
  LogBuf<64> order;
  order.append("one\n", 4);
  order.append("two\n", 4);
  order.append("three\n", 6);
  CHECK(order.copy(copied, sizeof copied) == 14);
  CHECK(std::strcmp(copied, "one\ntwo\nthree\n") == 0);

  const char* token = "ghp_EXAMPLETOKEN1234";
  const char* wifi_password = "home-wifi-secret";
  const char* weather_key = "weatherkey_EXAMPLE_99";
  LogBuf<256> secret;
  secret.add_secret(token);
  secret.add_secret(wifi_password);
  secret.add_secret(weather_key);
  secret.add_secret("ab");
  const char* line =
      "auth Bearer ghp_EXAMPLETOKEN1234 ok\n"
      "psk home-wifi-secret key weatherkey_EXAMPLE_99\n"
      "usage used 13%\n";
  secret.append(line, std::strlen(line));
  CHECK(secret.copy(copied, sizeof copied) > 0);
  CHECK(std::strstr(copied, token) == nullptr);
  CHECK(std::strstr(copied, wifi_password) == nullptr);
  CHECK(std::strstr(copied, weather_key) == nullptr);
  CHECK(std::strstr(copied, "***") != nullptr);
  CHECK(std::strstr(copied, "usage used 13%") != nullptr);
  CHECK(std::strstr(copied, "auth Bearer *** ok\n") != nullptr);

  const NightChoice def = night_from_remote(default_remote());
  CHECK(def.enabled);
  CHECK(def.start_sec == 23 * 3600);
  CHECK(def.end_sec == 7 * 3600);
  CHECK(def.night_brightness == 0);
  CHECK(def.day_brightness == 255);
  CHECK(!night_in_window(22 * 3600 + 59 * 60, def));
  CHECK(night_in_window(23 * 3600, def));
  CHECK(night_in_window(0, def));
  CHECK(night_in_window(6 * 3600 + 59 * 60, def));
  CHECK(!night_in_window(7 * 3600, def));
  NightChoice dayw = def;
  dayw.start_sec = 9 * 3600;
  dayw.end_sec = 17 * 3600;
  CHECK(!night_in_window(8 * 3600 + 59 * 60, dayw));
  CHECK(night_in_window(9 * 3600, dayw));
  CHECK(!night_in_window(17 * 3600, dayw));
  NightChoice empty = def;
  empty.start_sec = 7 * 3600;
  empty.end_sec = 7 * 3600;
  CHECK(!night_in_window(7 * 3600, empty));
  CHECK(!night_in_window(0, empty));
  NightChoice off = def;
  off.enabled = false;
  CHECK(!night_in_window(23 * 3600, off));

  CHECK(!night_scheduled(0, def));
  CHECK(!night_scheduled(1699999999LL, def));
  CHECK(!night_scheduled(utc(2026, 12, 14, 22, 59, 59), def));
  CHECK(night_scheduled(utc(2026, 12, 14, 23, 0, 0), def));
  CHECK(night_scheduled(utc(2026, 12, 15, 0, 30, 0), def));
  CHECK(night_scheduled(utc(2026, 12, 15, 6, 59, 59), def));
  CHECK(!night_scheduled(utc(2026, 12, 15, 7, 0, 0), def));
  CHECK(night_scheduled(utc(2026, 3, 29, 0, 30, 0), def));
  CHECK(night_scheduled(utc(2026, 3, 29, 1, 0, 0), def));
  CHECK(!night_scheduled(utc(2026, 3, 29, 6, 0, 0), def));
  CHECK(night_scheduled(utc(2026, 10, 25, 0, 30, 0), def));
  CHECK(night_scheduled(utc(2026, 10, 25, 1, 0, 0), def));
  CHECK(!night_scheduled(utc(2026, 7, 14, 21, 30, 0), def));
  CHECK(night_scheduled(utc(2026, 7, 14, 22, 0, 0), def));
  CHECK(night_scheduled(utc(2026, 7, 15, 5, 59, 0), def));
  CHECK(!night_scheduled(utc(2026, 7, 15, 6, 0, 0), def));
  CHECK(!night_scheduled(utc(2026, 12, 14, 23, 30, 0), off));

  RemoteConfig remote = default_remote();
  remote.night_start_sec = 22 * 3600;
  remote.night_brightness = 40;
  NightLocal none;
  NightChoice resolved = night_resolve(remote, none);
  CHECK(resolved.start_sec == 22 * 3600);
  CHECK(resolved.night_brightness == 40);
  NightLocal local;
  local.present = true;
  local.choice = def;
  resolved = night_resolve(remote, local);
  CHECK(resolved.start_sec == 23 * 3600);
  CHECK(resolved.night_brightness == 0);
  CHECK(resolved.day_brightness == 255);

  NightChoice choice;
  choice.night_brightness = 7;
  CHECK(!night_parse_local("enabled=1\nstart=25:00\nend=07:00\nnight=0\nday=255\n", &choice));
  CHECK(choice.night_brightness == 7);
  CHECK(!night_parse_local("enabled=1\nstart=23:00\nend=07:00\nnight=300\nday=255\n", &choice));
  CHECK(!night_parse_local("enabled=1\nstart=23:00\nend=07:00\nnight=0\nday=0\n", &choice));
  CHECK(!night_parse_local("enabled=1\nstart=23:99\nend=07:00\nnight=0\nday=255\n", &choice));
  CHECK(!night_parse_local("enabled=1\nstart=abc\nend=07:00\nnight=0\nday=255\n", &choice));
  CHECK(night_parse_local("enabled=0\nstart=23:00\nend=07:00\nnight=12\nday=200\n", &choice));
  CHECK(!choice.enabled);
  CHECK(choice.night_brightness == 12);
  CHECK(choice.day_brightness == 200);
  char err[40];
  choice.night_brightness = 7;
  CHECK(!night_parse_form(true, "24:00", "07:00", "off", "0", "255", &choice, err, sizeof err));
  CHECK(choice.night_brightness == 7);
  CHECK(!night_parse_form(true, "23:00", "07:00", "dim", "0", "255", &choice, err, sizeof err));
  CHECK(!night_parse_form(true, "23:00", "07:00", "dim", "999", "255", &choice, err, sizeof err));
  CHECK(!night_parse_form(true, "23:00", "07:00", "dim", "16", "0", &choice, err, sizeof err));
  CHECK(night_parse_form(true, "23:00", "07:00", "off", "40", "128", &choice, err, sizeof err));
  CHECK(choice.night_brightness == 0);
  CHECK(choice.day_brightness == 128);
  CHECK(night_parse_form(false, "23:00", "07:00", "dim", "16", "255", &choice, err, sizeof err));
  CHECK(!choice.enabled);
  CHECK(choice.night_brightness == 16);

  // GitHub access: owner and repo are required, the token is optional.
  CHECK(!github_repo_configured("", ""));
  CHECK(!github_repo_configured("example-owner", ""));
  CHECK(!github_repo_configured("", "example-repo"));
  CHECK(!github_repo_configured(nullptr, "example-repo"));
  CHECK(github_repo_configured("example-owner", "example-repo"));
  CHECK(!github_use_auth(""));
  CHECK(!github_use_auth(nullptr));
  CHECK(github_use_auth("ghp_EXAMPLETOKEN1234"));
  char auth[64];
  // Public repo, blank token: no Authorization header at all.
  CHECK(github_auth_header("", auth, sizeof auth));
  CHECK(std::strcmp(auth, "") == 0);
  CHECK(github_auth_header(nullptr, auth, sizeof auth));
  CHECK(std::strcmp(auth, "") == 0);
  // Private repo, token set: Bearer header.
  CHECK(github_auth_header("ghp_EXAMPLETOKEN1234", auth, sizeof auth));
  CHECK(std::strcmp(auth, "Authorization: Bearer ghp_EXAMPLETOKEN1234\r\n") == 0);
  // Too small a buffer fails closed and writes nothing.
  char tiny[8] = {'x', 0};
  CHECK(!github_auth_header("ghp_EXAMPLETOKEN1234", tiny, sizeof tiny));
  CHECK(tiny[0] == 0);

  if (g_failed) {
    std::fprintf(stderr, "%d failed\n", g_failed);
    return 1;
  }
  std::printf("logic ok\n");
  return 0;
}
