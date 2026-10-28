#include "hubsync.h"
#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <time.h>
#include "config.h"
#include "mbedtls/aes.h"
#include "mbedtls/base64.h"
#include "mbedtls/sha256.h"

static String utcNow() {
  time_t now = time(nullptr);
  struct tm t;
  gmtime_r(&now, &t);
  char buf[20];
  strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &t);
  return buf;
}

// The result file is '|'-separated, one row per line: keep both out of fields.
static String field(String v) {
  v.replace("|", "/");
  v.replace("\n", " ");
  v.replace("\r", " ");
  return v;
}

String wificanaryResult(const std::vector<Detection>& dets) {
  String out, now = utcNow();
  for (const auto& d : dets) {
    // primaryId|secondaryId|created|watched1..4|extra|foreignKey|helpVal1..4
    // helpVals as the plugin sets them: MAC, creates device, normal alert, present
    out += field(d.bssid) + "|" + field(d.motor) + "|" + now + "|" + field(d.reason) + "|" +
           field(d.security) + "|" + field(d.signal) + "|" + field(d.oui) + "|" + field(d.ssid) + "|" +
           field(d.bssid) + "|" + field(d.bssid) + "|1|normal|1\n";
  }
  return out;
}

// Stable per MAC, so the hub sees the same devGUID every push.
static String guidFor(const String& mac) {
  uint8_t h[32];
  mbedtls_sha256((const uint8_t*)mac.c_str(), mac.length(), h, 0);
  char buf[37];
  snprintf(buf, sizeof(buf), "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
           h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7], h[8], h[9], h[10], h[11], h[12], h[13], h[14], h[15]);
  return buf;
}

String devicesJson(const std::vector<Host>& hosts) {
  JsonDocument doc;
  JsonArray data = doc["data"].to<JsonArray>();
  String now = utcNow(), self = WiFi.macAddress();
  self.toLowerCase();
  for (const auto& h : hosts) {
    JsonObject d = data.add<JsonObject>();
    d["devMac"] = h.mac;
    d["devLastIP"] = h.ip;
    d["devName"] = h.mac == self ? cfg.nodeName : "(unknown)";
    d["devVendor"] = "";  // the hub's vendor lookup fills it in
    d["devGUID"] = guidFor(h.mac);
    d["devPresentLastScan"] = 1;
    d["devFirstConnection"] = now;
    d["devLastConnection"] = now;
    d["devSourcePlugin"] = "ARPSCAN";
  }
  String out;
  serializeJson(doc, out);
  return out;
}

static String b64(const uint8_t* in, size_t len) {
  size_t olen = 0;
  mbedtls_base64_encode(nullptr, 0, &olen, in, len);
  String out;
  out.reserve(olen);
  std::unique_ptr<uint8_t[]> buf(new uint8_t[olen]);
  mbedtls_base64_encode(buf.get(), olen, &olen, in, len);
  out.concat((const char*)buf.get(), olen);
  return out;
}

static String encrypt(const String& plain, const String& passphrase) {
  uint8_t key[32];
  mbedtls_sha256((const uint8_t*)passphrase.c_str(), passphrase.length(), key, 0);
  uint8_t iv[16], ivCopy[16];
  esp_fill_random(iv, sizeof(iv));
  memcpy(ivCopy, iv, sizeof(iv));  // mbedtls advances the IV it's given

  size_t pad = 16 - plain.length() % 16;  // PKCS#7, always 1..16 bytes
  size_t len = plain.length() + pad;
  std::unique_ptr<uint8_t[]> buf(new uint8_t[len]);
  memcpy(buf.get(), plain.c_str(), plain.length());
  memset(buf.get() + plain.length(), pad, pad);

  mbedtls_aes_context aes;
  mbedtls_aes_init(&aes);
  mbedtls_aes_setkey_enc(&aes, key, 256);
  mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_ENCRYPT, len, ivCopy, buf.get(), buf.get());
  mbedtls_aes_free(&aes);
  return b64(iv, sizeof(iv)) + b64(buf.get(), len);
}

String resolveLocalUrl(const String& url) {
  int hostStart = url.indexOf("://");
  if (hostStart < 0) return url;
  hostStart += 3;
  int hostEnd = hostStart;
  while (hostEnd < (int)url.length() && url[hostEnd] != ':' && url[hostEnd] != '/') hostEnd++;
  String host = url.substring(hostStart, hostEnd);
  if (!host.endsWith(".local")) return url;
  IPAddress ip = MDNS.queryHost(host.substring(0, host.length() - 6), 2000);
  if (ip == IPAddress()) return url;
  return url.substring(0, hostStart) + ip.toString() + url.substring(hostEnd);
}

int hubPush(const char* plugin, const char* filePath, const String& content) {
  if (cfg.hubUrl.isEmpty() || cfg.apiToken.isEmpty() || cfg.syncKey.isEmpty()) return -100;
  JsonDocument doc;
  doc["data"] = encrypt(content, cfg.syncKey);
  doc["file_path"] = filePath;
  doc["plugin"] = plugin;
  doc["node_name"] = cfg.nodeName;
  String body;
  serializeJson(doc, body);

  String base = resolveLocalUrl(cfg.hubUrl);
  while (base.endsWith("/")) base.remove(base.length() - 1);
  HTTPClient http;
  http.setTimeout(15000);
  if (!http.begin(base + "/sync")) return -101;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", "Bearer " + cfg.apiToken);
  int code = http.POST(body);
  http.end();
  return code;
}
