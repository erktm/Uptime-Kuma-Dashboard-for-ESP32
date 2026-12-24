#pragma once
// Datenmodell und Auswertung der Statusseite von Uptime Kuma. Ohne Hardwarezugriff,
// laeuft auch in der Vorschau auf dem Mac.
#include <ArduinoJson.h>
#include <ctime>
#include <string>
#include <vector>

enum Status : uint8_t { AUS = 0, AN = 1, PRUEFT = 2, WARTUNG = 3, UNBEKANNT = 255 };

struct Pruefung {
  uint32_t zeit;     // Unixzeit
  int16_t ping;      // ms, -1 = keine Angabe
  uint8_t status;
};

struct Dienst {
  int id = 0;
  std::string name;
  Status status = UNBEKANNT;
  int ping = -1;               // ms, -1 = keine Angabe
  float verfuegbar24 = -1;     // Anteil 0..1, -1 = keine Angabe
  time_t gestoertSeit = 0;     // Beginn der laufenden Stoerung
  std::vector<Pruefung> verlauf;  // letzte Pruefungen (Kuma liefert 100), neueste zuletzt
};

enum class Verbindung { START, KEIN_WLAN, KEIN_SERVER, FEHLER, OK };

struct Lage {
  Verbindung verbindung = Verbindung::START;
  std::string hinweis;         // Klartext zur Stoerung oder zum Startvorgang
  time_t stand = 0;            // letzte erfolgreiche Abfrage
  std::vector<Dienst> dienste;
};

// Namen und Reihenfolge aus /api/status-page/<seite>
bool leseStatusseite(const char *json, size_t len, std::vector<Dienst> &dienste, ArduinoJson::Allocator *a);
// Zustand aus /api/status-page/heartbeat/<seite>
bool leseHeartbeats(const char *json, size_t len, std::vector<Dienst> &dienste, ArduinoJson::Allocator *a);
// "2026-12-24 02:02:13.123" (UTC) nach Unixzeit, 0 bei Fehler
time_t zeitAusUtc(const char *s);
