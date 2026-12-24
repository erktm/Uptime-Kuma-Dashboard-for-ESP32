#pragma once
// Oberflaeche mit LVGL, 480 x 320. Ohne Hardwarezugriff, laeuft auch in der Vorschau.
#include "kuma.h"

void uiStart();
void uiMeldung(const char *titel, const char *text);  // ganzseitig: Start und Einrichtung
void uiLage(const Lage &lage);
void uiUhr(time_t jetzt);   // jede Sekunde, blaettert auch
void uiAntippen(int x, int y);  // Kachel oeffnet die Historie, sonst zurueck oder blaettern
int uiGeoeffnet();          // Id des Dienstes in der Historie, -1 = Homebildschirm
bool uiStoerung();          // true, wenn etwas Aufmerksamkeit braucht
