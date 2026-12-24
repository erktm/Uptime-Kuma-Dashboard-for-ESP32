#include "netz.h"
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
static Lage lage;             // gehoert dem Netz-Task
static Lage ausgabe;          // Kopie fuer die Oberflaeche, geschuetzt durch sperre
static bool neu = false;
static SemaphoreHandle_t sperre;
static PsramAllocator psram;
static volatile bool dauertest = false;
static bool serverHatGeantwortet;  // der Server hat geantwortet, am WLAN liegt es also nicht

void netzDauertest(bool an) { dauertest = an; }

static void veroeffentliche(Verbindung v, const std::string &hinweis) {
  lage.verbindung = v;
  lage.hinweis = hinweis;
  xSemaphoreTake(sperre, portMAX_DELAY);
  ausgabe = lage;
  neu = true;
  xSemaphoreGive(sperre);
}

bool netzNeueLage(Lage &ziel) {
  xSemaphoreTake(sperre, portMAX_DELAY);
  const bool ja = neu;
  if (ja) ziel = ausgabe;
  neu = false;
  xSemaphoreGive(sperre);
  return ja;
}

static void verbinde() {
  WiFi.disconnect();
  delay(300);
  WiFi.begin(cfg.ssid.c_str(), cfg.passwort.c_str());
}

static std::string rechnername() {
  std::string s = cfg.adresse.substr(cfg.adresse.find("://") + 3);
  return s.substr(0, s.find_first_of(":/"));  // ohne Port und Pfad
}

// "" bei Erfolg, sonst der Grund in Klartext
static std::string hole(HTTPClient &http, NetworkClient &netz, NetworkClientSecure &tls, const std::string &pfad, String &antwort) {
  if (!http.begin(netz, (cfg.adresse + pfad).c_str())) return "Adresse in config.json ist ungültig";
  const int code = http.GET();
  serverHatGeantwortet = code > 0;
  std::string fehler;
  if (code == 200) {
    antwort = http.getString();
    if (antwort.isEmpty()) fehler = "Leere Antwort von " + rechnername();
  } else if (code == 403) {
    fehler = "Zugriff verweigert (403)";
  } else if (code == 404) {
    fehler = "Statusseite \"" + cfg.seite + "\" fehlt (404)";
  } else if (code > 0) {
    fehler = rechnername() + " meldet Fehler " + std::to_string(code);
  } else {
    char tlsText[100] = "";
    const int tlsCode = tls.lastError(tlsText, sizeof tlsText);
    Serial.printf("[netz] %s: HTTP %d, TLS %d %s\n", pfad.c_str(), code, tlsCode, tlsText);
    IPAddress ip;
    if (strstr(tlsText, "X509")) {
      serverHatGeantwortet = true;
      fehler = "Zertifikat von " + rechnername() + " ungültig";
    }
    else if (!WiFi.hostByName(rechnername().c_str(), ip)) fehler = rechnername() + " im DNS nicht gefunden";
    else if (WiFi.RSSI() < -75) fehler = "WLAN schwach (" + std::to_string(WiFi.RSSI()) + " dBm), keine Antwort";
    else fehler = rechnername() + " antwortet nicht";
  }
  http.end();
  return fehler;
}

static std::string abfrage(bool mitNamen) {
  NetworkClientSecure tls;
  tls.setCACert(ROOT_CAS);
  tls.setHandshakeTimeout(10);
  NetworkClient offen;  // http:// ohne Verschluesselung, nur fuer das eigene Netz gedacht
  NetworkClient &netz = cfg.adresse.rfind("https://", 0) == 0 ? tls : offen;
  HTTPClient http;
  http.setReuse(true);
  http.setConnectTimeout(5000);
  http.setTimeout(8000);
  String antwort;

  if (mitNamen) {
    std::string f = hole(http, netz, tls, "/api/status-page/" + cfg.seite, antwort);
    if (!f.empty()) return f;
    if (!leseStatusseite(antwort.c_str(), antwort.length(), lage.dienste, &psram)) return "Statusseite nicht lesbar";
    if (lage.dienste.empty()) return "Statusseite \"" + cfg.seite + "\" ist leer";
  }
  std::string f = hole(http, netz, tls, "/api/status-page/heartbeat/" + cfg.seite, antwort);
  if (!f.empty()) return f;
  if (!leseHeartbeats(antwort.c_str(), antwort.length(), lage.dienste, &psram)) return "Statusdaten nicht lesbar";
  return "";
}

static void netzTask(void *) {
  WiFi.setHostname("rack-monitor");
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  // Vorgabe ist der erste gefundene Access Point, hier soll es der staerkste sein
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  verbinde();
  configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "de.pool.ntp.org", "time.cloudflare.com");

  uint32_t ohneWlanSeit = millis(), namenVom = 0;
  int fehlschlaege = 0;
  bool wlanGemeldet = false;
  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      const uint32_t dauer = millis() - ohneWlanSeit;
      if (dauer > 15000 && !wlanGemeldet) {
        veroeffentliche(Verbindung::KEIN_WLAN, "\"" + cfg.ssid + "\" nicht verbunden");
        wlanGemeldet = true;
      }
      if (dauer > 120000) {  // der eingebaute Neuversuch haengt gelegentlich
        verbinde();
        ohneWlanSeit = millis();
      }
      delay(500);
      continue;
    }
    ohneWlanSeit = millis();
    wlanGemeldet = false;

    const bool mitNamen = lage.dienste.empty() || millis() - namenVom > 5 * 60 * 1000;
    const std::string fehler = abfrage(mitNamen);
    if (fehler.empty()) {
      if (mitNamen) namenVom = millis();
      fehlschlaege = 0;
      lage.stand = time(nullptr);
      veroeffentliche(Verbindung::OK, "");
      Serial.printf("[netz] ok, %u Dienste, WLAN %d dBm Kanal %d, Heap %u (Minimum %u), PSRAM %u\n",
                    (unsigned)lage.dienste.size(), WiFi.RSSI(), WiFi.channel(), (unsigned)ESP.getFreeHeap(),
                    (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getFreePsram());
    } else {
      Serial.printf("[netz] %s\n", fehler.c_str());
      // Ein einzelner Aussetzer ist noch kein Alarm, der zweite in Folge schon
      if (++fehlschlaege >= 2) veroeffentliche(Verbindung::KEIN_SERVER, fehler);
      // Verbunden, aber es kommt nichts durch: neu suchen, oft gibt es einen besseren Access Point
      if (fehlschlaege % 3 == 0 && !serverHatGeantwortet) verbinde();
    }
    const uint32_t pause = (fehlschlaege ? std::min(5, cfg.abfrageSekunden) : cfg.abfrageSekunden) * 1000;
    for (uint32_t t = millis(); millis() - t < (dauertest ? 1000 : pause);) delay(100);
    if (WiFi.status() != WL_CONNECTED) ohneWlanSeit = millis();
  }
}

void netzStart(const Config &c) {
  cfg = c;
  sperre = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(netzTask, "netz", 16 * 1024, nullptr, 1, nullptr, 0);
}
