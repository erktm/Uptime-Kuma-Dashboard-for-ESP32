#pragma once
// Freenove FNK0104N: ST77922 (320 x 480, QSPI) mit Touch im selben Chip, quer betrieben.
#include <stdint.h>

constexpr int BREITE = 480;
constexpr int HOEHE = 320;

bool displayStart();
void displayDrehen(bool kopfstehend);
// Schreibt ein Rechteck (RGB565) an die logische Position. x, y, w und h muessen
// durch 4 teilbar sein, das verlangt der Controller.
void displayZeichne(int x, int y, int w, int h, const uint16_t *pixel);
void displayHelligkeit(int prozent);

bool touchStart();
void touchRohdaten(bool an);          // Register des Controllers mitschreiben, zur Fehlersuche
bool touchGedrueckt(int &x, int &y);  // logische Position wie bei displayZeichne
