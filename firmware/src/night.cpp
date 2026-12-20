#include "night.h"

#include "settings.h"

#include <cstdio>

namespace {

NightLocal g_local;
NightChoice g_shown = night_from_remote(RemoteConfig{});
NightView g_view;

}  // namespace

void night_boot() {
  g_local = NightLocal{};
  char buf[160];
  NightChoice choice;
  if (load_night_file(buf, sizeof buf) && night_parse_local(buf, &choice)) {
    g_local.present = true;
    g_local.choice = choice;
  }
}

bool night_save(const NightChoice& choice) {
  char start[8];
  char end[8];
  char buf[96];
  night_format_hhmm(choice.start_sec, start, sizeof start);
  night_format_hhmm(choice.end_sec, end, sizeof end);
  std::snprintf(buf, sizeof buf, "enabled=%d\nstart=%s\nend=%s\nnight=%d\nday=%d\n",
                choice.enabled ? 1 : 0, start, end, choice.night_brightness, choice.day_brightness);
  if (!save_night_file(buf)) return false;
  g_local.present = true;
  g_local.choice = choice;
  return true;
}

void night_clear_local() {
  clear_night_file();
  g_local = NightLocal{};
}

const NightLocal& night_local_state() { return g_local; }

void night_note(const NightChoice& effective, const NightView& view) {
  g_shown = effective;
  g_view = view;
}

const NightChoice& night_shown() { return g_shown; }
const NightView& night_view() { return g_view; }
