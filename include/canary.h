// WiFi scan + the scan-based checks of NetAlertX's WIFICANARY plugin
// (server/plugins/wificanary/script.py), ported as-is so the hub gets the
// same motors and reasons a Linux node would send.
#pragma once
#include <Arduino.h>
#include <vector>
#include "config.h"

struct Ap {
  String bssid, ssid, security, oui;
  int rssi;
};

struct Detection {
  String bssid, ssid, motor, reason, security, signal, oui;
};

// Scans (blocking, a few seconds; the station link stays up) and returns the
// visible APs with an SSID, like the plugin's parse_iw_scan().
std::vector<Ap> canaryScan();
std::vector<Detection> canaryCheck(const std::vector<Ap>& aps, const std::vector<TrustedAp>& trusted);
