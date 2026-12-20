#include "bitmap.h"
#include "font.h"
#include "png.h"
#include "render.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace {

int g_failed = 0;

void expect(bool ok, const char* what) {
  if (ok) return;
  std::fprintf(stderr, "preview check failed: %s\n", what);
  ++g_failed;
}

int64_t utc(int y, int m, int d, int h, int mi, int s) {
  return civil_to_unix(y, m, d, h, mi, s);
}

Usage make_usage(double used, int64_t updated, int64_t resets, const char* plan, bool shared,
                 double extra) {
  Usage u;
  u.has_used = true;
  u.used_percent = used;
  u.has_remaining = true;
  u.remaining_percent = 100.0 - used;
  u.has_updated = true;
  u.updated_at = updated;
  u.has_resets = true;
  u.resets_at = resets;
  std::snprintf(u.plan, sizeof u.plan, "%s", plan);
  u.shared = shared;
  if (extra > 0) {
    u.has_extra = true;
    u.extra_credits_usd = extra;
  }
  return u;
}

View make_view(const Usage& usage, int64_t now) {
  View v;
  v.usage = usage;
  v.now_unix = now;
  v.fresh = freshness_of(usage, now);
  return v;
}

bool save(const BitmapCanvas& canvas, const std::string& path) {
  return write_png(path.c_str(), canvas.rgb(), Canvas::kWidth, Canvas::kHeight);
}

bool near(Rgb c, Rgb want, int tol) {
  auto d = [](int a, int b) { return a > b ? a - b : b - a; };
  return d(c.r, want.r) <= tol && d(c.g, want.g) <= tol && d(c.b, want.b) <= tol;
}

// Ink in the footer column, clear of the side frame. A row counts when any
// pixel is visibly off the panel background.
bool row_ink(const BitmapCanvas& canvas, int y, const Rgb& bg) {
  for (int x = 24; x < 216; ++x) {
    if (!near(canvas.at(x, y), bg, 12)) return true;
  }
  return false;
}

// Inclusive ink bands inside [y0, y1).
int ink_bands(const BitmapCanvas& canvas, int y0, int y1, const Rgb& bg, int* out_y0, int* out_y1,
              int cap) {
  int n = 0;
  int y = y0;
  while (y < y1 && n < cap) {
    while (y < y1 && !row_ink(canvas, y, bg)) ++y;
    if (y >= y1) break;
    const int start = y;
    while (y < y1 && row_ink(canvas, y, bg)) ++y;
    out_y0[n] = start;
    out_y1[n] = y - 1;
    ++n;
  }
  return n;
}

}  // namespace

int main(int argc, char** argv) {
  const char* dir = argc > 1 ? argv[1] : "firmware/previews";
  const int64_t now = utc(2026, 12, 14, 15, 0, 0);
  const int64_t fresh_at = utc(2026, 12, 14, 14, 40, 0);

  struct Shot {
    const char* name;
    View view;
  };

  Usage u82 = make_usage(82, fresh_at, utc(2026, 12, 18, 0, 0, 0), "Super", true, 15.29);
  Usage u30 = make_usage(30, utc(2026, 12, 14, 14, 50, 0), utc(2026, 12, 14, 18, 30, 0), "Super",
                         false, 0);
  Usage u07 = make_usage(7, utc(2026, 12, 14, 14, 55, 0), utc(2026, 12, 14, 15, 22, 0), "Super",
                         false, 0);
  Usage ustale =
      make_usage(48.5, utc(2026, 12, 14, 12, 0, 0), utc(2026, 12, 14, 23, 36, 0), "Super", true,
                 15.29);
  Usage u100 = make_usage(100, fresh_at, utc(2026, 12, 18, 0, 0, 0), "Super", false, 0);
  Usage u13 = make_usage(13, fresh_at, utc(2026, 12, 18, 0, 0, 0), "Super", true, 0);
  Usage u65 = make_usage(65, fresh_at, utc(2026, 12, 18, 0, 0, 0), "Super", true, 0);
  Usage u90 = make_usage(90, fresh_at, utc(2026, 12, 18, 0, 0, 0), "Super", true, 0);
  Usage overnight_u =
      make_usage(40, london_to_unix(2026, 12, 14, 21, 0, 0), utc(2026, 12, 18, 0, 0, 0), "Super",
                 true, 0);
  const int64_t morning = london_to_unix(2026, 12, 15, 8, 0, 0);

  View none;
  none.now_unix = now;
  none.fresh = Freshness::NoData;
  std::snprintf(none.usage.plan, sizeof none.usage.plan, "Super");
  std::snprintf(none.detail, sizeof none.detail, "OFFLINE");

  const Shot shots[] = {
      {"screen_82.png", make_view(u82, now)},
      {"screen_100.png", make_view(u100, now)},
      {"screen_30.png", make_view(u30, now)},
      {"screen_07.png", make_view(u07, now)},
      {"screen_stale.png", make_view(ustale, now)},
      {"screen_no_data.png", none},
      {"screen_overnight.png", make_view(overnight_u, morning)},
      {"screen_used_13.png", make_view(u13, now)},
      {"screen_used_65.png", make_view(u65, now)},
      {"screen_used_90.png", make_view(u90, now)},
  };

  expect(freshness_of(u82, now) == Freshness::Fresh, "82 fresh");
  expect(freshness_of(u30, now) == Freshness::Fresh, "30 fresh");
  expect(freshness_of(u07, now) == Freshness::Fresh, "7 fresh");
  expect(freshness_of(ustale, now) == Freshness::Stale, "stale");
  expect(freshness_of(overnight_u, morning) == Freshness::Fresh, "overnight fresh");

  const Rgb stale_frame{118, 158, 178};
  const Rgb border{88, 98, 118};
  const Rgb bg{14, 16, 22};

  auto footer_clear = [&](const BitmapCanvas& canvas, const char* name) {
    for (int y = 228; y < 240; ++y) {
      for (int x = 8; x < 232; ++x) {
        if (!near(canvas.at(x, y), bg, 8) && !near(canvas.at(x, y), stale_frame, 8) &&
            !near(canvas.at(x, y), border, 8)) {
          std::fprintf(stderr, "%s pixel %d,%d is not margin\n", name, x, y);
          expect(false, "footer margin");
          return;
        }
      }
    }
  };

  for (const Shot& shot : shots) {
    BitmapCanvas canvas;
    render_view(canvas, shot.view);
    const std::string path = std::string(dir) + "/" + shot.name;
    if (!save(canvas, path)) {
      expect(false, path.c_str());
      continue;
    }
    std::printf("wrote %s\n", path.c_str());
    const Rgb corner = canvas.at(4, 4);
    const Rgb top = canvas.at(120, 43);
    footer_clear(canvas, shot.name);
    bool plan_ink = false;
    for (int y = 10; y < 26 && !plan_ink; ++y) {
      for (int x = 150; x < 220; ++x) {
        const Rgb px = canvas.at(x, y);
        if (px.r > 60 && px.r > px.b + 15 && px.g > px.b) plan_ink = true;
      }
    }
    expect(plan_ink, "plan name is drawn top right");
    if (std::strcmp(shot.name, "screen_stale.png") == 0) {
      expect(near(corner, stale_frame, 2), "stale border");
      expect(top.r > 150 && top.b > 150 && top.r < 210, "stale ring stays grey");
      expect(corner.b > corner.r, "stale frame is not orange");
    } else if (std::strcmp(shot.name, "screen_no_data.png") == 0) {
      expect(near(corner, border, 2), "no-data border");
      expect(top.r < 80 && top.g < 80, "no-data ring is empty");
    } else if (std::strcmp(shot.name, "screen_07.png") == 0 ||
               std::strcmp(shot.name, "screen_30.png") == 0 ||
               std::strcmp(shot.name, "screen_used_13.png") == 0 ||
               std::strcmp(shot.name, "screen_overnight.png") == 0) {
      expect(near(corner, bg, 8), "low used has no alarm frame");
      expect(top.r > 150 && top.g > 150 && top.b > 150, "0-60% used is grey");
      expect(top.g < top.r + 20, "grey band is not green");
    } else if (std::strcmp(shot.name, "screen_used_65.png") == 0) {
      expect(near(corner, bg, 8), "65 has no alarm frame");
      expect(top.r > 150 && top.r > top.g + 30 && top.g > top.b + 20, "61-80% used is orange");
    } else if (std::strcmp(shot.name, "screen_82.png") == 0 ||
               std::strcmp(shot.name, "screen_100.png") == 0 ||
               std::strcmp(shot.name, "screen_used_90.png") == 0) {
      expect(near(corner, bg, 8), "high used has no alarm frame");
      expect(top.r > 140 && top.r > top.g + 40 && top.g < 130, "81-100% used is muted red");
    }

    // Between the ring bottom (y=170) and UPDATED (y=217).
    int band_y0[4];
    int band_y1[4];
    const int bands = ink_bands(canvas, 171, 217, bg, band_y0, band_y1, 4);
    const bool fresh = std::strcmp(shot.name, "screen_stale.png") != 0 &&
                       std::strcmp(shot.name, "screen_no_data.png") != 0;
    if (fresh) {
      expect(bands == 1, "fresh screen has one countdown line");
      if (bands == 1) {
        expect(band_y0[0] == 186 && band_y1[0] == 200, "countdown is 15 px at y=186");
      }
    } else if (std::strcmp(shot.name, "screen_stale.png") == 0) {
      expect(bands == 2, "stale screen has STALE and a countdown");
      if (bands == 2) {
        expect(band_y0[0] == 176 && band_y1[0] == 186, "STALE stays under the ring");
        expect(band_y0[1] == 191 && band_y1[1] == 205, "stale countdown sits below STALE");
        expect(band_y1[0] < band_y0[1], "STALE and the countdown do not overlap");
        expect(band_y1[1] < 217, "stale countdown stays above UPDATED");
      }
    } else if (std::strcmp(shot.name, "screen_no_data.png") == 0) {
      expect(bands == 1, "no-data screen has only NO DATA above the footer");
      if (bands == 1) {
        expect(band_y0[0] == 176 && band_y1[0] == 186, "NO DATA stays under the ring");
        expect(band_y1[0] < 217, "NO DATA stays above the footer line");
      }
    }
  }

  class CountCanvas : public BitmapCanvas {
   public:
    int fills = 0;
    void fill(Rgb color) override {
      ++fills;
      BitmapCanvas::fill(color);
    }
  };
  {
    CountCanvas content;
    render_view(content, make_view(u13, now), Paint::Content);
    expect(content.fills == 0, "periodic refresh does not fill the screen");
    CountCanvas full;
    render_view(full, make_view(u13, now), Paint::Full);
    expect(full.fills == 1, "a screen switch fills once");
  }

  expect(text_height(Face::Count) == 15, "countdown face is 15 px tall");

  // A content repaint clears the whole countdown, including the taller
  // stale slot, and does not leave the previous line behind.
  {
    BitmapCanvas canvas;
    render_view(canvas, make_view(u65, now), Paint::Full);
    int y0[4], y1[4];
    expect(ink_bands(canvas, 171, 217, bg, y0, y1, 4) == 1, "65% countdown before clear");
    View cleared = make_view(u65, now);
    cleared.usage.has_resets = false;
    render_view(canvas, cleared, Paint::Content);
    expect(ink_bands(canvas, 171, 217, bg, y0, y1, 4) == 0, "clear wipes the 15 px countdown");
    expect(row_ink(canvas, 170, bg), "clear stops above the ring");
    expect(row_ink(canvas, 217, bg), "clear leaves the UPDATED line");

    render_view(canvas, make_view(ustale, now), Paint::Content);
    const int stale_bands = ink_bands(canvas, 171, 217, bg, y0, y1, 4);
    expect(stale_bands == 2, "stale repaint draws STALE and the countdown");
    if (stale_bands == 2) {
      expect(y1[0] < y0[1] && y1[1] < 217, "stale repaint does not overlap");
    }
    render_view(canvas, make_view(u65, now), Paint::Content);
    const int back = ink_bands(canvas, 171, 217, bg, y0, y1, 4);
    expect(back == 1 && y0[0] == 186 && y1[0] == 200, "fresh repaint clears the lower stale countdown");

    View soon = make_view(u65, now);
    soon.usage.resets_at = now + 30;
    render_view(canvas, soon, Paint::Content);
    const int under = ink_bands(canvas, 171, 217, bg, y0, y1, 4);
    expect(under == 1 && y0[0] == 186 && y1[0] == 200, "<1M uses the same countdown slot");
    soon.usage.resets_at = now;
    render_view(canvas, soon, Paint::Content);
    const int due = ink_bands(canvas, 171, 217, bg, y0, y1, 4);
    expect(due == 1 && y0[0] == 186 && y1[0] == 200, "NOW uses the same countdown slot");
  }

  if (g_failed) {
    std::fprintf(stderr, "%d preview checks failed\n", g_failed);
    return 1;
  }
  std::printf("previews ok\n");
  return 0;
}
