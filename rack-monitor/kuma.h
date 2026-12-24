#pragma once
// Data model and parser for the status page of Uptime Kuma. No hardware access,
// also runs in the preview on your computer.
#include <ArduinoJson.h>
#include <ctime>
#include <string>
#include <vector>

enum Status : uint8_t { DOWN = 0, UP = 1, RECHECKING = 2, MAINTENANCE = 3, UNKNOWN = 255 };

struct Check {
  uint32_t time;  // Unix time
  int16_t ping;   // ms, -1 = unknown
  uint8_t status;
};

struct Service {
  int id = 0;
  std::string name;
  Status status = UNKNOWN;
  int ping = -1;               // ms, -1 = unknown
  float uptime24 = -1;         // 0..1, -1 = unknown
  time_t downSince = 0;        // start of the current outage
  std::vector<Check> history;  // latest checks (Kuma sends 100), newest last
};

enum class Connection { START, NO_WIFI, NO_SERVER, OK };

struct Snapshot {
  Connection connection = Connection::START;
  std::string message;  // what is wrong, in plain words
  time_t updated = 0;   // last successful poll
  std::vector<Service> services;
};

// Names and order from /api/status-page/<slug>
bool parseStatusPage(const char *json, size_t len, std::vector<Service> &services, ArduinoJson::Allocator *a);
// State from /api/status-page/heartbeat/<slug>
bool parseHeartbeats(const char *json, size_t len, std::vector<Service> &services, ArduinoJson::Allocator *a);
// "2026-12-24 02:02:13.123" (UTC) to Unix time, 0 on error
time_t parseUtc(const char *s);
