#include "config.h"
#include <ArduinoJson.h>
#include <algorithm>
#include <cstdio>

static int parseTime(const char *s, int fallback) {
  int h, m;
  if (!s || sscanf(s, "%d:%d", &h, &m) != 2 || h < 0 || h > 23 || m < 0 || m > 59) return fallback;
  return h * 60 + m;
}

// The first version used German keys. Files with those keys still work.
static void acceptGermanKeys(JsonDocument &doc) {
  static const char *const keys[][4] = {
      {"wlan", "name", "wifi", "name"},
      {"wlan", "passwort", "wifi", "password"},
      {"kuma", "adresse", "kuma", "url"},
      {"kuma", "statusseite", "kuma", "status_page"},
      {"kuma", "abfrage_sekunden", "kuma", "poll_seconds"},
      {"anzeige", "helligkeit", "display", "brightness"},
      {"anzeige", "nacht_helligkeit", "display", "night_brightness"},
      {"anzeige", "nacht_von", "display", "night_from"},
      {"anzeige", "nacht_bis", "display", "night_to"},
      {"anzeige", "kopfstehend", "display", "upside_down"},
  };
  for (const auto &k : keys)
    if (!doc[k[0]][k[1]].isNull() && doc[k[2]][k[3]].isNull()) doc[k[2]][k[3]] = doc[k[0]][k[1]];
}

std::string parseConfig(const char *json, size_t len, Config &c) {
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, json, len);
  if (err) return std::string("config.json is not valid JSON (") + err.c_str() + ")";
  acceptGermanKeys(doc);
  c.ssid = doc["wifi"]["name"] | "";
  c.password = doc["wifi"]["password"] | "";
  if (c.ssid.empty() || c.ssid == "YOUR WIFI NAME") return "The WiFi name is missing in config.json";
  if (c.password == "YOUR WIFI PASSWORD") return "The WiFi password is missing in config.json";
  c.url = doc["kuma"]["url"] | "";
  c.statusPage = doc["kuma"]["status_page"] | "";
  while (!c.url.empty() && c.url.back() == '/') c.url.pop_back();
  if (c.url.rfind("https://", 0) != 0 && c.url.rfind("http://", 0) != 0)
    return "kuma.url must start with http:// or https://";
  if (c.statusPage.empty()) return "kuma.status_page is missing in config.json";
  c.pollSeconds = std::clamp(doc["kuma"]["poll_seconds"] | c.pollSeconds, 10, 600);
  c.brightness = std::clamp(doc["display"]["brightness"] | c.brightness, 5, 100);
  c.nightBrightness = std::clamp(doc["display"]["night_brightness"] | c.nightBrightness, 0, 100);
  c.nightFrom = parseTime(doc["display"]["night_from"], c.nightFrom);
  c.nightTo = parseTime(doc["display"]["night_to"], c.nightTo);
  c.upsideDown = doc["display"]["upside_down"] | false;
  return "";
}

bool isNight(const Config &c, int m) {
  if (c.nightFrom == c.nightTo) return false;
  return c.nightFrom < c.nightTo ? (m >= c.nightFrom && m < c.nightTo) : (m >= c.nightFrom || m < c.nightTo);
}
