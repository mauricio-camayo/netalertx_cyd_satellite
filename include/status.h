// What the screen and the web page show: results of the last cycle plus the
// Kuma and weather reads.
#pragma once
#include <Arduino.h>
#include <vector>
#include "canary.h"

struct State {
  // last scan + push cycle (uptime ms; 0 = not yet)
  uint32_t scanAt = 0;
  int apCount = 0;
  std::vector<Detection> detections;
  int hostCount = -1;  // -1 = ARP sweep off or not run yet
  uint32_t pushAt = 0;  // last fully successful push
  int pushCode = 0;     // HTTP code of the last push attempt (negative = client error)

  // Uptime Kuma status page
  bool kumaHave = false;
  int kumaUp = 0, kumaTotal = 0;
  String kumaDown;  // first monitor down

  // Open-Meteo
  bool wxHave = false;
  uint32_t wxAt = 0;
  float temp = 0, feels = 0, tmax = 0, tmin = 0, wind = 0, windDir = 0;
  int wxCode = -1, humidity = 0, rainProb = 0;
  bool isDay = true;
  String sunrise, sunset;  // local HH:MM

  bool busy = false;  // a cycle is running
  bool mdnsUp = false;  // reachable as <hostname>.local
};

extern State st;

void readKuma();
// Fetches at most every 2 h unless force; keeps the old values on failure.
void readWeather(bool force);
// Seconds since an uptime-ms stamp, -1 if never.
long ageS(uint32_t atMs);
