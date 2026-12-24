// Statusanzeige fuer Uptime Kuma auf dem Freenove ESP32-S3 Display 3,5" (FNK0104N).
// Einstellungen stehen in /config.json auf der SD-Karte, siehe README.md.
#include <Preferences.h>
#include <SD_MMC.h>
#include <lvgl.h>
#include "config.h"
#include "display.h"
#include "netz.h"
#include "ui.h"

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static Config cfg;
static bool laeuft = false;       // Einstellungen gueltig, Netz gestartet
static uint32_t hellBis = 0;      // nach dem Antippen kurz volle Helligkeit

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *pixel) {
  displayZeichne(a->x1, a->y1, lv_area_get_width(a), lv_area_get_height(a), (const uint16_t *)pixel);
  lv_display_flush_ready(d);
}

// Der ST77922 nimmt nur Bereiche an, deren Kanten durch 4 teilbar sind
static void aufVierRunden(lv_event_t *e) {
  lv_area_t *a = lv_event_get_invalidated_area(e);
  a->x1 &= ~3;
  a->y1 &= ~3;
  a->x2 |= 3;
  a->y2 |= 3;
}

// Liest config.json von der SD-Karte und merkt sie sich im Flash. Ohne Karte gilt die letzte.
static std::string ladeConfig() {
  Preferences nvs;
  nvs.begin("rack-monitor");
  String json;
  SD_MMC.setPins(5, 4, 6, 7, 2, 3);  // CLK, CMD, D0 bis D3
  const bool karte = SD_MMC.begin("/sdcard", false, false);
  if (karte) {
    File f = SD_MMC.open("/config.json");
    if (f) json = f.readString();
    f.close();
    SD_MMC.end();
  }
  const bool vonKarte = !json.isEmpty();
  if (!vonKarte) json = nvs.getString("config", "");
  Serial.printf("[config] SD-Karte %s, config.json %s\n", karte ? "ok" : "fehlt", vonKarte ? "gelesen" : "nicht gefunden");

  std::string fehler;
  if (json.isEmpty()) fehler = karte ? "Auf der SD-Karte fehlt config.json" : "SD-Karte fehlt oder ist nicht FAT32";
  else fehler = leseConfig(json.c_str(), json.length(), cfg);
  if (fehler.empty() && vonKarte && json != nvs.getString("config", "")) nvs.putString("config", json);
  nvs.end();
  return fehler;
}

void setup() {
  heap_caps_malloc_extmem_enable(512);  // groessere Bloecke ins PSRAM, der interne Speicher gehoert WLAN und TLS
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);  // ohne angeschlossenen Mac nicht warten

  const bool bild = displayStart();
  const bool touch = touchStart();
  Serial.printf("[start] Display %s, Touch %s, PSRAM %u, Neustartgrund %d\n", bild ? "ok" : "FEHLER",
                touch ? "ok" : "FEHLER", (unsigned)ESP.getPsramSize(), (int)esp_reset_reason());

  const std::string fehler = ladeConfig();
  displayDrehen(cfg.kopfstehend);

  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return millis(); });
  lv_display_t *d = lv_display_create(BREITE, HOEHE);
  const size_t puffer = BREITE * 32 * 2;
  void *speicher = heap_caps_aligned_alloc(4, puffer, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!speicher) speicher = ps_malloc(puffer);
  lv_display_set_buffers(d, speicher, nullptr, puffer, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(d, flush);
  lv_display_add_event_cb(d, aufVierRunden, LV_EVENT_INVALIDATE_AREA, nullptr);

  uiStart();
  if (fehler.empty()) {
    uiMeldung("Rack-Monitor startet", ("Verbinde mit \"" + cfg.ssid + "\"").c_str());
    netzStart(cfg);
    laeuft = true;
  } else {
    Serial.printf("[config] %s\n", fehler.c_str());
    uiMeldung("Einrichtung nötig", (fehler + ".\nDatei auf der SD-Karte anpassen, dann RESET drücken.").c_str());
  }
  lv_refr_now(d);
  displayHelligkeit(cfg.helligkeit);
}

static void helligkeitAnpassen(time_t jetzt) {
  struct tm l;
  localtime_r(&jetzt, &l);
  const bool uhrGestellt = jetzt > 1700000000;
  const bool nacht = uhrGestellt && istNacht(cfg, l.tm_hour * 60 + l.tm_min);
  const bool angetippt = (int32_t)(hellBis - millis()) > 0;
  // Eine Stoerung bleibt auch nachts hell
  displayHelligkeit(nacht && !angetippt && !uiStoerung() ? cfg.nachtHelligkeit : cfg.helligkeit);
}

void loop() {
  static uint32_t letzteSekunde = 0, letzterTouch = 0, letztesTippen = 0;
  static bool warGedrueckt = false;
  static Lage lage;

  if (laeuft) {
    if (Serial.available()) {  // Fehlersuche ueber USB: d und n schalten den Dauertest, r und s die Rohdaten, "t368,84" tippt
      const int c = Serial.read();
      if (c == 'd' || c == 'n') netzDauertest(c == 'd');
      if (c == 'r' || c == 's') touchRohdaten(c == 'r');
      if (c == 't') {
        const int x = Serial.parseInt(), y = Serial.parseInt();
        uiAntippen(x, y);
        lv_refr_now(nullptr);
        Serial.printf("[test] %d, %d: Ansicht %d, Heap %u\n", x, y, uiGeoeffnet(), (unsigned)ESP.getFreeHeap());
      }
    }
    if (netzNeueLage(lage)) uiLage(lage);
    if (millis() - letzterTouch >= 40) {
      letzterTouch = millis();
      int x, y;
      const bool gedrueckt = touchGedrueckt(x, y);
      if (gedrueckt && !warGedrueckt && millis() - letztesTippen > 250) {  // Prellen abfangen
        letztesTippen = millis();
        Serial.printf("[touch] %d, %d\n", x, y);
        uiAntippen(x, y);
        hellBis = millis() + 30000;
        helligkeitAnpassen(time(nullptr));
      }
      warGedrueckt = gedrueckt;
    }
    if (millis() - letzteSekunde >= 1000) {
      letzteSekunde = millis();
      const time_t jetzt = time(nullptr);
      uiUhr(jetzt);
      if (lage.verbindung != Verbindung::START) helligkeitAnpassen(jetzt);
    }
  }
  lv_timer_handler();
  delay(5);
}
