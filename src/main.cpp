// NetAlertX WiFi satellite on a CYD (ESP32-2432S028).
//
// Every cfg.scanMin minutes: WiFi scan -> WIFICANARY checks, ARP sweep of the
// local /24, then both pushed to the NetAlertX hub through its /sync endpoint
// as a SYNC node would; then Kuma (and, every 2 h, the weather) is re-read and
// the screen redrawn. Unconfigured, it runs a setup access point instead.
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <esp_task_wdt.h>
#include <time.h>
#include "arpscan.h"
#include "canary.h"
#include "config.h"
#include "display.h"
#include "hubsync.h"
#include "i18n.h"
#include "status.h"
#include "version.h"
#include "web.h"

static const uint32_t WIFI_LOST_RESTART_MS = 5 * 60 * 1000UL;  // the board's whole recovery plan
static const int WDT_TIMEOUT_S = 120;  // longest cycle is well under a minute

static bool setupMode = false;
static DNSServer dns;
static uint32_t lastCycle = 0, lastRedraw = 0, wifiLostAt = 0;
static int shownMinute = -1;

static bool clockSet() { return time(nullptr) > 1700000000; }

static void runCycle() {
  st.busy = true;
  displayHeader();
  esp_task_wdt_reset();

  std::vector<Ap> aps = canaryScan();
  st.detections = canaryCheck(aps, cfg.trusted);
  st.apCount = aps.size();
  st.scanAt = millis();
  esp_task_wdt_reset();

  std::vector<Host> hosts;
  if (cfg.arpScan) {
    hosts = arpSweep();
    st.hostCount = hosts.size();
  }
  esp_task_wdt_reset();

  // Rows carry a UTC "created" stamp: don't push before NTP has set the clock.
  if (clockSet()) {
    int code = hubPush("WIFICANARY", "/tmp/log/plugins/last_result.WIFICANARY.log", wificanaryResult(st.detections));
    if (code == 200 && cfg.arpScan) code = hubPush("SYNC", "/tmp/api/table_devices.json", devicesJson(hosts));
    st.pushCode = code;
    if (code == 200) st.pushAt = millis();
    Serial.printf("[cycle] %d APs, %u detections, %d hosts, push %d\n", st.apCount,
                  (unsigned)st.detections.size(), st.hostCount, code);
  }
  esp_task_wdt_reset();

  readKuma();
  readWeather(false);
  st.busy = false;
  displayStatus();
}

static void startSetupMode() {
  setupMode = true;
  String ap = cfg.hostname + "-setup";
  WiFi.mode(WIFI_AP);
  WiFi.softAP(ap.c_str());
  dns.start(53, "*", WiFi.softAPIP());
  webBegin(true);
  char help[200];
  snprintf(help, sizeof(help), T().setupHelp, ap.c_str());
  displayMessage(T().setupTitle, help);
}

static void startOta() {
  ArduinoOTA.setHostname(cfg.hostname.c_str());
  if (!cfg.adminPass.isEmpty()) ArduinoOTA.setPassword(cfg.adminPass.c_str());
  ArduinoOTA.onStart([]() {
    esp_task_wdt_delete(nullptr);  // a 1.5 MB upload outlasts the watchdog
    displayMessage("OTA", "...");
  });
  ArduinoOTA.begin();
}

void setup() {
  Serial.begin(115200);
  Serial.println(FW_NAME " " FW_VERSION);
  configLoad();
  displayBegin();
  if (!configured()) return startSetupMode();

  displayMessage(cfg.nodeName, T().connecting);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(cfg.hostname.c_str());
  WiFi.setAutoReconnect(true);
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 30000) delay(250);
  if (WiFi.status() != WL_CONNECTED) {
    // Wrong password or the AP is gone: offer the setup AP for a while, then retry.
    startSetupMode();
    return;
  }
  configTzTime(cfg.tz.c_str(), "pool.ntp.org", "time.google.com");
  st.mdnsUp = MDNS.begin(cfg.hostname.c_str());
  if (st.mdnsUp) MDNS.addService("http", "tcp", 80);
  webBegin(false);
  startOta();
  esp_task_wdt_init(WDT_TIMEOUT_S, true);
  esp_task_wdt_add(nullptr);

  readWeather(true);
  readKuma();
  displayStatus();
  // First cycle once the clock is set (checked in loop), not a full period later
  lastCycle = millis() - cfg.scanMin * 60000UL + 15000;
}

void loop() {
  webLoop();
  if (setupMode) {
    dns.processNextRequest();
    // Configured but couldn't connect: retry the saved network every 10 min
    if (configured() && millis() > 10 * 60 * 1000UL) ESP.restart();
    delay(5);
    return;
  }
  esp_task_wdt_reset();
  ArduinoOTA.handle();

  if (WiFi.status() != WL_CONNECTED) {
    if (!wifiLostAt) wifiLostAt = millis();
    if (millis() - wifiLostAt > WIFI_LOST_RESTART_MS) ESP.restart();
  } else {
    wifiLostAt = 0;
  }

  bool due = millis() - lastCycle >= cfg.scanMin * 60000UL;
  if (due && WiFi.status() == WL_CONNECTED && (clockSet() || millis() > 120000)) {
    lastCycle = millis();
    runCycle();
  }

  // Refresh = a full cycle now (scan, sweep, push, Kuma), and the next
  // scheduled one a whole period later; just redraw while the clock is unset.
  if ((refreshPressed() || webRefreshRequested) && WiFi.status() == WL_CONNECTED) {
    webRefreshRequested = false;
    lastCycle = millis();
    runCycle();
  }

  // Redraw as the wall-clock minute turns, so the header time is never late;
  // every minute anyway until NTP has set the clock.
  time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  if ((clockSet() && t.tm_min != shownMinute) || (!clockSet() && millis() - lastRedraw >= 60000)) {
    shownMinute = t.tm_min;
    lastRedraw = millis();
    displayStatus();  // clock, ages and the health footer
  }
  delay(20);
}
