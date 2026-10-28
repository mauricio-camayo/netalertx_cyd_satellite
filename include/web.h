// Web UI: status page (/), settings (/config), JSON (/status.json), and the
// Refresh / Reboot actions. In setup mode only the settings page is served.
#pragma once
#include <Arduino.h>

void webBegin(bool setupMode);
void webLoop();
// Set by the page's Refresh button; the main loop runs a cycle and clears it.
extern volatile bool webRefreshRequested;
