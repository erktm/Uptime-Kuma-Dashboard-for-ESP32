// Memory for LVGL: in PSRAM (8 MB) on the ESP32. This keeps the internal memory free
// for WiFi and TLS, otherwise the font caches take about 30 KB of it.
#include <lvgl.h>
#include <stdlib.h>

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#define CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
void *lv_malloc_core(size_t n) { return heap_caps_malloc(n, CAPS); }
void *lv_realloc_core(void *p, size_t n) { return heap_caps_realloc(p, n, CAPS); }
#else
void *lv_malloc_core(size_t n) { return malloc(n); }
void *lv_realloc_core(void *p, size_t n) { return realloc(p, n); }
#endif

void lv_free_core(void *p) { free(p); }
void lv_mem_init(void) {}
void lv_mem_deinit(void) {}
lv_mem_pool_t lv_mem_add_pool(void *mem, size_t n) { (void)mem; (void)n; return NULL; }
void lv_mem_remove_pool(lv_mem_pool_t pool) { (void)pool; }
void lv_mem_monitor_core(lv_mem_monitor_t *m) { (void)m; }
lv_result_t lv_mem_test_core(void) { return LV_RESULT_OK; }
