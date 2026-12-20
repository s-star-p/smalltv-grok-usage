#pragma once

#include "canvas.h"

#include <cstring>
#include <vector>

class BitmapCanvas : public Canvas {
 public:
  BitmapCanvas() : rgb_(static_cast<size_t>(kWidth * kHeight * 3), 0) {}

  void fill(Rgb color) override {
    for (int i = 0; i < kWidth * kHeight; ++i) put(i, color);
  }

  void fill_rect(int x, int y, int w, int h, Rgb color) override {
    if (w <= 0 || h <= 0) return;
    int x1 = x;
    int y1 = y;
    int x2 = x + w;
    int y2 = y + h;
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 > kWidth) x2 = kWidth;
    if (y2 > kHeight) y2 = kHeight;
    for (int yy = y1; yy < y2; ++yy) {
      for (int xx = x1; xx < x2; ++xx) put(yy * kWidth + xx, color);
    }
  }

  void span(int x, int y, const Rgb* pixels, int n) override {
    if (y < 0 || y >= kHeight || n <= 0) return;
    for (int i = 0; i < n; ++i) {
      const int xx = x + i;
      if (xx < 0 || xx >= kWidth) continue;
      put(y * kWidth + xx, pixels[i]);
    }
  }

  const uint8_t* rgb() const { return rgb_.data(); }
  Rgb at(int x, int y) const {
    const uint8_t* p = rgb_.data() + (y * kWidth + x) * 3;
    return Rgb{p[0], p[1], p[2]};
  }

 private:
  void put(int index, Rgb color) {
    uint8_t* p = rgb_.data() + index * 3;
    p[0] = color.r;
    p[1] = color.g;
    p[2] = color.b;
  }
  std::vector<uint8_t> rgb_;
};
