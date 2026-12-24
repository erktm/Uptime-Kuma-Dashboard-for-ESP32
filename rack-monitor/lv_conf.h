// LVGL 9.6: only what differs from the defaults
#ifndef LV_CONF_H
#define LV_CONF_H
#define LV_COLOR_DEPTH 16
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CUSTOM  // see lvgl_psram.c
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB
#define LV_USE_TINY_TTF 1                      // render TTF at runtime so that service names can contain umlauts and accents
#define LV_TINY_TTF_CACHE_GLYPH_CNT 256
#define LV_BUILD_EXAMPLES 0
#define LV_BUILD_DEMOS 0
#endif
