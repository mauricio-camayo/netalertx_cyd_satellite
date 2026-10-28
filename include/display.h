// 320x240 landscape status screen (TFT_eSPI) and its one touch button.
#pragma once
#include <Arduino.h>

void displayBegin();
void displayMessage(const String& title, const String& body);  // setup / connecting screens
void displayStatus();   // full status redraw
void displayHeader();   // just the clock / busy line (every minute, cheap)
void setLed(bool alert);
// True once per press of the Refresh button.
bool refreshPressed();
