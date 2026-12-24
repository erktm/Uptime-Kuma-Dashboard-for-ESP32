#pragma once
#include "config.h"
#include "kuma.h"

void netzStart(const Config &c);   // startet WLAN, Uhr und die Abfrage im Hintergrund
bool netzNeueLage(Lage &ziel);     // true, wenn es seit dem letzten Aufruf etwas Neues gibt
void netzDauertest(bool an);       // fragt jede Sekunde ab, um Speicher und Funk zu pruefen
