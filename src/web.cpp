#include "web.h"
#include <ArduinoJson.h>
#include <WebServer.h>
#include <WiFi.h>
#include "config.h"
#include "i18n.h"
#include "status.h"
#include "version.h"

volatile bool webRefreshRequested = false;
static WebServer server(80);
static bool setup_ = false;

static String esc(const String& s) {
  String o;
  o.reserve(s.length());
  for (char c : s) {
    if (c == '&') o += "&amp;";
    else if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;";
    else if (c == '"') o += "&quot;";
    else o += c;
  }
  return o;
}

// POSTs must come from our own page (Origin/Referer host == Host), so a link
// or another site can't make someone's browser reboot or reconfigure it.
static bool sameOrigin() {
  String src = server.hasHeader("Origin") ? server.header("Origin") : server.header("Referer");
  int s = src.indexOf("://");
  if (s < 0) return false;
  String host = src.substring(s + 3);
  int slash = host.indexOf('/');
  if (slash >= 0) host = host.substring(0, slash);
  return host == server.hostHeader();
}

// Settings change where data goes (hub URL, token), so they sit behind the
// admin password when one is set. Setup mode has nothing to protect yet.
static bool authorized() {
  if (setup_ || cfg.adminPass.isEmpty()) return true;
  if (server.authenticate("admin", cfg.adminPass.c_str())) return true;
  server.requestAuthentication();
  return false;
}

static const char* STYLE =
    "<meta name=viewport content='width=device-width,initial-scale=1'><style>"
    "body{font-family:sans-serif;background:#222;color:#eee;margin:0;padding:16px;max-width:560px}"
    "a{color:#6cf}table{border-collapse:collapse;width:100%}td{padding:4px 6px;border-bottom:1px solid #333}"
    ".ok{color:#4c4}.bad{color:#f55}.warn{color:#fa3}"
    "button{font-size:1rem;padding:10px 18px;border:0;border-radius:6px;cursor:pointer;margin:4px 8px 4px 0}"
    "#refresh{background:#4a4;color:#fff}#reboot{background:#d90}"
    "label{display:block;margin-top:10px;color:#aaa}input,textarea,select{width:100%;box-sizing:border-box;"
    "padding:6px;background:#111;color:#eee;border:1px solid #555;border-radius:4px}"
    "small{color:#999}</style>";

static void sendStatusPage() {
  const Strings& t = T();
  String h = "<!doctype html><html lang='" + cfg.locale + "'><head><meta charset=utf-8><title>" +
             esc(cfg.nodeName) + "</title>" + STYLE + "</head><body><h3>" + esc(cfg.nodeName) +
             "</h3><table id=rows></table><p><button id=refresh onclick=act('refresh')>" + t.refresh +
             "</button><button id=reboot onclick=\"confirm('" + t.confirmReboot + "')&&act('reboot')\">" +
             t.reboot + "</button><a href=/config>" + t.config + "</a></p><small id=msg></small>"
             "<p><small>" FW_NAME " " FW_VERSION "</small></p><script>"
             "async function load(){try{const s=await(await fetch('/status.json',{cache:'no-store'})).json();"
             "document.getElementById('rows').innerHTML=s.rows.map(r=>`<tr><td class=${r.c}>&#9679;</td><td>${r.n}"
             "</td><td>${r.d}</td></tr>`).join('')}catch(e){}}"
             "async function act(a){const m=document.getElementById('msg');try{const r=await fetch('/'+a,"
             "{method:'POST'});m.textContent=await r.text();setTimeout(load,25000)}catch(e){m.textContent='-'}}"
             "load();setInterval(load,10000)</script></body></html>";
  server.send(200, "text/html; charset=utf-8", h);
}

static void addRow(JsonArray rows, const String& name, const char* cls, const String& detail) {
  JsonObject r = rows.add<JsonObject>();
  r["n"] = esc(name);
  r["c"] = cls;
  r["d"] = esc(detail);
}

static void sendStatusJson() {
  JsonDocument doc;
  JsonArray rows = doc["rows"].to<JsonArray>();
  long staleS = cfg.scanMin * 60L * 3;
  if (!cfg.kumaUrl.isEmpty() && !cfg.kumaSlug.isEmpty()) {
    if (!st.kumaHave) addRow(rows, "Kuma", "bad", T().noData);
    else if (!st.kumaDown.isEmpty()) addRow(rows, "Kuma", "bad", st.kumaDown);
    else addRow(rows, "Kuma", "ok", String(st.kumaUp) + "/" + String(st.kumaTotal));
  }
  long pushAge = ageS(st.pushAt);
  addRow(rows, "Sync", pushAge >= 0 && pushAge < staleS ? "ok" : "bad",
         ageLabel(pushAge) + (st.pushCode && st.pushCode != 200 ? " (HTTP " + String(st.pushCode) + ")" : ""));
  long scanAge = ageS(st.scanAt);
  addRow(rows, "Canary", st.detections.empty() ? (scanAge >= 0 && scanAge < staleS ? "ok" : "warn") : "bad",
         String(st.apCount) + " APs, " + ageLabel(scanAge));
  for (const auto& d : st.detections) addRow(rows, motorLabel(d.motor), "bad", d.reason);
  if (cfg.arpScan) addRow(rows, T().devices, st.hostCount >= 0 ? "ok" : "warn", st.hostCount >= 0 ? String(st.hostCount) : "-");
  if (st.wxHave)
    addRow(rows, weatherLabel(st.wxCode), "ok",
           String(st.temp, 1) + "\xc2\xb0 (" + T().feels + " " + String(st.feels, 0) + "\xc2\xb0, " + String(st.tmin, 0) +
               "/" + String(st.tmax, 0) + "\xc2\xb0), " + T().humidity + " " + String(st.humidity) + "%, " + T().rain +
               " " + String(st.rainProb) + "%, " + T().wind + " " + String(st.wind, 0) + " km/h " +
               windDirLabel(st.windDir) + ", " + T().sun + " " + st.sunrise + "-" + st.sunset);
  addRow(rows, "WiFi", "ok", String(WiFi.RSSI()) + " dBm, " + WiFi.localIP().toString());
  uint32_t heap = ESP.getHeapSize();
  addRow(rows, "Uptime", "ok", ageLong(millis() / 1000) + ", RAM " +
         String(heap ? (int)((heap - ESP.getFreeHeap()) * 100 / heap) : 0) + "%");
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

static String field(const char* label, const char* name, const String& value, const char* type = "text",
                    const char* placeholder = "") {
  return String("<label>") + label + "</label><input name=" + name + " type=" + type + " value=\"" + esc(value) +
         "\" placeholder=\"" + placeholder + "\">";
}

// Secrets are write-only: shown blank, kept when left blank.
static String secret(const char* label, const char* name, bool isSet, const char* hint) {
  return String("<label>") + label + "</label><input name=" + name + " type=password autocomplete=off placeholder=\"" +
         (isSet ? T().unchanged : hint) + "\">";
}

static void sendConfigPage() {
  if (!authorized()) return;
  String h = "<!doctype html><html><head><meta charset=utf-8><title>" + String(T().config) + "</title>" + STYLE +
             "</head><body><h3>" + esc(cfg.nodeName) + " - " + T().config + "</h3><form method=post action=/config>";
  h += field("WiFi SSID", "wifi_ssid", cfg.wifiSsid, "text", "MyHomeWiFi");
  h += secret("WiFi password", "wifi_pass", !cfg.wifiPass.isEmpty(), "the network's password");
  h += field("Hostname (mDNS/OTA)", "hostname", cfg.hostname, "text", "cyd-satellite");
  h += field("Node name (SYNC_node_name)", "node_name", cfg.nodeName, "text", "blank = the hostname");
  h += field("Hub URL (e.g. http://netalertx-hub.local:20212)", "hub_url", cfg.hubUrl, "text",
             "http://netalertx-hub.local:20212");
  h += secret("Hub API_TOKEN", "api_token", !cfg.apiToken.isEmpty(), "same as API_TOKEN on the hub");
  h += secret("SYNC_encryption_key", "sync_key", !cfg.syncKey.isEmpty(), "same as SYNC_encryption_key on the hub");
  h += "<label>Trusted APs, one per line: SSID|BSSID|wpa2,wpa3</label><textarea name=trusted rows=4 placeholder=\"MyHomeWiFi|aa:bb:cc:dd:ee:ff|wpa2&#10;MyHomeWiFi|aa:bb:cc:dd:ee:00|wpa2,wpa3\">" +
       esc(cfg.trustedRaw) + "</textarea>";
  h += field("Minutes between scans", "scan_min", String(cfg.scanMin), "number", "5");
  h += String("<label><input type=checkbox name=arp_scan style=width:auto") + (cfg.arpScan ? " checked" : "") +
       "> ARP sweep of the local /24 (pushes the devices found)</label>";
  h += field("Uptime Kuma URL", "kuma_url", cfg.kumaUrl, "text", "http://uptime-kuma.local:3001 (blank = no Kuma row)");
  h += field("Kuma status page slug", "kuma_slug", cfg.kumaSlug, "text", "home");
  h += field("Latitude (weather)", "lat", cfg.lat, "text", "52.52 (blank = no weather)");
  h += field("Longitude (weather)", "lon", cfg.lon, "text", "13.41");
  h += field("Time zone (POSIX TZ, e.g. &lt;-05&gt;5 or CET-1CEST,M3.5.0,M10.5.0/3)", "tz", cfg.tz, "text", "UTC0");
  h += String("<label>Language</label><select name=locale><option value=en") + (cfg.locale == "es" ? "" : " selected") +
       ">English</option><option value=es" + (cfg.locale == "es" ? " selected" : "") + ">Espa&ntilde;ol</option></select>";
  h += secret("Admin password (settings page + OTA; blank = keep)", "admin_pass", !cfg.adminPass.isEmpty(),
            "blank = no password");
  h += String("<p><button id=refresh>") + T().save + "</button></p></form></body></html>";
  server.send(200, "text/html; charset=utf-8", h);
}

static void saveConfig() {
  if (!authorized()) return;
  if (!setup_ && !sameOrigin()) return server.send(403, "text/plain", "origin not allowed");
  auto keep = [](const char* name, String& target) {
    String v = server.arg(name);
    if (!v.isEmpty()) target = v;
  };
  cfg.wifiSsid = server.arg("wifi_ssid");
  keep("wifi_pass", cfg.wifiPass);
  cfg.hostname = server.arg("hostname");
  if (cfg.hostname.isEmpty()) cfg.hostname = "cyd-satellite";
  cfg.nodeName = server.arg("node_name");
  cfg.hubUrl = server.arg("hub_url");
  keep("api_token", cfg.apiToken);
  keep("sync_key", cfg.syncKey);
  cfg.trustedRaw = server.arg("trusted");
  cfg.scanMin = constrain(server.arg("scan_min").toInt(), 1, 1440);
  cfg.arpScan = server.hasArg("arp_scan");
  cfg.kumaUrl = server.arg("kuma_url");
  cfg.kumaSlug = server.arg("kuma_slug");
  cfg.lat = server.arg("lat");
  cfg.lon = server.arg("lon");
  cfg.tz = server.arg("tz");
  if (cfg.tz.isEmpty()) cfg.tz = "UTC0";
  cfg.locale = server.arg("locale") == "es" ? "es" : "en";
  keep("admin_pass", cfg.adminPass);
  configSave();
  server.send(200, "text/plain; charset=utf-8", T().saved);
  delay(500);
  ESP.restart();
}

static void action(bool reboot) {
  if (!sameOrigin()) return server.send(403, "text/plain", "origin not allowed");
  if (reboot) {
    server.send(200, "text/plain; charset=utf-8", T().rebooting);
    delay(500);
    ESP.restart();
  }
  webRefreshRequested = true;
  server.send(200, "text/plain; charset=utf-8", T().refreshing);
}

void webBegin(bool setupMode) {
  setup_ = setupMode;
  const char* headers[] = {"Origin", "Referer"};
  server.collectHeaders(headers, 2);
  server.on("/config", HTTP_GET, sendConfigPage);
  server.on("/config", HTTP_POST, saveConfig);
  if (setupMode) {
    // Every other URL lands on the settings page (captive-portal style)
    server.onNotFound([]() {
      server.sendHeader("Location", "http://192.168.4.1/config");
      server.send(302, "text/plain", "");
    });
  } else {
    server.on("/", HTTP_GET, sendStatusPage);
    server.on("/status.json", HTTP_GET, sendStatusJson);
    server.on("/refresh", HTTP_POST, []() { action(false); });
    server.on("/reboot", HTTP_POST, []() { action(true); });
    server.onNotFound([]() { server.send(404, "text/plain", "not found"); });
  }
  server.begin();
}

void webLoop() { server.handleClient(); }
