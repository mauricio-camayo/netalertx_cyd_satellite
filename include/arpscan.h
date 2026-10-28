// ARP sweep of the station's /24, in batches small enough for lwIP's ARP
// table (ARP_TABLE_SIZE is 10 in the Arduino core's prebuilt lwIP).
#pragma once
#include <Arduino.h>
#include <vector>

struct Host {
  String mac, ip;
};

// Blocking, ~15-20 s for a /24. Includes this board itself.
std::vector<Host> arpSweep();
