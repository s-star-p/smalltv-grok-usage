#pragma once

#include <cstdint>

struct Rgb {
  uint8_t r;
  uint8_t g;
  uint8_t b;
  constexpr Rgb(uint8_t r_ = 0, uint8_t g_ = 0, uint8_t b_ = 0) : r(r_), g(g_), b(b_) {}
};

inline bool operator==(const Rgb& a, const Rgb& b) {
  return a.r == b.r && a.g == b.g && a.b == b.b;
}

inline bool operator!=(const Rgb& a, const Rgb& b) { return !(a == b); }

// 240x240 drawing surface. The device pushes pixels to the panel; the host
// stores them and writes a PNG. Both use the same renderer.
class Canvas {
 public:
  static constexpr int kWidth = 240;
  static constexpr int kHeight = 240;

  virtual ~Canvas() = default;
  virtual void fill(Rgb color) = 0;
  virtual void fill_rect(int x, int y, int w, int h, Rgb color) = 0;
  virtual void span(int x, int y, const Rgb* pixels, int n) = 0;
};
