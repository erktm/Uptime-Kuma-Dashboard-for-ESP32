#pragma once
// Einstellungen aus /config.json auf der SD-Karte. Ohne Hardwarezugriff.
#include <string>

struct Config {
  std::string ssid, passwort;
  std::string adresse, seite;
  int abfrageSekunden = 30;
  int helligkeit = 80;          // Prozent
  int nachtHelligkeit = 10;     // Prozent
  int nachtVon = 22 * 60 + 30;  // Minuten seit Mitternacht
  int nachtBis = 7 * 60;
  bool kopfstehend = false;
};

// Liefert "" bei Erfolg, sonst eine Meldung fuer die Anzeige
std::string leseConfig(const char *json, size_t len, Config &c);
bool istNacht(const Config &c, int minuteDesTages);
