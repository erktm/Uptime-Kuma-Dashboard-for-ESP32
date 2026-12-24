#include "display.h"
#include <Arduino.h>
#include <Wire.h>
#include <driver/spi_master.h>
#include "st77922_init.h"

// Pins for the FNK0104N according to Freenove
static constexpr int LCD_CS = 10, LCD_SCLK = 12, LCD_D0 = 11, LCD_D1 = 13, LCD_D2 = 14, LCD_D3 = 9;
static constexpr int LCD_BACKLIGHT = 41;
static constexpr int TOUCH_SDA = 38, TOUCH_SCL = 39, TOUCH_RST = 48, TOUCH_INT = 47;
static constexpr uint8_t TOUCH_ADDRESS = 0x55;

static constexpr int PANEL_W = 320, PANEL_H = 480;  // the panel itself is in portrait
static constexpr size_t CHUNK = 4096;                        // pixels per transfer, divisible by 4

static spi_device_handle_t spi;
static uint16_t *chunk;
static bool rotated = false;

static bool send(uint8_t opcode, uint8_t reg, const void *data, size_t bytes, uint32_t flags) {
  spi_transaction_ext_t t = {};
  t.base.flags = SPI_TRANS_VARIABLE_CMD | SPI_TRANS_VARIABLE_ADDR | flags;
  t.base.cmd = opcode;
  t.base.addr = (uint32_t)reg << 8;
  t.command_bits = 8;
  t.address_bits = 24;
  t.base.length = bytes * 8;
  t.base.tx_buffer = bytes ? data : nullptr;
  return spi_device_polling_transmit(spi, (spi_transaction_t *)&t) == ESP_OK;
}

static bool command(uint8_t reg, const uint8_t *data, size_t n) {
  if (n) memcpy(chunk, data, n);  // DMA can't read from flash
  return send(0x02, reg, chunk, n, 0);
}

bool displayStart() {
  pinMode(LCD_BACKLIGHT, OUTPUT);
  digitalWrite(LCD_BACKLIGHT, LOW);  // dark until the first picture is ready

  chunk = (uint16_t *)heap_caps_malloc(CHUNK * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!chunk) return false;

  spi_bus_config_t bus = {};
  bus.data0_io_num = LCD_D0;
  bus.data1_io_num = LCD_D1;
  bus.data2_io_num = LCD_D2;
  bus.data3_io_num = LCD_D3;
  bus.sclk_io_num = LCD_SCLK;
  bus.data4_io_num = bus.data5_io_num = bus.data6_io_num = bus.data7_io_num = -1;
  bus.max_transfer_sz = CHUNK * 2 + 8;
  bus.flags = SPICOMMON_BUSFLAG_MASTER | SPICOMMON_BUSFLAG_IOMUX_PINS | SPICOMMON_BUSFLAG_QUAD;
  if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;

  spi_device_interface_config_t device = {};
  device.mode = 0;
  device.clock_speed_hz = 80 * 1000 * 1000;
  device.spics_io_num = LCD_CS;
  device.flags = SPI_DEVICE_HALFDUPLEX;
  device.queue_size = 1;
  if (spi_bus_add_device(SPI2_HOST, &device, &spi) != ESP_OK) return false;

  for (const uint8_t *p = ST77922_INIT, *end = p + sizeof ST77922_INIT; p < end;) {
    const uint8_t reg = p[0], n = p[1], wait = p[2];
    if (!command(reg, p + 3, n)) return false;
    if (wait) delay(wait);
    p += 3 + n;
  }
  return true;
}

void displayRotate(bool upsideDown) { rotated = upsideDown; }

void displayDraw(int x, int y, int w, int h, const uint16_t *pixels) {
  // The panel stays in portrait, the picture is rotated while copying (as in Freenove's driver).
  // One panel row is one column of the landscape picture.
  const int px = rotated ? y : PANEL_W - y - h;
  const int py = rotated ? PANEL_H - x - w : x;
  const int ex = px + h - 1, ey = py + w - 1;
  const uint8_t columns[] = {(uint8_t)(px >> 8), (uint8_t)px, (uint8_t)(ex >> 8), (uint8_t)ex};
  const uint8_t rows[] = {(uint8_t)(py >> 8), (uint8_t)py, (uint8_t)(ey >> 8), (uint8_t)ey};
  command(0x2A, columns, 4);
  command(0x2B, rows, 4);

  size_t n = 0;
  for (int i = 0; i < w; i++) {
    const uint16_t *q = pixels + (rotated ? w - 1 - i : (h - 1) * w + i);
    const int step = rotated ? w : -w;
    for (int j = 0; j < h; j++, q += step) {
      chunk[n++] = __builtin_bswap16(*q);  // the panel wants the high byte first
      if (n == CHUNK) {
        send(0x32, 0x3C, chunk, n * 2, SPI_TRANS_MODE_QIO);
        n = 0;
      }
    }
  }
  if (n) send(0x32, 0x3C, chunk, n * 2, SPI_TRANS_MODE_QIO);
}

void displayBrightness(int percent) {
  static int current = -1;
  if (percent == current) return;
  if (current < 0) ledcAttach(LCD_BACKLIGHT, 20000, 10);  // 20 kHz: no audible whine
  current = percent;
  // Quadratic, because the eye does not perceive brightness linearly
  ledcWrite(LCD_BACKLIGHT, percent <= 0 ? 0 : max(4, percent * percent * 1023 / 10000));
}

static bool touchRead(uint16_t reg, uint8_t *buffer, size_t n) {
  Wire.beginTransmission(TOUCH_ADDRESS);
  Wire.write(reg >> 8);
  Wire.write(reg & 0xFF);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint16_t)TOUCH_ADDRESS, n) != n) return false;
  for (size_t i = 0; i < n; i++) buffer[i] = Wire.read();
  return true;
}

static bool touchReady = false;
static uint8_t touchPoints = 10;
static bool rawLog = false;

void touchRawLog(bool on) { rawLog = on; }

bool touchStart() {
  touchReady = false;
  Wire.begin(TOUCH_SDA, TOUCH_SCL, 100000);
  Wire.setTimeOut(20);
  pinMode(TOUCH_INT, INPUT);
  pinMode(TOUCH_RST, OUTPUT);
  digitalWrite(TOUCH_RST, LOW);
  delay(100);
  digitalWrite(TOUCH_RST, HIGH);
  delay(100);
  for (int i = 0; i < 20 && !touchReady; i++) {  // status 0 means ready
    uint8_t status;
    touchReady = touchRead(0x0001, &status, 1) && (status & 0x0F) == 0;
    if (!touchReady) delay(50);
  }
  if (!touchRead(0x0009, &touchPoints, 1) || touchPoints < 1 || touchPoints > 10) touchPoints = 10;
  return touchReady;
}

bool touchPressed(int &x, int &y) {
  static int errors = 0;
  uint8_t info = 0, points[70];
  // Always read all points: the controller only releases the report after the last one
  if (!touchRead(0x0010, &info, 1) || ((info & 0x08) && !touchRead(0x0014, points, 7 * touchPoints))) {
    if (++errors >= 25) {  // one second without an answer
      errors = 0;
      Serial.printf("[touch] no answer, restart %s\n", touchStart() ? "ok" : "FAILED");
    }
    return false;
  }
  errors = 0;
  if (rawLog) {
    static uint32_t lastLog = 0;
    static uint8_t previous = 0xFF;
    if (info != previous || (info & 0x08) || millis() - lastLog > 5000) {
      uint8_t status = 0xFF;
      touchRead(0x0001, &status, 1);
      Serial.printf("[raw] info %02x, status %02x, INT %d, points %d:", info, status, digitalRead(TOUCH_INT), touchPoints);
      for (int i = 0; (info & 0x08) && i < touchPoints; i++)
        if (points[i * 7]) Serial.printf(" %d=%02x%02x/%02x%02x", i, points[i * 7], points[i * 7 + 1], points[i * 7 + 2], points[i * 7 + 3]);
      Serial.println();
      lastLog = millis();
      previous = info;
    }
  }
  static uint32_t lastRestart = 0;
  if ((info & 0x80) && millis() - lastRestart > 5000) {  // RstChip: the controller asks for a restart
    const bool ok = touchStart();
    Serial.printf("[touch] controller asked for a restart: %s\n", ok ? "ok" : "FAILED");
    lastRestart = millis();
    return false;
  }
  if (!(info & 0x08)) return false;
  const uint8_t *point = nullptr;
  for (int i = 0; i < touchPoints && !point; i++)
    if (points[i * 7] & 0x80) point = points + i * 7;
  if (!point) return false;
  const int px = (point[0] & 0x3F) << 8 | point[1], py = (point[2] & 0x3F) << 8 | point[3];  // portrait like the panel
  x = constrain(rotated ? PANEL_H - 1 - py : py, 0, SCREEN_W - 1);
  y = constrain(rotated ? px : PANEL_W - 1 - px, 0, SCREEN_H - 1);
  return true;
}
