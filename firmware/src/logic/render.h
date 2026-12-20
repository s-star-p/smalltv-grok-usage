#pragma once

#include "canvas.h"
#include "remote.h"
#include "usage.h"

// What the screen is showing. Built on the device and in the host previews.
struct View {
  Usage usage;
  int64_t now_unix = 0;
  Freshness fresh = Freshness::NoData;
  char detail[24] = {0};  // OFFLINE, BAD TOKEN, NO READING, TIME?
  RemoteConfig style{};
};

// Full fills the panel. Content repaints the meter, the plan name and the
// footer. Content must not call Canvas::fill.
enum class Paint : uint8_t { Full = 0, Content = 1 };

void render_view(Canvas& canvas, const View& view, Paint paint = Paint::Full);
void render_notice(Canvas& canvas, const char* title, const char* line2, const char* line3,
                   const char* line4);

// used is a used-percent. 0–grey_at grey, through orange_at orange, else red.
Rgb level_color(double used, const RemoteConfig& style);
