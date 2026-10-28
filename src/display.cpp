#include "display.h"
#include <SPI.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <XPT2046_Touchscreen.h>
#include <time.h>
#include "config.h"
#include "i18n.h"
#include "meteocons24pt7b.h"
#include "status.h"

static TFT_eSPI tft;
static SPIClass touchSPI(VSPI);
static XPT2046_Touchscreen touch(TOUCH_CS, TOUCH_IRQ);
static const int RAW_MIN = 200, RAW_MAX = 3700;  // touch calibration, as in the usual CYD

static const uint16_t BG = TFT_BLACK, FG = TFT_WHITE, DIM = 0x8410, BAR = 0x2124, BTN = 0x2A69;
static const uint16_t C_OK = 0x07E0, C_BAD = 0xF800, C_WARN = 0xFD20;

static const int HEADER_H = 22, FOOTER_Y = 188;
static const int LEFT_W = 122, RIGHT_X = 126;
static const int BTN_X = 4, BTN_Y = 194, BTN_W = 118, BTN_H = 40;

// The built-in fonts are ASCII only: drop the accents of the Spanish strings.
static String ascii(String s) {
  const char* pairs[][2] = {{"\xc3\xa1", "a"}, {"\xc3\xa9", "e"}, {"\xc3\xad", "i"}, {"\xc3\xb3", "o"},
                            {"\xc3\xba", "u"}, {"\xc3\xb1", "n"}, {"\xc3\x81", "A"}, {"\xc3\x89", "E"},
                            {"\xc3\x8d", "I"}, {"\xc3\x93", "O"}, {"\xc3\x9a", "U"}, {"\xc3\x91", "N"},
                            {"\xc2\xbf", ""},  {"\xc2\xa1", ""}};
  for (auto& p : pairs) s.replace(p[0], p[1]);
  return s;
}

// Cut to fit maxW pixels in font, with "..." when cut.
static String fit(String s, int maxW, int font) {
  s = ascii(s);
  if (tft.textWidth(s, font) <= maxW) return s;
  while (s.length() > 1 && tft.textWidth(s + "...", font) > maxW) s.remove(s.length() - 1);
  return s + "...";
}

// Word wrap into at most maxLines lines of maxW pixels; the last one is cut with "...".
static std::vector<String> wrap(const String& text, int maxW, int font, int maxLines) {
  std::vector<String> lines;
  String rest = ascii(text);
  rest.trim();
  while (!rest.isEmpty() && (int)lines.size() < maxLines) {
    if ((int)lines.size() == maxLines - 1 || tft.textWidth(rest, font) <= maxW) {
      lines.push_back(fit(rest, maxW, font));
      break;
    }
    int cut = -1;
    for (int i = 0; i < (int)rest.length(); i++)
      if (rest[i] == ' ' && tft.textWidth(rest.substring(0, i), font) <= maxW) cut = i;
    if (cut <= 0) {  // one long word: hard cut
      cut = 1;
      while (cut < (int)rest.length() && tft.textWidth(rest.substring(0, cut + 1), font) <= maxW) cut++;
    }
    lines.push_back(rest.substring(0, cut));
    rest = rest.substring(cut);
    rest.trim();
  }
  return lines;
}

// Text where '~' stands for a degree sign (no such glyph in the built-in fonts).
static int degWidth(const String& s, int font) {
  int w = 0, n = 0, start = 0;
  for (int i = 0; i <= (int)s.length(); i++) {
    if (i == (int)s.length() || s[i] == '~') {
      w += tft.textWidth(s.substring(start, i), font);
      if (i < (int)s.length()) n++;
      start = i + 1;
    }
  }
  return w + n * 6;
}

// Draws s top-left at (x, y); returns the x after it.
static int drawDeg(const String& s, int x, int y, int font, uint16_t color) {
  tft.setTextColor(color, BG);
  tft.setTextDatum(TL_DATUM);
  int start = 0;
  for (int i = 0; i <= (int)s.length(); i++) {
    if (i == (int)s.length() || s[i] == '~') {
      String part = s.substring(start, i);
      tft.drawString(part, x, y, font);
      x += tft.textWidth(part, font);
      if (i < (int)s.length()) {
        tft.drawCircle(x + 3, y + 3, 2, color);
        x += 6;
      }
      start = i + 1;
    }
  }
  return x;
}

static void drawDegCentered(const String& s, int cx, int y, int font, uint16_t color) {
  drawDeg(s, cx - degWidth(s, font) / 2, y, font, color);
}

// WMO weather code -> Meteocons glyph (same table as the T5s dashboard; the
// font only has outline night variants for clear and partly cloudy).
static char meteocon(int code, bool day) {
  switch (code) {
    case 0: return day ? 'B' : 'C';
    case 1: case 2: return day ? 'H' : '4';
    case 3: return 'Y';
    case 45: case 48: return 'M';
    case 51: case 53: case 55: case 56: case 57: return 'R';
    case 61: case 63: case 65: case 66: case 67: return 'Q';
    case 71: case 73: case 75: case 77: case 85: case 86: return 'W';
    case 80: case 81: case 82: return 'R';
    case 95: case 96: case 99: return 'P';
    default: return ')';
  }
}

void setLed(bool alert) {
  // active low; only red, and only for an alert, so it isn't a night light
  digitalWrite(LED_R, alert ? LOW : HIGH);
  digitalWrite(LED_G, HIGH);
  digitalWrite(LED_B, HIGH);
}

void displayBegin() {
  pinMode(LED_R, OUTPUT);
  pinMode(LED_G, OUTPUT);
  pinMode(LED_B, OUTPUT);
  setLed(false);
  tft.init();
  tft.setRotation(1);
  tft.fillScreen(BG);
  touchSPI.begin(TOUCH_CLK, TOUCH_MISO, TOUCH_MOSI, TOUCH_CS);
  touch.begin(touchSPI);
  touch.setRotation(1);
}

void displayMessage(const String& title, const String& body) {
  tft.fillScreen(BG);
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(FG, BG);
  tft.drawString(ascii(title), 10, 10, 4);
  int y = 50;
  for (const String& line : wrap(body, 300, 2, 8)) {
    tft.drawString(line, 10, y, 2);
    y += 20;
  }
}

static String clockText() {
  time_t now = time(nullptr);
  if (now < 1700000000) return T().noTime;
  struct tm t;
  localtime_r(&now, &t);
  static const char* dEn[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  static const char* dEs[] = {"dom", "lun", "mar", "mie", "jue", "vie", "sab"};
  static const char* mEn[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  static const char* mEs[] = {"ene", "feb", "mar", "abr", "may", "jun", "jul", "ago", "sep", "oct", "nov", "dic"};
  bool es = cfg.locale == "es";
  char buf[32];
  snprintf(buf, sizeof(buf), "%s %d %s  %02d:%02d", es ? dEs[t.tm_wday] : dEn[t.tm_wday], t.tm_mday,
           es ? mEs[t.tm_mon] : mEn[t.tm_mon], t.tm_hour, t.tm_min);
  return buf;
}

void displayHeader() {
  tft.fillRect(0, 0, 320, HEADER_H, BAR);
  tft.setTextColor(FG, BAR);
  tft.setTextDatum(ML_DATUM);
  tft.drawString(fit(cfg.nodeName, 140, 2), 6, HEADER_H / 2, 2);
  tft.setTextDatum(MR_DATUM);
  tft.drawString(ascii(st.busy ? String(T().scanning) : clockText()), 314, HEADER_H / 2, 2);
}

static void drawWeather() {
  tft.fillRect(0, HEADER_H, LEFT_W, FOOTER_Y - HEADER_H, BG);
  if (!st.wxHave) {
    if (!cfg.lat.isEmpty()) {
      tft.setTextColor(DIM, BG);
      tft.setTextDatum(MC_DATUM);
      tft.drawString(ascii(T().noData), LEFT_W / 2, 100, 2);
    }
    return;
  }
  // icon left, temperature right
  tft.setTextColor(FG, BG);
  tft.setFreeFont(&meteocons24pt7b);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(String(meteocon(st.wxCode, st.isDay)), 32, 50);
  tft.setTextFont(1);  // back from the free font
  tft.setTextDatum(MR_DATUM);
  tft.drawString(String((int)lround(st.temp)), 108, 52, 6);
  tft.drawCircle(114, 34, 4, FG);
  tft.drawCircle(114, 34, 3, FG);

  tft.setTextColor(FG, BG);
  tft.setTextDatum(TC_DATUM);
  tft.drawString(fit(weatherLabel(st.wxCode), LEFT_W - 6, 2), LEFT_W / 2, 80, 2);
  drawDegCentered(ascii(String(T().max) + " " + String((int)lround(st.tmax)) + "~ " + T().min + " " +
                        String((int)lround(st.tmin)) + "~"),
                  LEFT_W / 2, 97, 2, DIM);

  // label / value table
  struct Line {
    const char* label;
    String value;
  } lines[] = {
      {T().feels, String((int)lround(st.feels)) + "~"},
      {T().humidity, String(st.humidity) + "%"},
      {T().rain, String(st.rainProb) + "%"},
      {T().wind, String((int)lround(st.wind)) + " " + windDirLabel(st.windDir)},
      {T().sun, st.sunrise + "-" + st.sunset},
  };
  int y = 116;
  for (auto& l : lines) {
    tft.setTextColor(DIM, BG);
    tft.setTextDatum(TL_DATUM);
    tft.drawString(ascii(l.label), 6, y, 2);
    drawDeg(l.value, LEFT_W - 4 - degWidth(l.value, 2), y, 2, FG);
    y += 14;
  }
}

struct Row {
  String name;
  uint16_t color;
  String detail;
  std::vector<String> lines;  // detail wrapped under the name; empty = inline
  int h;
};

static const int NAME_H = 26, LINE_H = 16, INLINE_H = 34;

static void drawChecks() {
  tft.fillRect(RIGHT_X, HEADER_H, 320 - RIGHT_X, FOOTER_Y - HEADER_H, BG);
  tft.drawFastVLine(RIGHT_X - 2, HEADER_H + 6, FOOTER_Y - HEADER_H - 12, BAR);
  long staleS = cfg.scanMin * 60L * 3;  // three missed cycles

  std::vector<Row> rows;
  if (!cfg.kumaUrl.isEmpty() && !cfg.kumaSlug.isEmpty()) {
    if (!st.kumaHave) {
      rows.push_back({"Kuma", C_BAD, T().noData});
    } else if (!st.kumaDown.isEmpty()) {
      String d = st.kumaDown;
      int others = st.kumaTotal - st.kumaUp - 1;
      if (others > 0) {
        char more[16];
        snprintf(more, sizeof(more), T().more, others);
        d += String(" ") + more;
      }
      rows.push_back({"Kuma", C_BAD, d});
    } else {
      rows.push_back({"Kuma", C_OK, String(st.kumaUp) + "/" + String(st.kumaTotal)});
    }
  }
  long pushAge = ageS(st.pushAt);
  String hub = ageLabel(pushAge);
  if (st.pushCode == -100) hub = cfg.locale == "es" ? "sin configurar" : "not set up";
  else if (st.pushCode > 0 && st.pushCode != 200) hub = "HTTP " + String(st.pushCode) + " (" + hub + ")";
  else if (st.pushCode < 0) hub = "error " + String(st.pushCode) + " (" + hub + ")";
  rows.push_back({"Hub", pushAge >= 0 && pushAge < staleS ? C_OK : C_BAD, hub});
  long scanAge = ageS(st.scanAt);
  if (!st.detections.empty()) {
    String d = detectionText(st.detections[0]);
    if (st.detections.size() > 1) {
      char more[16];
      snprintf(more, sizeof(more), T().more, (int)st.detections.size() - 1);
      d += String(" ") + more;
    }
    rows.push_back({"Canary", C_BAD, d});
  } else {
    rows.push_back({"Canary", scanAge >= 0 && scanAge < staleS ? C_OK : C_WARN, ageLabel(scanAge)});
  }
  if (cfg.arpScan)
    rows.push_back({T().devices, st.hostCount >= 0 ? C_OK : C_WARN, st.hostCount >= 0 ? String(st.hostCount) : "-"});

  // A detail that doesn't fit beside its name goes under it, up to 2 lines;
  // if the column overflows, the lowest rows drop to 1 line first.
  const int nameX = RIGHT_X + 26, avail = FOOTER_Y - HEADER_H - 4, wrapW = 314 - nameX;
  for (auto& r : rows) {
    r.name = fit(r.name, 110, 4);
    int besideW = 314 - (nameX + tft.textWidth(r.name, 4) + 8);
    if (tft.textWidth(ascii(r.detail), 2) > besideW) r.lines = wrap(r.detail, wrapW, 2, 2);
    r.h = r.lines.empty() ? INLINE_H : NAME_H + LINE_H * r.lines.size() + 4;
  }
  auto total = [&]() {
    int t = 0;
    for (auto& r : rows) t += r.h;
    return t;
  };
  for (int i = rows.size() - 1; i >= 0 && total() > avail; i--) {
    if (rows[i].lines.size() > 1) {
      rows[i].lines = wrap(rows[i].detail, wrapW, 2, 1);
      rows[i].h = NAME_H + LINE_H + 4;
    }
  }
  int spare = std::max(0, avail - total()) / (int)rows.size();

  int y = HEADER_H + 2;
  for (auto& r : rows) {
    int h = r.h + spare;
    int nameCy = r.lines.empty() ? y + h / 2 : y + spare / 2 + NAME_H / 2 + 2;
    tft.fillCircle(RIGHT_X + 11, nameCy, 7, r.color);
    tft.setTextColor(FG, BG);
    tft.setTextDatum(ML_DATUM);
    tft.drawString(r.name, nameX, nameCy, 4);
    uint16_t dc = r.color == C_BAD ? C_BAD : DIM;
    tft.setTextColor(dc, BG);
    if (r.lines.empty()) {
      tft.setTextDatum(MR_DATUM);
      tft.drawString(ascii(r.detail), 314, nameCy, 2);
    } else {
      tft.setTextDatum(TL_DATUM);
      int ly = nameCy + NAME_H / 2;
      for (const String& l : r.lines) {
        tft.drawString(l, nameX, ly, 2);
        ly += LINE_H;
      }
    }
    y += h;
  }
}

static void drawFooter() {
  tft.fillRect(0, FOOTER_Y, 320, 240 - FOOTER_Y, BG);
  tft.drawFastHLine(4, FOOTER_Y, 312, BAR);
  tft.fillRoundRect(BTN_X, BTN_Y, BTN_W, BTN_H, 6, BTN);
  tft.setTextColor(FG, BTN);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(ascii(T().refresh), BTN_X + BTN_W / 2, BTN_Y + BTN_H / 2, 2);

  const int x = 130, w = 314 - x;
  char updated[48];
  snprintf(updated, sizeof(updated), T().updated, ageLong(ageS(st.scanAt)).c_str());
  uint32_t heap = ESP.getHeapSize();
  int ramPct = heap ? (int)((heap - ESP.getFreeHeap()) * 100 / heap) : 0;
  String addr = st.mdnsUp ? cfg.hostname + ".local" : WiFi.localIP().toString();

  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(st.busy ? FG : DIM, BG);
  tft.drawString(fit(st.busy ? String(T().scanning) : String(updated), w, 2), x, 192, 2);
  tft.setTextColor(DIM, BG);
  tft.drawString(fit("WiFi " + String(WiFi.RSSI()) + " dBm  RAM " + String(ramPct) + "%", w, 2), x, 208, 2);
  tft.drawString(fit(addr, w, 2), x, 224, 2);
}

void displayStatus() {
  displayHeader();
  drawWeather();
  drawChecks();
  drawFooter();
  setLed(!st.detections.empty());
}

bool refreshPressed() {
  static bool wasDown = false;
  bool down = touch.touched();
  bool fired = false;
  if (down && !wasDown) {
    TS_Point p = touch.getPoint();
    int x = constrain((int)map(p.x, RAW_MIN, RAW_MAX, 0, 320), 0, 319);
    int y = constrain((int)map(p.y, RAW_MIN, RAW_MAX, 0, 240), 0, 239);
    fired = x >= BTN_X && x < BTN_X + BTN_W && y >= BTN_Y - 4 && y < BTN_Y + BTN_H + 4;
  }
  wasDown = down;
  return fired;
}
