// Renders the interface without a display and tests how the Kuma data is parsed.
// Usage: main <output folder> [<status page.json> <heartbeats.json>], writes one PPM file per scene.
#include <lvgl.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "config.h"
#include "ui.h"

static uint16_t frame[480 * 320];
static std::string outDir;
static uint32_t ticks = 0;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); failures++; } } while (0)

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
  // The real panel has the same requirement
  CHECK(a->x1 % 4 == 0 && a->y1 % 4 == 0 && (a->x2 + 1) % 4 == 0 && (a->y2 + 1) % 4 == 0);
  const int w = lv_area_get_width(a);
  for (int y = a->y1; y <= a->y2; y++) memcpy(&frame[y * 480 + a->x1], (uint16_t *)px + (y - a->y1) * w, w * 2);
  lv_display_flush_ready(d);
}

static void roundToFour(lv_event_t *e) {
  lv_area_t *a = lv_event_get_invalidated_area(e);
  a->x1 &= ~3; a->y1 &= ~3; a->x2 |= 3; a->y2 |= 3;
}

static void shot(const char *name) {
  for (int i = 0; i < 5; i++) { ticks += 40; lv_timer_handler(); }
  FILE *f = fopen((outDir + "/" + name + ".ppm").c_str(), "wb");
  fprintf(f, "P6\n480 320\n255\n");
  for (uint16_t p : frame) {
    const uint8_t rgb[] = {(uint8_t)((p >> 11) * 255 / 31), (uint8_t)((p >> 5 & 63) * 255 / 63), (uint8_t)((p & 31) * 255 / 31)};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

struct TestService { const char *name; int ping; int status; double uptime; };

// Responses in the format of Uptime Kuma 2.5.13 (status-page-router.js, heartbeat.js)
static std::string statusPage(const std::vector<TestService> &t) {
  std::string s = R"({"config":{"slug":"rack","title":"Rack"},"incidents":[],"publicGroupList":[{"id":1,"name":"Services","weight":1,"monitorList":[)";
  for (size_t i = 0; i < t.size(); i++)
    s += (i ? "," : "") + std::string("{\"id\":") + std::to_string(i + 1) + ",\"name\":\"" + t[i].name + "\",\"sendUrl\":0,\"type\":\"http\"}";
  return s + R"(]}],"maintenanceList":[]})";
}

static std::string heartbeats(const std::vector<TestService> &t) {
  std::string s = "{\"heartbeatList\":{", u;
  for (size_t i = 0; i < t.size(); i++) {
    s += (i ? ",\"" : "\"") + std::to_string(i + 1) + "\":[";
    for (int b = 0; b < 100; b++) {
      const bool recent = b >= 88;  // outage for the last 12 minutes, single failures before that
      const int st = recent ? t[i].status : (i == 2 && b == 60 ? 0 : 1);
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

static Snapshot build(const std::vector<TestService> &t) {
  Snapshot l;
  auto *a = ArduinoJson::detail::DefaultAllocator::instance();
  std::string s = statusPage(t), b = heartbeats(t);
  CHECK(parseStatusPage(s.c_str(), s.size(), l.services, a));
  CHECK(parseHeartbeats(b.c_str(), b.size(), l.services, a));
  l.connection = Connection::OK;
  l.updated = parseUtc("2026-12-24 18:40:07");
  return l;
}

int main(int argc, char **argv) {
  outDir = argc > 1 ? argv[1] : ".";
  setenv("TZ", "Europe/Berlin", 1);
  tzset();

  // Parser
  CHECK(parseUtc("1970-01-01 00:00:00") == 0);
  CHECK(parseUtc("2026-12-24 02:02:13.123") == 1798077733);
  CHECK(parseUtc("broken") == 0);
  auto *a = ArduinoJson::detail::DefaultAllocator::instance();
  std::vector<Service> empty;
  CHECK(!parseStatusPage("<html>", 6, empty, a));
  CHECK(!parseHeartbeats("{\"ok\":false}", 12, empty, a));
  std::vector<TestService> normal = {{"Website", 38, 1, 1}, {"Cloud", 61, 1, 0.99994}, {"Documents", 44, 1, 0.9931},
                              {"Smart Home", 29, 1, 1}, {"Photos", 52, 1, 1}, {"Wiki", 47, 1, 0.9987}};
  std::vector<TestService> outage = normal;
  outage[2].status = 0; outage[2].uptime = 0.9412;
  outage[4].status = 2;
  Snapshot l = build(outage);
  CHECK(l.services.size() == 6 && l.services[2].status == DOWN && l.services[2].ping == -1);
  CHECK(l.services[2].downSince == parseUtc("2026-12-24 18:28:07"));
  CHECK(l.services[0].status == UP && l.services[0].downSince == 0 && l.services[0].history.size() == 100);
  CHECK(l.services[2].history[60].status == DOWN && l.services[2].history[60].ping == -1);
  CHECK(l.services[0].history[99].time == parseUtc("2026-12-24 18:39:07") && l.services[0].history[99].ping == 39);

  // Settings
  Config c;
  std::string example;
  if (FILE *f = fopen("sd-card/config.example.json", "rb")) { char p[4096]; size_t n = fread(p, 1, sizeof p, f); example.assign(p, n); fclose(f); }
  CHECK(parseConfig(example.c_str(), example.size(), c).find("The WiFi name is missing") == 0);
  size_t p;
  while ((p = example.find("YOUR ")) != std::string::npos) example.erase(p, 5);
  CHECK(parseConfig(example.c_str(), example.size(), c).empty());
  CHECK(c.statusPage == "rack" && c.nightFrom == 1350 && c.nightTo == 420 && !c.upsideDown);
  CHECK(isNight(c, 1350) && isNight(c, 0) && isNight(c, 419) && !isNight(c, 420) && !isNight(c, 720));
  CHECK(!parseConfig("{", 1, c).empty());
  for (const char *url : {"http://192.168.1.20:3001/", "https://uptime.example.com", "uptime.example.com", "ftp://uptime.example.com"}) {
    const std::string j = std::string("{\"wifi\":{\"name\":\"a\"},\"kuma\":{\"url\":\"") + url + "\",\"status_page\":\"rack\"}}";
    CHECK(parseConfig(j.c_str(), j.size(), c).empty() == (std::string(url).rfind("http", 0) == 0));
  }

  const std::string german = R"({"wlan":{"name":"n","passwort":"p"},"kuma":{"adresse":"https://a","statusseite":"s","abfrage_sekunden":45},)"
                             R"("anzeige":{"helligkeit":70,"nacht_helligkeit":0,"nacht_von":"23:00","nacht_bis":"06:00","kopfstehend":true}})";
  Config g;
  CHECK(parseConfig(german.c_str(), german.size(), g).empty());
  CHECK(g.ssid == "n" && g.password == "p" && g.url == "https://a" && g.statusPage == "s" && g.pollSeconds == 45);
  CHECK(g.brightness == 70 && g.nightBrightness == 0 && g.nightFrom == 1380 && g.nightTo == 360 && g.upsideDown);

  // Interface
  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return ticks; });
  lv_display_t *d = lv_display_create(480, 320);
  static uint8_t buffer[480 * 32 * 2] __attribute__((aligned(4)));
  lv_display_set_buffers(d, buffer, nullptr, sizeof buffer, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(d, flush);
  lv_display_add_event_cb(d, roundToFour, LV_EVENT_INVALIDATE_AREA, nullptr);
  uiStart();

  if (argc == 4) {  // real responses instead of the test scenes
    std::string json[2];
    for (int i = 0; i < 2; i++) {
      FILE *f = fopen(argv[2 + i], "rb");
      if (!f) return 1;
      char part[4096];
      for (size_t n; (n = fread(part, 1, sizeof part, f)) > 0;) json[i].append(part, n);
      fclose(f);
    }
    Snapshot live;
    CHECK(parseStatusPage(json[0].c_str(), json[0].size(), live.services, a));
    CHECK(parseHeartbeats(json[1].c_str(), json[1].size(), live.services, a));
    for (const Service &x : live.services)
      printf("%-16s status %d, %d ms, %zu checks, 24 h: %.4f\n", x.name.c_str(), x.status, x.ping, x.history.size(), x.uptime24);
    live.connection = Connection::OK;
    live.updated = time(nullptr);
    uiClock(live.updated);
    uiUpdate(live);
    shot("live");
    uiTap(100, 90);
    shot("live_history");
    return failures != 0;
  }

  uiMessage("Setup needed", "The WiFi name is missing in config.json.\nEdit the file on the SD card, then press RESET.");
  shot("1_setup");
  const time_t now = parseUtc("2026-12-24 18:40:30");
  uiClock(now);
  uiUpdate(build(normal));
  CHECK(!uiAlert());
  shot("2_all_up");
  uiUpdate(l);
  CHECK(uiAlert());
  shot("3_outage");
  Snapshot off = build(normal);
  off.connection = Connection::NO_SERVER;
  off.message = "No answer from uptime.example.com";
  uiUpdate(off);
  CHECK(uiAlert());
  shot("4_kuma_unreachable");
  std::vector<TestService> many = normal;
  for (const char *n : {"Router", "Nextcloud with a very long name for this test", "Café printer", "NAS", "Doorbell"}) many.push_back({n, 1234, 1, 0.9999});
  many[8].status = 3;
  uiUpdate(build(many));
  shot("5_page_1");
  uiTap(240, 30);  // the header turns the page
  shot("6_page_2");
  Snapshot noData = build(normal);
  noData.services[5].status = UNKNOWN;
  noData.services[5].ping = -1;
  uiUpdate(noData);
  shot("8_no_data");
  uiUpdate(build({normal[0], normal[1], normal[2]}));
  shot("7_few");

  // History: open it, tap a check, go back
  uiUpdate(build(normal));
  lv_obj_t *home = lv_screen_active();
  uiTap(100, 155);  // Documents, second row on the left
  lv_obj_t *detail = lv_screen_active();
  CHECK(detail != home && uiOpenService() == 3);
  shot("9_history");
  uiTap(60 + 60 * 4 + 1, 200);  // the failed check at 19:00
  CHECK(lv_screen_active() == detail);
  shot("10_history_check");
  uiUpdate(build(normal));
  CHECK(lv_screen_active() == detail);  // new data keeps the view open
  uiTap(50, 30);
  CHECK(lv_screen_active() == home);
  uiTap(240, 300);  // nothing happens next to the tiles
  CHECK(lv_screen_active() == home);
  uiTap(100, 90);
  for (int i = 0; i < 59; i++) uiClock(now + i);
  CHECK(lv_screen_active() == detail);
  uiClock(now + 59);
  CHECK(lv_screen_active() == home);  // on its own after a minute
  uiTap(100, 90);
  uiUpdate(l);
  CHECK(lv_screen_active() == home);  // a new outage takes priority
  uiTap(100, 90);
  CHECK(lv_screen_active() == detail && uiOpenService() == 3);  // services that are down come first
  shot("11_history_outage");
  uiUpdate(off);
  CHECK(lv_screen_active() == home);
  uiTap(100, 90);
  CHECK(lv_screen_active() == home);
  uiUpdate(noData);
  uiTap(300, 215);  // service without data
  CHECK(lv_screen_active() == detail && uiOpenService() == 6);
  Snapshot emptyHistory = noData;
  for (Service &x : emptyHistory.services) { x.history.clear(); x.status = UNKNOWN; x.ping = -1; x.uptime24 = -1; }
  uiUpdate(emptyHistory);
  uiTap(200, 200);
  shot("12_history_empty");
  emptyHistory.services.pop_back();
  uiUpdate(emptyHistory);
  CHECK(lv_screen_active() == home);  // service removed from the status page
  printf(failures ? "%d checks failed\n" : "All checks passed\n", failures);
  return failures != 0;
}
