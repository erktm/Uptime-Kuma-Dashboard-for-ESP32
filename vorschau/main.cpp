// Rendert die Oberflaeche ohne Display und prueft die Auswertung der Kuma-Daten.
// Aufruf: main <Zielordner> [<Statusseite.json> <Heartbeats.json>], schreibt je Szene eine PPM-Datei.
#include <lvgl.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "config.h"
#include "ui.h"

static uint16_t bild[480 * 320];
static std::string ziel;
static uint32_t takt = 0;
static int fehler = 0;
#define PRUEFE(x) do { if (!(x)) { printf("FEHLER Zeile %d: %s\n", __LINE__, #x); fehler++; } } while (0)

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
  // Dieselbe Bedingung stellt das echte Panel
  PRUEFE(a->x1 % 4 == 0 && a->y1 % 4 == 0 && (a->x2 + 1) % 4 == 0 && (a->y2 + 1) % 4 == 0);
  const int w = lv_area_get_width(a);
  for (int y = a->y1; y <= a->y2; y++) memcpy(&bild[y * 480 + a->x1], (uint16_t *)px + (y - a->y1) * w, w * 2);
  lv_display_flush_ready(d);
}

static void runden(lv_event_t *e) {
  lv_area_t *a = lv_event_get_invalidated_area(e);
  a->x1 &= ~3; a->y1 &= ~3; a->x2 |= 3; a->y2 |= 3;
}

static void foto(const char *name) {
  for (int i = 0; i < 5; i++) { takt += 40; lv_timer_handler(); }
  FILE *f = fopen((ziel + "/" + name + ".ppm").c_str(), "wb");
  fprintf(f, "P6\n480 320\n255\n");
  for (uint16_t p : bild) {
    const uint8_t rgb[] = {(uint8_t)((p >> 11) * 255 / 31), (uint8_t)((p >> 5 & 63) * 255 / 63), (uint8_t)((p & 31) * 255 / 31)};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

struct Test { const char *name; int ping; int status; double uptime; };

// Antworten im Format von Uptime Kuma 2.5.13 (status-page-router.js, heartbeat.js)
static std::string seite(const std::vector<Test> &t) {
  std::string s = R"({"config":{"slug":"rack","title":"Rack"},"incidents":[],"publicGroupList":[{"id":1,"name":"Dienste","weight":1,"monitorList":[)";
  for (size_t i = 0; i < t.size(); i++)
    s += (i ? "," : "") + std::string("{\"id\":") + std::to_string(i + 1) + ",\"name\":\"" + t[i].name + "\",\"sendUrl\":0,\"type\":\"http\"}";
  return s + R"(]}],"maintenanceList":[]})";
}

static std::string beats(const std::vector<Test> &t) {
  std::string s = "{\"heartbeatList\":{", u;
  for (size_t i = 0; i < t.size(); i++) {
    s += (i ? ",\"" : "\"") + std::to_string(i + 1) + "\":[";
    for (int b = 0; b < 100; b++) {
      const bool ende = b >= 88;  // Stoerung seit 12 Minuten, davor einzelne Aussetzer
      const int st = ende ? t[i].status : (i == 2 && b == 60 ? 0 : 1);
      char z[160];
      snprintf(z, sizeof z, "%s{\"status\":%d,\"time\":\"2026-12-24 %02d:%02d:07.123\",\"msg\":\"\",\"ping\":%s}", b ? "," : "",
               st, 17 + b / 60, b % 60, st == 0 ? "null" : std::to_string(t[i].ping + b % 7).c_str());
      s += z;
    }
    s += "]";
    u += (i ? ",\"" : "\"") + std::to_string(i + 1) + "_24\":" + std::to_string(t[i].uptime);
  }
  return s + "},\"uptimeList\":{" + u + "}}";
}

static Lage baue(const std::vector<Test> &t) {
  Lage l;
  auto *a = ArduinoJson::detail::DefaultAllocator::instance();
  std::string s = seite(t), b = beats(t);
  PRUEFE(leseStatusseite(s.c_str(), s.size(), l.dienste, a));
  PRUEFE(leseHeartbeats(b.c_str(), b.size(), l.dienste, a));
  l.verbindung = Verbindung::OK;
  l.stand = zeitAusUtc("2026-12-24 18:40:07");
  return l;
}

int main(int argc, char **argv) {
  ziel = argc > 1 ? argv[1] : ".";
  setenv("TZ", "Europe/Berlin", 1);
  tzset();

  // Auswertung
  PRUEFE(zeitAusUtc("1970-01-01 00:00:00") == 0);
  PRUEFE(zeitAusUtc("2026-12-24 02:02:13.123") == 1798077733);
  PRUEFE(zeitAusUtc("kaputt") == 0);
  auto *a = ArduinoJson::detail::DefaultAllocator::instance();
  std::vector<Dienst> leer;
  PRUEFE(!leseStatusseite("<html>", 6, leer, a));
  PRUEFE(!leseHeartbeats("{\"ok\":false}", 12, leer, a));
  std::vector<Test> normal = {{"Website", 38, 1, 1}, {"Cloud", 61, 1, 0.99994}, {"Dokumente", 44, 1, 0.9931},
                              {"Smart Home", 29, 1, 1}, {"Fotos", 52, 1, 1}, {"Wiki", 47, 1, 0.9987}};
  std::vector<Test> stoerung = normal;
  stoerung[2].status = 0; stoerung[2].uptime = 0.9412;
  stoerung[4].status = 2;
  Lage l = baue(stoerung);
  PRUEFE(l.dienste.size() == 6 && l.dienste[2].status == AUS && l.dienste[2].ping == -1);
  PRUEFE(l.dienste[2].gestoertSeit == zeitAusUtc("2026-12-24 18:28:07"));
  PRUEFE(l.dienste[0].status == AN && l.dienste[0].gestoertSeit == 0 && l.dienste[0].verlauf.size() == 100);
  PRUEFE(l.dienste[2].verlauf[60].status == AUS && l.dienste[2].verlauf[60].ping == -1);
  PRUEFE(l.dienste[0].verlauf[99].zeit == zeitAusUtc("2026-12-24 18:39:07") && l.dienste[0].verlauf[99].ping == 39);

  // Einstellungen
  Config c;
  std::string vorlage;
  if (FILE *f = fopen("sd-karte/config.vorlage.json", "rb")) { char p[4096]; size_t n = fread(p, 1, sizeof p, f); vorlage.assign(p, n); fclose(f); }
  PRUEFE(leseConfig(vorlage.c_str(), vorlage.size(), c).find("WLAN-Name fehlt") == 0);
  size_t p;
  while ((p = vorlage.find("HIER ")) != std::string::npos) vorlage.erase(p, 5);
  PRUEFE(leseConfig(vorlage.c_str(), vorlage.size(), c).empty());
  PRUEFE(c.seite == "rack" && c.nachtVon == 1350 && c.nachtBis == 420 && !c.kopfstehend);
  PRUEFE(istNacht(c, 1350) && istNacht(c, 0) && istNacht(c, 419) && !istNacht(c, 420) && !istNacht(c, 720));
  PRUEFE(!leseConfig("{", 1, c).empty());
  for (const char *adresse : {"http://192.168.1.20:3001/", "https://uptime.example.com", "uptime.example.com", "ftp://uptime.example.com"}) {
    const std::string j = std::string("{\"wlan\":{\"name\":\"a\"},\"kuma\":{\"adresse\":\"") + adresse + "\",\"statusseite\":\"rack\"}}";
    PRUEFE(leseConfig(j.c_str(), j.size(), c).empty() == (std::string(adresse).rfind("http", 0) == 0));
  }

  // Oberflaeche
  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return takt; });
  lv_display_t *d = lv_display_create(480, 320);
  static uint8_t puffer[480 * 32 * 2] __attribute__((aligned(4)));
  lv_display_set_buffers(d, puffer, nullptr, sizeof puffer, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(d, flush);
  lv_display_add_event_cb(d, runden, LV_EVENT_INVALIDATE_AREA, nullptr);
  uiStart();

  if (argc == 4) {  // echte Antworten statt der Testszenen
    std::string json[2];
    for (int i = 0; i < 2; i++) {
      FILE *f = fopen(argv[2 + i], "rb");
      if (!f) return 1;
      char teil[4096];
      for (size_t n; (n = fread(teil, 1, sizeof teil, f)) > 0;) json[i].append(teil, n);
      fclose(f);
    }
    Lage echt;
    PRUEFE(leseStatusseite(json[0].c_str(), json[0].size(), echt.dienste, a));
    PRUEFE(leseHeartbeats(json[1].c_str(), json[1].size(), echt.dienste, a));
    for (const Dienst &x : echt.dienste)
      printf("%-16s Status %d, %d ms, %zu Pruefungen, 24 h: %.4f\n", x.name.c_str(), x.status, x.ping, x.verlauf.size(), x.verfuegbar24);
    echt.verbindung = Verbindung::OK;
    echt.stand = time(nullptr);
    uiUhr(echt.stand);
    uiLage(echt);
    foto("live");
    uiAntippen(100, 90);
    foto("live_historie");
    return fehler != 0;
  }

  uiMeldung("Einrichtung nötig", "WLAN-Name fehlt in config.json.\nDatei auf der SD-Karte anpassen, dann RESET drücken.");
  foto("1_einrichtung");
  const time_t jetzt = zeitAusUtc("2026-12-24 18:40:30");
  uiUhr(jetzt);
  uiLage(baue(normal));
  PRUEFE(!uiStoerung());
  foto("2_alles_laeuft");
  uiLage(l);
  PRUEFE(uiStoerung());
  foto("3_stoerung");
  Lage off = baue(normal);
  off.verbindung = Verbindung::KEIN_SERVER;
  off.hinweis = "uptime.example.com antwortet nicht";
  uiLage(off);
  PRUEFE(uiStoerung());
  foto("4_kuma_weg");
  std::vector<Test> viele = normal;
  for (const char *n : {"Router", "Nextcloud mit sehr langem Namen für den Test", "Drucker Büro", "NAS", "Türklingel"}) viele.push_back({n, 1234, 1, 0.9999});
  viele[8].status = 3;
  uiLage(baue(viele));
  foto("5_seite_1");
  uiAntippen(240, 30);  // Kopfzeile blaettert
  foto("6_seite_2");
  Lage ohne = baue(normal);
  ohne.dienste[5].status = UNBEKANNT;
  ohne.dienste[5].ping = -1;
  uiLage(ohne);
  foto("8_ohne_messwert");
  uiLage(baue({normal[0], normal[1], normal[2]}));
  foto("7_wenige");

  // Historie: oeffnen, Pruefung antippen, zurueck
  uiLage(baue(normal));
  lv_obj_t *home = lv_screen_active();
  uiAntippen(100, 155);  // Dokumente, zweite Zeile links
  lv_obj_t *detail = lv_screen_active();
  PRUEFE(detail != home && uiGeoeffnet() == 3);
  foto("9_historie");
  uiAntippen(60 + 60 * 4 + 1, 200);  // der Aussetzer um 19:00
  PRUEFE(lv_screen_active() == detail);
  foto("10_historie_pruefung");
  uiLage(baue(normal));
  PRUEFE(lv_screen_active() == detail);  // neue Daten lassen die Ansicht offen
  uiAntippen(50, 30);
  PRUEFE(lv_screen_active() == home);
  uiAntippen(240, 300);  // neben den Kacheln passiert nichts
  PRUEFE(lv_screen_active() == home);
  uiAntippen(100, 90);
  for (int i = 0; i < 59; i++) uiUhr(jetzt + i);
  PRUEFE(lv_screen_active() == detail);
  uiUhr(jetzt + 59);
  PRUEFE(lv_screen_active() == home);  // nach einer Minute von selbst
  uiAntippen(100, 90);
  uiLage(l);
  PRUEFE(lv_screen_active() == home);  // eine neue Stoerung geht vor
  uiAntippen(100, 90);
  PRUEFE(lv_screen_active() == detail && uiGeoeffnet() == 3);  // Gestoertes steht vorn
  foto("11_historie_stoerung");
  uiLage(off);
  PRUEFE(lv_screen_active() == home);
  uiAntippen(100, 90);
  PRUEFE(lv_screen_active() == home);
  uiLage(ohne);
  uiAntippen(300, 215);  // Dienst ohne Messwert
  PRUEFE(lv_screen_active() == detail && uiGeoeffnet() == 6);
  Lage leereHistorie = ohne;
  for (Dienst &x : leereHistorie.dienste) { x.verlauf.clear(); x.status = UNBEKANNT; x.ping = -1; x.verfuegbar24 = -1; }
  uiLage(leereHistorie);
  uiAntippen(200, 200);
  foto("12_historie_leer");
  leereHistorie.dienste.pop_back();
  uiLage(leereHistorie);
  PRUEFE(lv_screen_active() == home);  // Dienst aus der Statusseite entfernt
  printf(fehler ? "%d Fehler\n" : "Alle Pruefungen bestanden\n", fehler);
  return fehler != 0;
}
