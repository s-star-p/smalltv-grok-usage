#pragma once

#include "logic/night.h"

// What the local page shows. Filled from the main loop, not from the HTTP handler.
struct NightView {
  bool active = false;
  bool clock_ok = false;
  int hour = 0;
  int min = 0;
  int applied = 255;
  bool local_override = false;
  bool serial_override = false;
};

void night_boot();
bool night_save(const NightChoice& choice);
void night_clear_local();
const NightLocal& night_local_state();
void night_note(const NightChoice& effective, const NightView& view);
const NightChoice& night_shown();
const NightView& night_view();
