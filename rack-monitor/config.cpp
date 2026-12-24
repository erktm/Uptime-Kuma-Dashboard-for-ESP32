#include "config.h"
#include <ArduinoJson.h>
#include <algorithm>
#include <cstdio>

static int uhrzeit(const char *s, int vorgabe) {
  int h, m;
  if (!s || sscanf(s, "%d:%d", &h, &m) != 2 || h < 0 || h > 23 || m < 0 || m > 59) return vorgabe;
  return h * 60 + m;
}

std::string leseConfig(const char *json, size_t len, Config &c) {
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, json, len);
  if (err) return std::string("config.json ist kein gültiges JSON (") + err.c_str() + ")";
  c.ssid = doc["wlan"]["name"] | "";
  c.passwort = doc["wlan"]["passwort"] | "";
  if (c.ssid.empty() || c.ssid.rfind("HIER", 0) == 0) return "WLAN-Name fehlt in config.json";
  if (c.passwort.rfind("HIER", 0) == 0) return "WLAN-Passwort fehlt in config.json";
  c.adresse = doc["kuma"]["adresse"] | "";
  c.seite = doc["kuma"]["statusseite"] | "";
  while (!c.adresse.empty() && c.adresse.back() == '/') c.adresse.pop_back();
  if (c.adresse.rfind("https://", 0) != 0 && c.adresse.rfind("http://", 0) != 0)
    return "kuma.adresse muss mit http:// oder https:// beginnen";
  if (c.seite.empty()) return "kuma.statusseite fehlt in config.json";
  c.abfrageSekunden = std::clamp(doc["kuma"]["abfrage_sekunden"] | c.abfrageSekunden, 10, 600);
  c.helligkeit = std::clamp(doc["anzeige"]["helligkeit"] | c.helligkeit, 5, 100);
  c.nachtHelligkeit = std::clamp(doc["anzeige"]["nacht_helligkeit"] | c.nachtHelligkeit, 0, 100);
  c.nachtVon = uhrzeit(doc["anzeige"]["nacht_von"], c.nachtVon);
  c.nachtBis = uhrzeit(doc["anzeige"]["nacht_bis"], c.nachtBis);
  c.kopfstehend = doc["anzeige"]["kopfstehend"] | false;
  return "";
}

bool istNacht(const Config &c, int m) {
  if (c.nachtVon == c.nachtBis) return false;
  return c.nachtVon < c.nachtBis ? (m >= c.nachtVon && m < c.nachtBis) : (m >= c.nachtVon || m < c.nachtBis);
}
