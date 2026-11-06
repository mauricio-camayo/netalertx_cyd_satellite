// Screen and web strings, English and Spanish (cfg.locale).
#pragma once
#include <Arduino.h>
#include "canary.h"

struct Strings {
  const char* refresh;
  const char* reboot;
  const char* config;
  const char* save;
  const char* scanning;
  const char* connecting;
  const char* noData;
  const char* noTime;
  const char* devices;
  const char* max;
  const char* min;
  const char* setupTitle;
  const char* setupHelp;  // %s = setup AP name
  const char* saved;
  const char* rebooting;
  const char* refreshing;
  const char* unchanged;
  const char* confirmReboot;
  const char* updated;    // %s = age, e.g. "3 min"
  const char* never;
  const char* feels;
  const char* humidity;
  const char* rain;
  const char* wind;
  const char* sun;
  const char* more;       // %d = extra findings
  const char* notSetUp;   // hub push not configured
};

const Strings& T();
// Short label for a WIFICANARY motor, as on the Pi satellite's screen.
String motorLabel(const String& motor);
// One finding as a sentence for the status column, e.g. clone of "HOME-WIFI".
String detectionText(const Detection& d);
// "12m", "3h", "-" for an age in seconds (negative = never)
String ageLabel(long seconds);
// "45 s", "12 min", "3 h" (negative = never)
String ageLong(long seconds);
String weatherLabel(int wmoCode);
String windDirLabel(float degrees);
