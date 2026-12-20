#pragma once

#include "canvas.h"

// Roboto, rasterised with anti-aliasing. Hero, percent and countdown
// figures are tabular: every digit has the same advance, height and baseline.
// Count is Roboto Bold at 20 px, used for the reset countdown.
enum class Face : uint8_t { Hero = 0, Pct = 1, Ui = 2, Small = 3, Count = 4 };

int text_width(Face face, const char* text);
int text_height(Face face);
int text_ascent(Face face);

// y is the top of the face's em box. Returns the x position after the text.
int draw_text(Canvas& canvas, int x, int y, Face face, const char* text, Rgb color);
