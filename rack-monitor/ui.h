#pragma once
// Interface built with LVGL, 480 x 320. No hardware access, also runs in the preview.
#include "kuma.h"

void uiStart();
void uiMessage(const char *title, const char *text);  // full screen: startup and setup
void uiUpdate(const Snapshot &snapshot);
void uiClock(time_t now);  // every second, also turns the pages
void uiTap(int x, int y);  // a tile opens the history, otherwise back or next page
int uiOpenService();       // id of the service in the history, -1 = home screen
bool uiAlert();            // true if something needs attention
