#pragma once
#include "config.h"
#include "kuma.h"

void clientStart(const Config &c);    // starts WiFi, the clock and polling in the background
bool clientUpdate(Snapshot &target);  // true if there is something new since the last call
void clientStressTest(bool on);       // polls every second to test memory and WiFi
