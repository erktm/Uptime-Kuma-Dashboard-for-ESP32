#include "kuma.h"
#include <algorithm>
#include <cstdio>

static const size_t HISTORY_MAX = 100;

time_t parseUtc(const char *s) {
  int y, mo, d, h, mi, se;
  if (!s || sscanf(s, "%d-%d-%d%*c%d:%d:%d", &y, &mo, &d, &h, &mi, &se) != 6) return 0;
  y -= mo <= 2;  // days since 1970 by Howard Hinnant, independent of the time zone
  const int era = y / 400, yoe = y - era * 400;
  const int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const long days = era * 146097L + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468L;
  return (time_t)days * 86400 + h * 3600 + mi * 60 + se;
}

bool parseStatusPage(const char *json, size_t len, std::vector<Service> &services, ArduinoJson::Allocator *a) {
  JsonDocument filter;
  filter["publicGroupList"][0]["monitorList"][0]["id"] = true;
  filter["publicGroupList"][0]["monitorList"][0]["name"] = true;
  JsonDocument doc(a);
  if (deserializeJson(doc, json, len, DeserializationOption::Filter(filter))) return false;
  if (!doc["publicGroupList"].is<JsonArray>()) return false;

  std::vector<Service> fresh;
  for (JsonObject group : doc["publicGroupList"].as<JsonArray>()) {
    for (JsonObject m : group["monitorList"].as<JsonArray>()) {
      Service d;
      d.id = m["id"] | 0;
      d.name = m["name"] | "?";
      for (const Service &old : services)  // keep the known state until the heartbeats arrive
        if (old.id == d.id) { std::string n = d.name; d = old; d.name = n; }
      fresh.push_back(std::move(d));
    }
  }
  services.swap(fresh);
  return true;
}

bool parseHeartbeats(const char *json, size_t len, std::vector<Service> &services, ArduinoJson::Allocator *a) {
  JsonDocument filter;
  JsonObject b = filter["heartbeatList"]["*"][0].to<JsonObject>();
  b["status"] = true;
  b["time"] = true;
  b["ping"] = true;
  filter["uptimeList"]["*"] = true;
  JsonDocument doc(a);
  if (deserializeJson(doc, json, len, DeserializationOption::Filter(filter))) return false;
  if (!doc["heartbeatList"].is<JsonObject>()) return false;

  for (Service &d : services) {
    char key[24];
    snprintf(key, sizeof key, "%d", d.id);
    JsonArray beats = doc["heartbeatList"][key].as<JsonArray>();
    d.status = UNKNOWN;
    d.ping = -1;
    d.downSince = 0;
    d.history.clear();
    const size_t n = beats.size();
    d.history.reserve(std::min(n, HISTORY_MAX));
    size_t i = 0;
    for (JsonObject beat : beats) {
      const Status s = (Status)(beat["status"] | (int)UNKNOWN);
      const time_t when = parseUtc(beat["time"] | "");
      const int ping = beat["ping"].is<float>() ? (int)std::min(beat["ping"].as<float>() + 0.5f, 32000.0f) : -1;
      if (s != DOWN) d.downSince = 0;
      else if (!d.downSince) d.downSince = when;
      if (n - i <= HISTORY_MAX) d.history.push_back({(uint32_t)when, (int16_t)ping, s});
      if (++i == n) {
        d.status = s;
        d.ping = ping;
      }
    }
    snprintf(key, sizeof key, "%d_24", d.id);
    JsonVariant u = doc["uptimeList"][key];
    d.uptime24 = u.is<float>() ? u.as<float>() : -1;
  }
  return true;
}
