// Status display for Uptime Kuma on the Freenove ESP32-S3 Display 3.5" (FNK0104N).
// Settings are in /config.json on the SD card, see README.md.
#include <Preferences.h>
#include <SD_MMC.h>
#include <lvgl.h>
#include "config.h"
#include "display.h"
#include "kuma_client.h"
#include "ui.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static Config cfg;
static bool running = false;       // settings are valid, client started
static uint32_t brightUntil = 0;      // full brightness for a moment after a tap

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *pixels) {
  displayDraw(a->x1, a->y1, lv_area_get_width(a), lv_area_get_height(a), (const uint16_t *)pixels);
  lv_display_flush_ready(d);
}

// The ST77922 only accepts areas whose edges are divisible by 4
static void roundToFour(lv_event_t *e) {
  lv_area_t *a = lv_event_get_invalidated_area(e);
  a->x1 &= ~3;
  a->y1 &= ~3;
  a->x2 |= 3;
  a->y2 |= 3;
}

// Reads config.json from the SD card and keeps it in flash. Without a card the last one is used.
static std::string loadConfig() {
  Preferences nvs;
  nvs.begin("rack-monitor");
  String json;
  SD_MMC.setPins(5, 4, 6, 7, 2, 3);  // CLK, CMD, D0 to D3
  const bool card = SD_MMC.begin("/sdcard", false, false);
  if (card) {
    File f = SD_MMC.open("/config.json");
    if (f) json = f.readString();
    f.close();
    SD_MMC.end();
  }
  const bool fromCard = !json.isEmpty();
  if (!fromCard) json = nvs.getString("config", "");
  Serial.printf("[config] SD card %s, config.json %s\n", card ? "ok" : "missing", fromCard ? "loaded" : "not found");

  std::string error;
  if (json.isEmpty()) error = card ? "config.json is missing on the SD card" : "No SD card found, or it isn't FAT32";
  else error = parseConfig(json.c_str(), json.length(), cfg);
  if (error.empty() && fromCard && json != nvs.getString("config", "")) nvs.putString("config", json);
  nvs.end();
  return error;
}

void setup() {
  heap_caps_malloc_extmem_enable(512);  // larger blocks go to PSRAM, internal memory is for WiFi and TLS
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);  // don't wait if no computer is connected

  const bool screen = displayStart();
  const bool touch = touchStart();
  Serial.printf("[start] display %s, touch %s, PSRAM %u, reset reason %d\n", screen ? "ok" : "FAILED",
                touch ? "ok" : "FAILED", (unsigned)ESP.getPsramSize(), (int)esp_reset_reason());

  const std::string error = loadConfig();
  displayRotate(cfg.upsideDown);

  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return millis(); });
  lv_display_t *d = lv_display_create(SCREEN_W, SCREEN_H);
  const size_t bufferSize = SCREEN_W * 32 * 2;
  void *buffer = heap_caps_aligned_alloc(4, bufferSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!buffer) buffer = ps_malloc(bufferSize);
  lv_display_set_buffers(d, buffer, nullptr, bufferSize, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(d, flush);
  lv_display_add_event_cb(d, roundToFour, LV_EVENT_INVALIDATE_AREA, nullptr);

  uiStart();
  if (error.empty()) {
    uiMessage("Rack monitor is starting", ("Connecting to \"" + cfg.ssid + "\"").c_str());
    clientStart(cfg);
    running = true;
  } else {
    Serial.printf("[config] %s\n", error.c_str());
    uiMessage("Setup needed", (error + ".\nEdit the file on the SD card, then press RESET.").c_str());
  }
  lv_refr_now(d);
  displayBrightness(cfg.brightness);
}

static void adjustBrightness(time_t now) {
  struct tm l;
  localtime_r(&now, &l);
  const bool clockSet = now > 1700000000;
  const bool night = clockSet && isNight(cfg, l.tm_hour * 60 + l.tm_min);
  const bool tapped = (int32_t)(brightUntil - millis()) > 0;
  // The display stays bright during an outage, even at night
  displayBrightness(night && !tapped && !uiAlert() ? cfg.nightBrightness : cfg.brightness);
}

void loop() {
  static uint32_t lastSecond = 0, lastTouch = 0, lastTap = 0;
  static bool wasPressed = false;
  static Snapshot snapshot;

  if (running) {
    if (Serial.available()) {  // debugging over USB: d and n toggle the stress test, r and s the raw log, "t368,84" taps
      const int c = Serial.read();
      if (c == 'd' || c == 'n') clientStressTest(c == 'd');
      if (c == 'r' || c == 's') touchRawLog(c == 'r');
      if (c == 't') {
        const int x = Serial.parseInt(), y = Serial.parseInt();
        uiTap(x, y);
        lv_refr_now(nullptr);
        Serial.printf("[test] %d, %d: open service %d, heap %u\n", x, y, uiOpenService(), (unsigned)ESP.getFreeHeap());
      }
    }
    if (clientUpdate(snapshot)) uiUpdate(snapshot);
    if (millis() - lastTouch >= 40) {
      lastTouch = millis();
      int x, y;
      const bool pressed = touchPressed(x, y);
      if (pressed && !wasPressed && millis() - lastTap > 250) {  // debounce
        lastTap = millis();
        Serial.printf("[touch] %d, %d\n", x, y);
        uiTap(x, y);
        brightUntil = millis() + 30000;
        adjustBrightness(time(nullptr));
      }
      wasPressed = pressed;
    }
    if (millis() - lastSecond >= 1000) {
      lastSecond = millis();
      const time_t now = time(nullptr);
      uiClock(now);
      if (snapshot.connection != Connection::START) adjustBrightness(now);
    }
  }
  lv_timer_handler();
  delay(5);
}
