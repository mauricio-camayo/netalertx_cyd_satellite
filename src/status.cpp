#include "status.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "config.h"
#include "hubsync.h"

State st;

static const uint32_t WEATHER_REFRESH_MS = 2 * 3600 * 1000UL;
static const uint32_t WEATHER_MAX_AGE_MS = 12 * 3600 * 1000UL;  // older is not shown

long ageS(uint32_t atMs) { return atMs ? (long)((millis() - atMs) / 1000) : -1; }

// Streams the reply through a filter: the heartbeat list holds up to 100
// beats per monitor, too big to buffer whole on a board without PSRAM.
static bool getJson(const String& url, JsonDocument& doc, JsonDocument& filter) {
  HTTPClient http;
  http.useHTTP10(true);  // no chunked encoding, so the stream is the raw body
  http.setTimeout(8000);
  if (!http.begin(url)) return false;
  bool ok = false;
  if (http.GET() == HTTP_CODE_OK)
    ok = !deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  return ok;
}

void readKuma() {
  if (cfg.kumaUrl.isEmpty() || cfg.kumaSlug.isEmpty()) return;
  String base = resolveLocalUrl(cfg.kumaUrl);
  while (base.endsWith("/")) base.remove(base.length() - 1);

  JsonDocument pf, page;
  pf["publicGroupList"][0]["monitorList"][0]["id"] = true;
  pf["publicGroupList"][0]["monitorList"][0]["name"] = true;
  JsonDocument hf, beats;
  hf["heartbeatList"]["*"][0]["status"] = true;
  if (!getJson(base + "/api/status-page/" + cfg.kumaSlug, page, pf) ||
      !getJson(base + "/api/status-page/heartbeat/" + cfg.kumaSlug, beats, hf)) {
    st.kumaHave = false;
    return;
  }
  int up = 0, total = 0;
  String down;
  for (JsonObject group : page["publicGroupList"].as<JsonArray>()) {
    for (JsonObject mon : group["monitorList"].as<JsonArray>()) {
      total++;
      JsonArray list = beats["heartbeatList"][String(mon["id"].as<int>())];
      if (list.size() && list[list.size() - 1]["status"] == 1) {
        up++;
      } else if (down.isEmpty()) {
        down = mon["name"].as<String>();
      }
    }
  }
  st.kumaHave = true;
  st.kumaUp = up;
  st.kumaTotal = total;
  st.kumaDown = down;
}

void readWeather(bool force) {
  if (cfg.lat.isEmpty() || cfg.lon.isEmpty()) {
    st.wxHave = false;
    return;
  }
  if (!force && st.wxAt && millis() - st.wxAt < WEATHER_REFRESH_MS) return;
  WiFiClientSecure tls;
  tls.setInsecure();  // public, non-sensitive data; no CA bundle to keep current
  HTTPClient http;
  http.setTimeout(10000);
  String url = "https://api.open-meteo.com/v1/forecast?latitude=" + cfg.lat + "&longitude=" + cfg.lon +
               "&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,is_day,"
               "wind_speed_10m,wind_direction_10m"
               "&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset"
               "&timezone=auto&forecast_days=1";
  if (http.begin(tls, url) && http.GET() == HTTP_CODE_OK) {
    JsonDocument doc;
    if (!deserializeJson(doc, http.getString())) {
      JsonObject cur = doc["current"], day = doc["daily"];
      st.temp = cur["temperature_2m"];
      st.feels = cur["apparent_temperature"];
      st.humidity = cur["relative_humidity_2m"];
      st.wxCode = cur["weather_code"];
      st.isDay = cur["is_day"] == 1;
      st.wind = cur["wind_speed_10m"];
      st.windDir = cur["wind_direction_10m"];
      st.tmax = day["temperature_2m_max"][0];
      st.tmin = day["temperature_2m_min"][0];
      st.rainProb = day["precipitation_probability_max"][0];
      // "2026-10-28T05:50", already in the location's local time
      st.sunrise = day["sunrise"][0].as<String>().substring(11, 16);
      st.sunset = day["sunset"][0].as<String>().substring(11, 16);
      st.wxAt = millis();
      st.wxHave = true;
    }
  }
  http.end();
  if (st.wxAt && millis() - st.wxAt > WEATHER_MAX_AGE_MS) st.wxHave = false;
}
