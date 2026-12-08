#pragma once
#include <Arduino.h>
#include "app.h"

// WiFi (station with access-point fallback), ArduinoOTA, and the web UI.
void netBegin();
void netLoop();                       // call every loop() iteration
void netRecord(const AppStatus &s);   // call after each thermocouple read; keeps the chart history
const String &netInfo();              // one-line network state for the LCD
