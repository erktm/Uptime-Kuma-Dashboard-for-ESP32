#pragma once
// Settings from /config.json on the SD card. No hardware access.
#include <string>

struct Config {
  std::string ssid, password;
  std::string url, statusPage;
  int pollSeconds = 30;
  int brightness = 80;           // percent
  int nightBrightness = 10;      // percent
  int nightFrom = 22 * 60 + 30;  // minutes since midnight
  int nightTo = 7 * 60;
  bool upsideDown = false;
};

// Returns "" on success, otherwise a message for the display
std::string parseConfig(const char *json, size_t len, Config &c);
bool isNight(const Config &c, int minuteOfDay);
