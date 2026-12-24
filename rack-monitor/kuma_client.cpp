#include "kuma_client.h"
#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>
#include "root_cas.h"

struct PsramAllocator : ArduinoJson::Allocator {
  void *allocate(size_t n) override { return ps_malloc(n); }
  void deallocate(void *p) override { free(p); }
  void *reallocate(void *p, size_t n) override { return ps_realloc(p, n); }
};

static Config cfg;
static Snapshot snapshot;             // owned by the client task
static Snapshot shared;          // copy for the interface, protected by lock
static bool changed = false;
static SemaphoreHandle_t lock;
static PsramAllocator psram;
static volatile bool stressTest = false;
static bool serverAnswered;  // the server answered, so WiFi is not the problem

void clientStressTest(bool on) { stressTest = on; }

static void publish(Connection v, const std::string &message) {
  snapshot.connection = v;
  snapshot.message = message;
  xSemaphoreTake(lock, portMAX_DELAY);
  shared = snapshot;
  changed = true;
  xSemaphoreGive(lock);
}

bool clientUpdate(Snapshot &target) {
  xSemaphoreTake(lock, portMAX_DELAY);
  const bool yes = changed;
  if (yes) target = shared;
  changed = false;
  xSemaphoreGive(lock);
  return yes;
}

static void connectWifi() {
  WiFi.disconnect();
  delay(300);
  WiFi.begin(cfg.ssid.c_str(), cfg.password.c_str());
}

static std::string hostname() {
  std::string s = cfg.url.substr(cfg.url.find("://") + 3);
  return s.substr(0, s.find_first_of(":/"));  // without port and path
}

// "" on success, otherwise the reason in plain words
static std::string fetch(HTTPClient &http, NetworkClient &client, NetworkClientSecure &tls, const std::string &path, String &body) {
  if (!http.begin(client, (cfg.url + path).c_str())) return "The url in config.json is invalid";
  const int code = http.GET();
  serverAnswered = code > 0;
  std::string error;
  if (code == 200) {
    body = http.getString();
    if (body.isEmpty()) error = "Empty answer from " + hostname();
  } else if (code == 403) {
    error = "Access denied (403)";
  } else if (code == 404) {
    error = "Status page \"" + cfg.statusPage + "\" not found (404)";
  } else if (code > 0) {
    error = hostname() + " returned error " + std::to_string(code);
  } else {
    char tlsMessage[100] = "";
    const int tlsCode = tls.lastError(tlsMessage, sizeof tlsMessage);
    Serial.printf("[client] %s: HTTP %d, TLS %d %s\n", path.c_str(), code, tlsCode, tlsMessage);
    IPAddress ip;
    if (strstr(tlsMessage, "X509")) {
      serverAnswered = true;
      error = "Certificate not trusted: " + hostname();
    } else if (!WiFi.hostByName(hostname().c_str(), ip)) error = hostname() + " not found in DNS";
    else if (WiFi.RSSI() < -75) error = "Weak WiFi (" + std::to_string(WiFi.RSSI()) + " dBm), no answer";
    else error = "No answer from " + hostname();
  }
  http.end();
  return error;
}

static std::string poll(bool withNames) {
  NetworkClientSecure tls;
  tls.setCACert(ROOT_CAS);
  tls.setHandshakeTimeout(10);
  NetworkClient plain;  // http:// without encryption, only meant for your own network
  NetworkClient &client = cfg.url.rfind("https://", 0) == 0 ? tls : plain;
  HTTPClient http;
  http.setReuse(true);
  http.setConnectTimeout(5000);
  http.setTimeout(8000);
  String body;

  if (withNames) {
    std::string f = fetch(http, client, tls, "/api/status-page/" + cfg.statusPage, body);
    if (!f.empty()) return f;
    if (!parseStatusPage(body.c_str(), body.length(), snapshot.services, &psram)) return "Can't read the status page";
    if (snapshot.services.empty()) return "Status page \"" + cfg.statusPage + "\" is empty";
  }
  std::string f = fetch(http, client, tls, "/api/status-page/heartbeat/" + cfg.statusPage, body);
  if (!f.empty()) return f;
  if (!parseHeartbeats(body.c_str(), body.length(), snapshot.services, &psram)) return "Can't read the status data";
  return "";
}

static void clientTask(void *) {
  WiFi.setHostname("rack-monitor");
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  // By default the first access point found is used, we want the strongest one
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  connectWifi();
  configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "de.pool.ntp.org", "time.cloudflare.com");

  uint32_t offlineSince = millis(), namesFrom = 0;
  int failures = 0;
  bool wifiReported = false;
  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      const uint32_t duration = millis() - offlineSince;
      if (duration > 15000 && !wifiReported) {
        publish(Connection::NO_WIFI, "\"" + cfg.ssid + "\" not connected");
        wifiReported = true;
      }
      if (duration > 120000) {  // the built-in reconnect gets stuck now and then
        connectWifi();
        offlineSince = millis();
      }
      delay(500);
      continue;
    }
    offlineSince = millis();
    wifiReported = false;

    const bool withNames = snapshot.services.empty() || millis() - namesFrom > 5 * 60 * 1000;
    const std::string error = poll(withNames);
    if (error.empty()) {
      if (withNames) namesFrom = millis();
      failures = 0;
      snapshot.updated = time(nullptr);
      publish(Connection::OK, "");
      Serial.printf("[client] ok, %u services, WiFi %d dBm channel %d, heap %u (minimum %u), PSRAM %u\n",
                    (unsigned)snapshot.services.size(), WiFi.RSSI(), WiFi.channel(), (unsigned)ESP.getFreeHeap(),
                    (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getFreePsram());
    } else {
      Serial.printf("[client] %s\n", error.c_str());
      // A single failure is not an alarm yet, the second in a row is
      if (++failures >= 2) publish(Connection::NO_SERVER, error);
      // Connected, but nothing gets through: search again, there is often a better access point
      if (failures % 3 == 0 && !serverAnswered) connectWifi();
    }
    const uint32_t wait = (failures ? std::min(5, cfg.pollSeconds) : cfg.pollSeconds) * 1000;
    for (uint32_t t = millis(); millis() - t < (stressTest ? 1000 : wait);) delay(100);
    if (WiFi.status() != WL_CONNECTED) offlineSince = millis();
  }
}

void clientStart(const Config &c) {
  cfg = c;
  lock = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(clientTask, "client", 16 * 1024, nullptr, 1, nullptr, 0);
}
