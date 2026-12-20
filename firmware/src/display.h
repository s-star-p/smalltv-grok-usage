#pragma once

#include "logic/canvas.h"

void display_begin();
Canvas& display();

// 0 drives the backlight pin fully off and sleeps the panel.
// 1–254 is PWM on that pin. 255 is full DC on.
// Returns the level actually applied. A board with no backlight pin stays at 255.
int display_brightness(int brightness);
