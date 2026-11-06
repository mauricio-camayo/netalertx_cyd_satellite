#include "i18n.h"
#include "config.h"

static const Strings EN = {
    "Refresh", "Reboot", "Settings", "Save", "scanning...", "connecting to WiFi...", "no data",
    "waiting for the clock", "Devices", "max", "min", "Setup",
    "Join the WiFi network \"%s\" and open http://192.168.4.1/ to set this satellite up.",
    "Saved. Restarting...", "Rebooting...", "Scanning and refreshing (about 20 s)...", "(unchanged)",
    "Reboot the satellite?", "Updated %s ago", "never", "Feels", "Hum.", "Rain", "Wind", "Sun", "+%d more",
    "not set up",
};

static const Strings ES = {
    "Actualizar", "Reiniciar", "Configuraci\xc3\xb3n", "Guardar", "escaneando...", "conectando al WiFi...",
    "sin datos", "esperando la hora", "Equipos", "m\xc3\xa1x", "m\xc3\xadn", "Configuraci\xc3\xb3n",
    "Conectate a la red WiFi \"%s\" y abr\xc3\xad http://192.168.4.1/ para configurar este sat\xc3\xa9lite.",
    "Guardado. Reiniciando...", "Reiniciando...", "Escaneando y actualizando (unos 20 s)...", "(sin cambios)",
    "\xc2\xbfReiniciar el sat\xc3\xa9lite?", "Actualizado hace %s", "nunca", "Sens.", "Hum.", "Lluvia",
    "Viento", "Sol", "+%d m\xc3\xa1s", "sin configurar",
};

static bool es() { return cfg.locale == "es"; }

const Strings& T() { return es() ? ES : EN; }

String motorLabel(const String& m) {
  String base = m;
  base.replace("_known_device", "");
  if (base == "evil_twin") return es() ? "gemelo" : "evil twin";
  if (base == "absent_baseline_clone") return es() ? "clon s/base" : "clone";
  if (base == "duplicate_ssid_diff_vendor") return es() ? "SSID dup." : "dup. SSID";
  if (base == "security_downgrade") return "downgrade";
  if (base == "pwnagotchi_nearby") return "pwnagotchi";
  if (base == "pineapple_oui") return "pineapple";
  return base;
}

String detectionText(const Detection& d) {
  String base = d.motor, q = "\"" + d.ssid + "\"";
  base.replace("_known_device", "");
  if (base == "evil_twin") return (es() ? "Gemelo malvado de " : "Evil twin of ") + q;
  if (base == "absent_baseline_clone")
    return es() ? "Clon de " + q + " sin el AP original" : "Clone of " + q + ", real AP missing";
  if (base == "duplicate_ssid_diff_vendor")
    return es() ? q + " desde otro fabricante" : q + " from another vendor";
  if (base == "security_downgrade")
    return es() ? q + " con seguridad " + d.security : q + " downgraded to " + d.security;
  if (base == "pwnagotchi_nearby") return es() ? "Pwnagotchi cerca" : "Pwnagotchi nearby";
  if (base == "pineapple_oui") return es() ? "WiFi Pineapple cerca: " + q : "WiFi Pineapple nearby: " + q;
  return d.motor + " " + q;
}

String ageLabel(long s) {
  if (s < 0) return "-";
  if (s < 60) return String(s) + "s";
  if (s < 3600) return String(s / 60) + "m";
  if (s < 86400) return String(s / 3600) + "h";
  return String(s / 86400) + "d";
}

String ageLong(long s) {
  if (s < 0) return T().never;
  if (s < 60) return String(s) + " s";
  if (s < 3600) return String(s / 60) + " min";
  if (s < 86400) return String(s / 3600) + " h";
  return String(s / 86400) + (es() ? " d" : " d");
}

// WMO codes as Open-Meteo documents them
String weatherLabel(int c) {
  bool e = es();
  switch (c) {
    case 0: return e ? "Despejado" : "Clear";
    case 1: case 2: return e ? "Parcial nublado" : "Partly cloudy";
    case 3: return e ? "Nublado" : "Overcast";
    case 45: case 48: return e ? "Niebla" : "Fog";
    case 51: case 53: case 55: return e ? "Llovizna" : "Drizzle";
    case 56: case 57: return e ? "Llovizna helada" : "Freezing drizzle";
    case 61: case 63: case 65: return e ? "Lluvia" : "Rain";
    case 66: case 67: return e ? "Lluvia helada" : "Freezing rain";
    case 71: case 73: case 75: return e ? "Nieve" : "Snow";
    case 77: return e ? "Granizo fino" : "Snow grains";
    case 80: case 81: case 82: return e ? "Chubascos" : "Showers";
    case 85: case 86: return e ? "Chubascos de nieve" : "Snow showers";
    case 95: return e ? "Tormenta" : "Thunderstorm";
    case 96: case 99: return e ? "Tormenta y granizo" : "Storm, hail";
    default: return e ? "Sin datos" : "No data";
  }
}

String windDirLabel(float deg) {
  static const char* en[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  static const char* sp[] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};
  int i = ((int)((deg + 22.5f) / 45.0f)) % 8;
  if (i < 0) i += 8;
  return es() ? sp[i] : en[i];
}
