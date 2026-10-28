// Push to the NetAlertX hub the way its SYNC plugin does from a node
// (server/plugins/sync/sync.py send_data()): AES-256-CBC with
// key = SHA-256(SYNC_encryption_key), payload = base64(IV) + base64(ciphertext),
// POSTed as {data, file_path, plugin, node_name} to <hub>/sync with the
// hub's API token as a Bearer token.
#pragma once
#include <Arduino.h>
#include <vector>
#include "arpscan.h"
#include "canary.h"

// WIFICANARY rows in the plugin's last_result format (13 '|' columns).
String wificanaryResult(const std::vector<Detection>& dets);
// {"data":[...]} like the node's table_devices.json, present devices only.
String devicesJson(const std::vector<Host>& hosts);

// HTTP status from the hub (200 = stored), or a negative HTTPClient error.
int hubPush(const char* plugin, const char* filePath, const String& content);

// "http://name.local:port" -> "http://<ip>:port": the ESP32's DNS doesn't do mDNS.
String resolveLocalUrl(const String& url);
