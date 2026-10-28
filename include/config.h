// Settings kept in NVS (namespace "cydsat"), edited from the web config page.
// Nothing site-specific is compiled in: a fresh board starts its own setup AP.
#pragma once
#include <Arduino.h>
#include <vector>

struct TrustedAp {
  String ssid;
  String bssid;               // lower case, "" = match on SSID alone
  std::vector<String> security;  // accepted: open/wep/wpa/wpa2/wpa3
};

struct Config {
  String wifiSsid, wifiPass;
  String hostname;     // mDNS / OTA name, also the default node name
  String nodeName;     // SYNC_node_name: how the hub tags this node's data
  String hubUrl;       // e.g. http://netalertx-hub.local:20212 (the hub's GraphQL/API port)
  String apiToken;     // the hub's API_TOKEN
  String syncKey;      // SYNC_encryption_key, same as the hub's
  String trustedRaw;   // one "SSID|BSSID|wpa2,wpa3" per line
  uint16_t scanMin;    // minutes between scan + push cycles
  bool arpScan;        // sweep the local /24 and push the devices found
  String kumaUrl, kumaSlug;
  String lat, lon;     // weather; blank = no weather panel
  String tz;           // POSIX TZ string, e.g. <-05>5
  String locale;       // en / es
  String adminPass;    // protects the config page and OTA; blank = open
  std::vector<TrustedAp> trusted;  // parsed from trustedRaw
};

extern Config cfg;

void configLoad();
void configSave();
bool configured();  // WiFi set: false = run the setup AP
std::vector<TrustedAp> parseTrusted(const String& raw);
