#include "display.h"
#include <Arduino.h>
#include <Wire.h>
#include <driver/spi_master.h>
#include "st77922_init.h"

// Pins laut Freenove fuer den FNK0104N
static constexpr int LCD_CS = 10, LCD_SCLK = 12, LCD_D0 = 11, LCD_D1 = 13, LCD_D2 = 14, LCD_D3 = 9;
static constexpr int LCD_LICHT = 41;
static constexpr int TOUCH_SDA = 38, TOUCH_SCL = 39, TOUCH_RST = 48, TOUCH_INT = 47;
static constexpr uint8_t TOUCH_ADRESSE = 0x55;

static constexpr int PANEL_BREITE = 320, PANEL_HOEHE = 480;  // das Panel selbst steht hochkant
static constexpr size_t BLOCK = 4096;                        // Pixel je Uebertragung, durch 4 teilbar

static spi_device_handle_t spi;
static uint16_t *block;
static bool gedreht = false;

static bool sende(uint8_t opcode, uint8_t reg, const void *daten, size_t bytes, uint32_t flags) {
  spi_transaction_ext_t t = {};
  t.base.flags = SPI_TRANS_VARIABLE_CMD | SPI_TRANS_VARIABLE_ADDR | flags;
  t.base.cmd = opcode;
  t.base.addr = (uint32_t)reg << 8;
  t.command_bits = 8;
  t.address_bits = 24;
  t.base.length = bytes * 8;
  t.base.tx_buffer = bytes ? daten : nullptr;
  return spi_device_polling_transmit(spi, (spi_transaction_t *)&t) == ESP_OK;
}

static bool befehl(uint8_t reg, const uint8_t *daten, size_t n) {
  if (n) memcpy(block, daten, n);  // DMA kann nicht aus dem Flash lesen
  return sende(0x02, reg, block, n, 0);
}

bool displayStart() {
  pinMode(LCD_LICHT, OUTPUT);
  digitalWrite(LCD_LICHT, LOW);  // dunkel, bis das erste Bild steht

  block = (uint16_t *)heap_caps_malloc(BLOCK * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!block) return false;

  spi_bus_config_t bus = {};
  bus.data0_io_num = LCD_D0;
  bus.data1_io_num = LCD_D1;
  bus.data2_io_num = LCD_D2;
  bus.data3_io_num = LCD_D3;
  bus.sclk_io_num = LCD_SCLK;
  bus.data4_io_num = bus.data5_io_num = bus.data6_io_num = bus.data7_io_num = -1;
  bus.max_transfer_sz = BLOCK * 2 + 8;
  bus.flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_IOMUX_PINS | SPICOMMON_BUSFLAG_QUAD;
  if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;

  spi_device_interface_config_t geraet = {};
  geraet.mode = 0;
  geraet.clock_speed_hz = 80 * 1000 * 1000;
  geraet.spics_io_num = LCD_CS;
  geraet.flags = SPI_DEVICE_HALFDUPLEX;
  geraet.queue_size = 1;
  if (spi_bus_add_device(SPI2_HOST, &geraet, &spi) != ESP_OK) return false;

  for (const uint8_t *p = ST77922_INIT, *ende = p + sizeof ST77922_INIT; p < ende;) {
    const uint8_t reg = p[0], n = p[1], warten = p[2];
    if (!befehl(reg, p + 3, n)) return false;
    if (warten) delay(warten);
    p += 3 + n;
  }
  return true;
}

void displayDrehen(bool kopfstehend) { gedreht = kopfstehend; }

void displayZeichne(int x, int y, int w, int h, const uint16_t *pixel) {
  // Das Panel bleibt hochkant, gedreht wird beim Kopieren (wie in Freenoves Treiber).
  // Eine Panelzeile entspricht einer Spalte des quer liegenden Bilds.
  const int px = gedreht ? y : PANEL_BREITE - y - h;
  const int py = gedreht ? PANEL_HOEHE - x - w : x;
  const int ex = px + h - 1, ey = py + w - 1;
  const uint8_t spalten[] = {(uint8_t)(px >> 8), (uint8_t)px, (uint8_t)(ex >> 8), (uint8_t)ex};
  const uint8_t zeilen[] = {(uint8_t)(py >> 8), (uint8_t)py, (uint8_t)(ey >> 8), (uint8_t)ey};
  befehl(0x2A, spalten, 4);
  befehl(0x2B, zeilen, 4);

  size_t n = 0;
  for (int i = 0; i < w; i++) {
    const uint16_t *q = pixel + (gedreht ? w - 1 - i : (h - 1) * w + i);
    const int schritt = gedreht ? w : -w;
    for (int j = 0; j < h; j++, q += schritt) {
      block[n++] = __builtin_bswap16(*q);  // das Panel will das hohe Byte zuerst
      if (n == BLOCK) {
        sende(0x32, 0x3C, block, n * 2, SPI_TRANS_MODE_QIO);
        n = 0;
      }
    }
  }
  if (n) sende(0x32, 0x3C, block, n * 2, SPI_TRANS_MODE_QIO);
}

void displayHelligkeit(int prozent) {
  static int aktuell = -1;
  if (prozent == aktuell) return;
  if (aktuell < 0) ledcAttach(LCD_LICHT, 20000, 10);  // 20 kHz: kein hoerbares Pfeifen
  aktuell = prozent;
  // Quadratisch, weil das Auge Helligkeit nicht linear wahrnimmt
  ledcWrite(LCD_LICHT, prozent <= 0 ? 0 : max(4, prozent * prozent * 1023 / 10000));
}

static bool touchLies(uint16_t reg, uint8_t *puffer, size_t n) {
  Wire.beginTransmission(TOUCH_ADRESSE);
  Wire.write(reg >> 8);
  Wire.write(reg & 0xFF);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint16_t)TOUCH_ADRESSE, n) != n) return false;
  for (size_t i = 0; i < n; i++) puffer[i] = Wire.read();
  return true;
}

static bool touchBereit = false;
static uint8_t touchPunkte = 10;
static bool rohdaten = false;

void touchRohdaten(bool an) { rohdaten = an; }

bool touchStart() {
  touchBereit = false;
  Wire.begin(TOUCH_SDA, TOUCH_SCL, 100000);
  Wire.setTimeOut(20);
  pinMode(TOUCH_INT, INPUT);
  pinMode(TOUCH_RST, OUTPUT);
  digitalWrite(TOUCH_RST, LOW);
  delay(100);
  digitalWrite(TOUCH_RST, HIGH);
  delay(100);
  for (int i = 0; i < 20 && !touchBereit; i++) {  // Status 0 heisst bereit
    uint8_t status;
    touchBereit = touchLies(0x0001, &status, 1) && (status & 0x0F) == 0;
    if (!touchBereit) delay(50);
  }
  if (!touchLies(0x0009, &touchPunkte, 1) || touchPunkte < 1 || touchPunkte > 10) touchPunkte = 10;
  return touchBereit;
}

bool touchGedrueckt(int &x, int &y) {
  static int fehler = 0;
  uint8_t info = 0, punkte[70];
  // Immer alle Punkte lesen: erst mit dem letzten gibt der Controller die Meldung wieder frei
  if (!touchLies(0x0010, &info, 1) || ((info & 0x08) && !touchLies(0x0014, punkte, 7 * touchPunkte))) {
    if (++fehler >= 25) {  // eine Sekunde ohne Antwort
      fehler = 0;
      Serial.printf("[touch] antwortet nicht, Neustart %s\n", touchStart() ? "ok" : "FEHLER");
    }
    return false;
  }
  fehler = 0;
  if (rohdaten) {
    static uint32_t zuletzt = 0;
    static uint8_t vorher = 0xFF;
    if (info != vorher || (info & 0x08) || millis() - zuletzt > 5000) {
      uint8_t status = 0xFF;
      touchLies(0x0001, &status, 1);
      Serial.printf("[roh] Info %02x, Status %02x, INT %d, Punkte %d:", info, status, digitalRead(TOUCH_INT), touchPunkte);
      for (int i = 0; (info & 0x08) && i < touchPunkte; i++)
        if (punkte[i * 7]) Serial.printf(" %d=%02x%02x/%02x%02x", i, punkte[i * 7], punkte[i * 7 + 1], punkte[i * 7 + 2], punkte[i * 7 + 3]);
      Serial.println();
      zuletzt = millis();
      vorher = info;
    }
  }
  static uint32_t neuGestartet = 0;
  if ((info & 0x80) && millis() - neuGestartet > 5000) {  // RstChip: der Controller bittet um einen Neustart
    const bool ok = touchStart();
    Serial.printf("[touch] Controller verlangt Neustart: %s\n", ok ? "ok" : "FEHLER");
    neuGestartet = millis();
    return false;
  }
  if (!(info & 0x08)) return false;
  const uint8_t *punkt = nullptr;
  for (int i = 0; i < touchPunkte && !punkt; i++)
    if (punkte[i * 7] & 0x80) punkt = punkte + i * 7;
  if (!punkt) return false;
  const int px = (punkt[0] & 0x3F) << 8 | punkt[1], py = (punkt[2] & 0x3F) << 8 | punkt[3];  // hochkant wie das Panel
  x = constrain(gedreht ? PANEL_HOEHE - 1 - py : py, 0, BREITE - 1);
  y = constrain(gedreht ? px : PANEL_BREITE - 1 - px, 0, HOEHE - 1);
  return true;
}
