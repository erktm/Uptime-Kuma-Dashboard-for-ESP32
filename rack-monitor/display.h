#pragma once
// Freenove FNK0104N: ST77922 (320 x 480, QSPI) with touch in the same chip, used in landscape.
#include <stdint.h>

constexpr int SCREEN_W = 480;
constexpr int SCREEN_H = 320;

bool displayStart();
void displayRotate(bool upsideDown);
// Writes a rectangle (RGB565) at the logical position. x, y, w and h have to be
// divisible by 4, the controller requires that.
void displayDraw(int x, int y, int w, int h, const uint16_t *pixels);
void displayBrightness(int percent);

bool touchStart();
void touchRawLog(bool on);          // log the controller registers for debugging
bool touchPressed(int &x, int &y);  // logical position as in displayDraw
