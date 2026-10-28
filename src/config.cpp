#include "config.h"
#include <Preferences.h>

Config cfg;

static const char* NS = "cydsat";

static String normMac(String mac) {
  mac.trim();
  mac.toLowerCase();
  mac.replace('-', ':');
  return mac;
}

std::vector<TrustedAp> parseTrusted(const String& raw) {
  std::vector<TrustedAp> out;
  int start = 0;
  while (start <= (int)raw.length()) {
    int end = raw.indexOf('\n', start);
    if (end < 0) end = raw.length();
    String line = raw.substring(start, end);
    start = end + 1;
    line.trim();
    if (line.isEmpty() || line.startsWith("#")) continue;
    int p1 = line.indexOf('|');
    int p2 = p1 < 0 ? -1 : line.indexOf('|', p1 + 1);
    TrustedAp t;
    t.ssid = p1 < 0 ? line : line.substring(0, p1);
    t.bssid = p1 < 0 ? "" : normMac(p2 < 0 ? line.substring(p1 + 1) : line.substring(p1 + 1, p2));
    String sec = p2 < 0 ? "" : line.substring(p2 + 1);
    sec.toLowerCase();
    int s = 0;
    while (s <= (int)sec.length()) {
      int e = sec.indexOf(',', s);
      if (e < 0) e = sec.length();
      String v = sec.substring(s, e);
      v.trim();
      if (!v.isEmpty()) t.security.push_back(v);
      s = e + 1;
    }
    // Same fallback as the WIFICANARY plugin for a blank security list
    if (t.security.empty()) t.security.push_back("wpa2");
    if (!t.ssid.isEmpty()) out.push_back(t);
  }
  return out;
}

void configLoad() {
  Preferences p;
  p.begin(NS, true);
  cfg.wifiSsid = p.getString("wifi_ssid", "");
  cfg.wifiPass = p.getString("wifi_pass", "");
  cfg.hostname = p.getString("hostname", "cyd-satellite");
  cfg.nodeName = p.getString("node_name", "");
  cfg.hubUrl = p.getString("hub_url", "");
  cfg.apiToken = p.getString("api_token", "");
  cfg.syncKey = p.getString("sync_key", "");
  cfg.trustedRaw = p.getString("trusted", "");
  cfg.scanMin = p.getUShort("scan_min", 5);
  cfg.arpScan = p.getBool("arp_scan", true);
  cfg.kumaUrl = p.getString("kuma_url", "");
  cfg.kumaSlug = p.getString("kuma_slug", "");
  cfg.lat = p.getString("lat", "");
  cfg.lon = p.getString("lon", "");
  cfg.tz = p.getString("tz", "UTC0");
  cfg.locale = p.getString("locale", "en");
  cfg.adminPass = p.getString("admin_pass", "");
  p.end();
  if (cfg.nodeName.isEmpty()) cfg.nodeName = cfg.hostname;
  if (cfg.scanMin < 1) cfg.scanMin = 1;
  cfg.trusted = parseTrusted(cfg.trustedRaw);
}

void configSave() {
  Preferences p;
  p.begin(NS, false);
  p.putString("wifi_ssid", cfg.wifiSsid);
  p.putString("wifi_pass", cfg.wifiPass);
  p.putString("hostname", cfg.hostname);
  p.putString("node_name", cfg.nodeName);
  p.putString("hub_url", cfg.hubUrl);
  p.putString("api_token", cfg.apiToken);
  p.putString("sync_key", cfg.syncKey);
  p.putString("trusted", cfg.trustedRaw);
  p.putUShort("scan_min", cfg.scanMin);
  p.putBool("arp_scan", cfg.arpScan);
  p.putString("kuma_url", cfg.kumaUrl);
  p.putString("kuma_slug", cfg.kumaSlug);
  p.putString("lat", cfg.lat);
  p.putString("lon", cfg.lon);
  p.putString("tz", cfg.tz);
  p.putString("locale", cfg.locale);
  p.putString("admin_pass", cfg.adminPass);
  p.end();
}

bool configured() { return !cfg.wifiSsid.isEmpty(); }
