#include "kuma.h"
#include <algorithm>
#include <cstdio>

static const size_t VERLAUF_MAX = 100;

time_t zeitAusUtc(const char *s) {
  int y, mo, d, h, mi, se;
  if (!s || sscanf(s, "%d-%d-%d%*c%d:%d:%d", &y, &mo, &d, &h, &mi, &se) != 6) return 0;
  y -= mo <= 2;  // Tage seit 1970 nach Howard Hinnant, unabhaengig von der Zeitzone
  const int era = y / 400, yoe = y - era * 400;
  const int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const long tage = era * 146097L + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468L;
  return (time_t)tage * 86400 + h * 3600 + mi * 60 + se;
}

bool leseStatusseite(const char *json, size_t len, std::vector<Dienst> &dienste, ArduinoJson::Allocator *a) {
  JsonDocument filter;
  filter["publicGroupList"][0]["monitorList"][0]["id"] = true;
  filter["publicGroupList"][0]["monitorList"][0]["name"] = true;
  JsonDocument doc(a);
  if (deserializeJson(doc, json, len, DeserializationOption::Filter(filter))) return false;
  if (!doc["publicGroupList"].is<JsonArray>()) return false;

  std::vector<Dienst> neu;
  for (JsonObject gruppe : doc["publicGroupList"].as<JsonArray>()) {
    for (JsonObject m : gruppe["monitorList"].as<JsonArray>()) {
      Dienst d;
      d.id = m["id"] | 0;
      d.name = m["name"] | "?";
      for (const Dienst &alt : dienste)  // bekannten Zustand behalten, bis die Heartbeats da sind
        if (alt.id == d.id) { std::string n = d.name; d = alt; d.name = n; }
      neu.push_back(std::move(d));
    }
  }
  dienste.swap(neu);
  return true;
}

bool leseHeartbeats(const char *json, size_t len, std::vector<Dienst> &dienste, ArduinoJson::Allocator *a) {
  JsonDocument filter;
  JsonObject b = filter["heartbeatList"]["*"][0].to<JsonObject>();
  b["status"] = true;
  b["time"] = true;
  b["ping"] = true;
  filter["uptimeList"]["*"] = true;
  JsonDocument doc(a);
  if (deserializeJson(doc, json, len, DeserializationOption::Filter(filter))) return false;
  if (!doc["heartbeatList"].is<JsonObject>()) return false;

  for (Dienst &d : dienste) {
    char key[24];
    snprintf(key, sizeof key, "%d", d.id);
    JsonArray beats = doc["heartbeatList"][key].as<JsonArray>();
    d.status = UNBEKANNT;
    d.ping = -1;
    d.gestoertSeit = 0;
    d.verlauf.clear();
    const size_t n = beats.size();
    d.verlauf.reserve(std::min(n, VERLAUF_MAX));
    size_t i = 0;
    for (JsonObject beat : beats) {
      const Status s = (Status)(beat["status"] | (int)UNBEKANNT);
      const time_t zeit = zeitAusUtc(beat["time"] | "");
      const int ping = beat["ping"].is<float>() ? (int)std::min(beat["ping"].as<float>() + 0.5f, 32000.0f) : -1;
      if (s != AUS) d.gestoertSeit = 0;
      else if (!d.gestoertSeit) d.gestoertSeit = zeit;
      if (n - i <= VERLAUF_MAX) d.verlauf.push_back({(uint32_t)zeit, (int16_t)ping, s});
      if (++i == n) {
        d.status = s;
        d.ping = ping;
      }
    }
    snprintf(key, sizeof key, "%d_24", d.id);
    JsonVariant u = doc["uptimeList"][key];
    d.verfuegbar24 = u.is<float>() ? u.as<float>() : -1;
  }
  return true;
}
