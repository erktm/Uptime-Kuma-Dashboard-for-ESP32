// LVGL 9.6: nur Abweichungen von den Vorgaben
#ifndef LV_CONF_H
#define LV_CONF_H
#define LV_COLOR_DEPTH 16
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CUSTOM  // siehe lv_speicher.c
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB
#define LV_USE_TINY_TTF 1                      // TTF zur Laufzeit, damit Umlaute in Dienstnamen gehen
#define LV_TINY_TTF_CACHE_GLYPH_CNT 256
#define LV_BUILD_EXAMPLES 0
#define LV_BUILD_DEMOS 0
#endif
