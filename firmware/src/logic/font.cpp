#include "font.h"

#include <cstdint>
#include <cstring>

#if defined(ESP8266)
#include <pgmspace.h>
#define FONT_PROGMEM PROGMEM
inline uint8_t font_byte(const uint8_t* p) { return pgm_read_byte(p); }
#else
#define FONT_PROGMEM
inline uint8_t font_byte(const uint8_t* p) { return *p; }
#endif

namespace {

#include "font_atlas.inc"

template <typename T>
T font_load(const T* p) {
#if defined(ESP8266)
  T value;
  memcpy_P(&value, p, sizeof value);
  return value;
#else
  return *p;
#endif
}

const Rgb kPaper{14, 16, 22};

const FaceRec& face_of(Face face) {
  int index = static_cast<int>(face);
  if (index < 0 || index >= kFaceCount) index = 0;
  return kFaces[index];
}

Rgb blend(Rgb fg, uint8_t alpha) {
  if (alpha == 0) return kPaper;
  if (alpha == 255) return fg;
  const int a = alpha;
  auto ch = [a](int from, int to) { return static_cast<uint8_t>(from + ((to - from) * a + 127) / 255); };
  return Rgb{ch(kPaper.r, fg.r), ch(kPaper.g, fg.g), ch(kPaper.b, fg.b)};
}

}  // namespace

int text_ascent(Face face) { return face_of(face).ascent; }

int text_height(Face face) {
  const FaceRec& rec = face_of(face);
  return rec.ascent + rec.descent;
}

int text_width(Face face, const char* text) {
  if (!text) return 0;
  int width = 0;
  const FaceRec& rec = face_of(face);
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; ++p) {
    if (*p > 127) continue;
    width += font_load(&rec.recs[*p]).adv;
  }
  return width;
}

int draw_text(Canvas& canvas, int x, int y, Face face, const char* text, Rgb color) {
  if (!text) return x;
  const FaceRec& rec = face_of(face);
  const int baseline = y + rec.ascent;
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; ++p) {
    if (*p > 127) continue;
    const GlyphRec glyph = font_load(&rec.recs[*p]);
    if (glyph.w && glyph.h) {
      const int left = x + glyph.bx;
      const int top = baseline - glyph.by;
      const uint8_t* alpha = rec.alpha + glyph.off;
      Rgb span[128];
      for (int row = 0; row < glyph.h; ++row) {
        int run_x = -1;
        int run_n = 0;
        for (int col = 0; col < glyph.w; ++col) {
          const uint8_t a = font_byte(alpha + row * glyph.w + col);
          if (a == 0) {
            if (run_n) {
              canvas.span(left + run_x, top + row, span, run_n);
              run_n = 0;
            }
            continue;
          }
          if (run_n == 0) run_x = col;
          if (run_n < 128) span[run_n++] = blend(color, a);
        }
        if (run_n) canvas.span(left + run_x, top + row, span, run_n);
      }
    }
    x += glyph.adv;
  }
  return x;
}
