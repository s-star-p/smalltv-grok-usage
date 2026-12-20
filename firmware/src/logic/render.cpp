#include "render.h"

#include "font.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

constexpr Rgb kBg{14, 16, 22};
constexpr Rgb kText{232, 230, 224};
constexpr Rgb kMuted{146, 152, 164};
constexpr Rgb kTrack{40, 46, 58};
constexpr Rgb kNoDataBorder{88, 98, 118};
// Cool slate, so a stale frame is not the same colour as the orange band.
constexpr Rgb kStale{118, 158, 178};

constexpr int kRingCx = 120;
constexpr int kRingCy = 104;
constexpr int kRingRadius = 66;
constexpr float kRingThick = 11.f;
// Ring ink ends at y = 170. UPDATED starts at y = 217. The 20 px bold
// countdown is 15 px tall, so y = 186 leaves 15 empty rows above it and
// 16 below.
constexpr int kCountY = 186;

Rgb blend(Rgb a, Rgb b, float t) {
  if (t < 0) t = 0;
  if (t > 1) t = 1;
  auto ch = [t](uint8_t from, uint8_t to) {
    return static_cast<uint8_t>(from + (static_cast<float>(to) - from) * t + 0.5f);
  };
  return Rgb{ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b)};
}

void stroke_rect(Canvas& c, int x, int y, int w, int h, int t, Rgb color) {
  c.fill_rect(x, y, w, t, color);
  c.fill_rect(x, y + h - t, w, t, color);
  c.fill_rect(x, y, t, h, color);
  c.fill_rect(x + w - t, y, t, h, color);
}

void draw_ring(Canvas& c, int cx, int cy, float radius, float thick, float frac, Rgb fg) {
  if (frac < 0) frac = 0;
  if (frac > 1) frac = 1;
  const int r = static_cast<int>(std::ceil(radius)) + 2;
  const float inner = radius - thick;
  const float sweep = frac * 6.2831853f;
  Rgb row[Canvas::kWidth];
  for (int y = cy - r; y <= cy + r; ++y) {
    if (y < 0 || y >= Canvas::kHeight) continue;
    int x0 = cx - r;
    int n = 0;
    for (int x = cx - r; x <= cx + r; ++x, ++n) {
      if (x < 0 || x >= Canvas::kWidth) {
        row[n] = kBg;
        continue;
      }
      const float dx = (static_cast<float>(x) + 0.5f) - static_cast<float>(cx);
      const float dy = (static_cast<float>(y) + 0.5f) - static_cast<float>(cy);
      const float dist = std::sqrt(dx * dx + dy * dy);
      float outer_a = radius - dist + 0.8f;
      float inner_a = dist - inner + 0.8f;
      if (outer_a < 0) outer_a = 0;
      if (outer_a > 1) outer_a = 1;
      if (inner_a < 0) inner_a = 0;
      if (inner_a > 1) inner_a = 1;
      const float a = outer_a < inner_a ? outer_a : inner_a;
      Rgb tone = kTrack;
      if (frac > 0.001f) {
        float ang = std::atan2(dy, dx) + 1.5707963f;
        if (ang < 0) ang += 6.2831853f;
        if (frac >= 0.999f || ang <= sweep) tone = fg;
      }
      row[n] = a <= 0 ? kBg : blend(kBg, tone, a);
    }
    if (x0 < 0) {
      const int skip = -x0;
      c.span(0, y, row + skip, n - skip);
    } else {
      c.span(x0, y, row, n);
    }
  }
}

void draw_text_centered(Canvas& c, int cx, int y, Face face, const char* text, Rgb color) {
  const int w = text_width(face, text);
  draw_text(c, cx - w / 2, y, face, text, color);
}

void draw_text_right(Canvas& c, int right, int y, Face face, const char* text, Rgb color) {
  const int w = text_width(face, text);
  draw_text(c, right - w, y, face, text, color);
}

void draw_footer_line(Canvas& c, int y, Face face, const char* text, Rgb color) {
  draw_text_centered(c, Canvas::kWidth / 2, y, face, text, color);
}

// Digits share one tabular face, so every figure has the same height and
// baseline. The percent sign uses the same family, sits on that baseline,
// and the pair is centred in the ring.
void draw_hero(Canvas& c, int cx, int cy, const char* number, Rgb color) {
  const int gap = 3;
  const int num_w = text_width(Face::Hero, number);
  const int pct_w = text_width(Face::Pct, "%");
  const int total = num_w + gap + pct_w;
  const int num_h = text_height(Face::Hero);
  const int x = cx - total / 2;
  const int y = cy - num_h / 2;
  draw_text(c, x, y, Face::Hero, number, color);
  const int pct_y = y + text_ascent(Face::Hero) - text_ascent(Face::Pct);
  draw_text(c, x + num_w + gap, pct_y, Face::Pct, "%", color);
}

}  // namespace

Rgb level_color(double used, const RemoteConfig& style) {
  int whole = 0;
  if (std::isfinite(used)) whole = static_cast<int>(std::round(used));
  if (whole < 0) whole = 0;
  if (whole > 100) whole = 100;
  if (whole <= style.grey_at) return style.band_grey;
  if (whole <= style.orange_at) return style.band_orange;
  return style.band_red;
}

constexpr int kHeaderY = 12;
constexpr int kHeaderLeft = 18;
constexpr int kHeaderRight = 214;
constexpr int kPlanX = 118;
constexpr int kPlanW = 108;
constexpr int kPlanH = 16;

void plan_text(const Usage& usage, char* out, size_t n) {
  if (!out || n == 0) return;
  out[0] = 0;
  size_t j = 0;
  for (int i = 0; usage.plan[i] && j + 1 < n && j < 12; ++i) {
    unsigned char ch = static_cast<unsigned char>(usage.plan[i]);
    if (ch >= 'a' && ch <= 'z') ch = static_cast<unsigned char>(ch - 'a' + 'A');
    if (ch < 32 || ch > 126) continue;
    out[j++] = static_cast<char>(ch);
    out[j] = 0;
  }
}

void draw_header(Canvas& c, const View& view) {
  draw_text(c, kHeaderLeft, kHeaderY, Face::Ui, "GROK BOT", kText);
  char plan[16];
  plan_text(view.usage, plan, sizeof plan);
  if (plan[0]) draw_text_right(c, kHeaderRight, kHeaderY, Face::Ui, plan, view.style.accent);
}

void draw_plan_slot(Canvas& c, const View& view) {
  c.fill_rect(kPlanX, kHeaderY - 2, kPlanW, kPlanH, kBg);
  char plan[16];
  plan_text(view.usage, plan, sizeof plan);
  if (plan[0]) draw_text_right(c, kHeaderRight, kHeaderY, Face::Ui, plan, view.style.accent);
}

bool meter_value(const View& view, int* shown, Rgb* color) {
  double used = 0;
  if (view.fresh == Freshness::NoData || !shown_used_percent(view.usage, &used)) return false;
  int whole = static_cast<int>(std::round(used));
  if (whole < 0) whole = 0;
  if (whole > 100) whole = 100;
  *shown = whole;
  *color = level_color(used, view.style);
  return true;
}

void paint_frame(Canvas& c, const View& view) {
  Rgb color = kBg;
  if (view.fresh == Freshness::Stale) color = kStale;
  else if (view.fresh == Freshness::NoData) color = kNoDataBorder;
  stroke_rect(c, 3, 3, 234, 234, 3, color);
}

void paint_meter(Canvas& c, const View& view) {
  int shown = 0;
  Rgb meter = kTrack;
  const bool show_number = meter_value(view, &shown, &meter);
  if (!show_number) meter = kTrack;
  const float frac = show_number ? static_cast<float>(shown) / 100.f : 0.f;
  draw_ring(c, kRingCx, kRingCy, static_cast<float>(kRingRadius), kRingThick, frac,
            show_number ? meter : kTrack);

  const int caption_y = kRingCy + kRingRadius + 6;
  const int ui_h = text_height(Face::Ui);
  const int small_h = text_height(Face::Small);
  const int count_h = text_height(Face::Count);
  const int bottom_y = 226 - small_h;
  // Fresh countdown sits at kCountY. STALE / NO CLOCK keep their caption
  // and the countdown drops below it, so a partial repaint has to clear
  // both slots plus the updated line.
  const int clear_top = caption_y - 2;
  const int fresh_bottom = kCountY + count_h;
  const int caption_bottom = caption_y + ui_h + 4 + count_h;
  const int count_bottom = fresh_bottom > caption_bottom ? fresh_bottom : caption_bottom;
  const int updated_bottom = bottom_y + small_h + 4;
  const int clear_bottom = count_bottom > updated_bottom ? count_bottom : updated_bottom;
  c.fill_rect(8, clear_top, 224, clear_bottom - clear_top, kBg);

  bool caption = false;
  if (show_number) {
    char number[8];
    std::snprintf(number, sizeof number, "%d", shown);
    draw_hero(c, kRingCx, kRingCy, number, meter);
    if (view.fresh == Freshness::Stale) {
      draw_text_centered(c, 120, caption_y, Face::Ui, "STALE", kStale);
      caption = true;
    } else if (view.fresh == Freshness::NoClock) {
      draw_text_centered(c, 120, caption_y, Face::Ui, "NO CLOCK", kStale);
      caption = true;
    }
  } else {
    const int dashes_w = text_width(Face::Hero, "--");
    const int dashes_y = kRingCy - text_height(Face::Hero) / 2;
    draw_text(c, kRingCx - dashes_w / 2, dashes_y, Face::Hero, "--", kMuted);
    draw_text_centered(c, 120, caption_y, Face::Ui, "NO DATA", kText);
    caption = true;
  }

  char remain[20];
  char updated[28];
  format_reset_in(view.usage, view.now_unix, remain, sizeof remain);
  format_updated(view.usage, view.now_unix, updated, sizeof updated);
  if (show_number && remain[0]) {
    // Below STALE / NO CLOCK the countdown moves down so the two lines
    // do not share a row. A fresh screen has no caption.
    const int y = caption ? caption_y + ui_h + 4 : kCountY;
    draw_footer_line(c, y, Face::Count, remain, kText);
  }
  if (view.detail[0]) {
    draw_footer_line(c, bottom_y, Face::Small, view.detail, kStale);
  } else {
    draw_footer_line(c, bottom_y, Face::Small, updated, kMuted);
  }
}

void render_view(Canvas& canvas, const View& view, Paint paint) {
  if (paint == Paint::Full) canvas.fill(kBg);
  paint_frame(canvas, view);
  if (paint == Paint::Full) draw_header(canvas, view);
  else draw_plan_slot(canvas, view);
  paint_meter(canvas, view);
}

void render_notice(Canvas& canvas, const char* title, const char* line2, const char* line3,
                   const char* line4) {
  canvas.fill(kBg);
  draw_text_centered(canvas, 120, 48, Face::Ui, title ? title : "", kText);
  draw_text_centered(canvas, 120, 80, Face::Ui, line2 ? line2 : "", kMuted);
  draw_text_centered(canvas, 120, 104, Face::Ui, line3 ? line3 : "", kText);
  draw_text_centered(canvas, 120, 128, Face::Ui, line4 ? line4 : "", kStale);
}
