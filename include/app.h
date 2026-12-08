#pragma once
#include <stdint.h>
// What main.cpp exposes to the network/web code. All calls happen on the
// Arduino loop task, so no locking is needed.

struct Reading {
    bool ok = false;
    float c = 0;
};

// Off: heater off. Manual: heater fully on. Auto: TC1 follows the knob
// target, ramping no faster than the knob rate.
enum class Mode : uint8_t { Off, Manual, Auto };
const char *modeName(Mode m);   // "off", "manual", "auto"

struct AppStatus {
    Reading tc1, tc2;
    Mode mode;
    bool heater;        // heater output right now
    float power;        // 0..1: share of time the heater is on
    float target;       // °C, from AIN1
    float rate;         // °C/min, from AIN2
    float setpoint;     // ramped setpoint, °C (Auto only)
    const char *trip;   // why the heater was last refused or forced off, or nullptr
    int ain1Mv, ain2Mv;
};

AppStatus appStatus();

// Changes mode with the same safety checks as the touch buttons.
// Returns nullptr on success, else the reason it was refused.
const char *appSetMode(Mode m);

// Forces the heater off immediately (OTA update, restart).
void appHeaterOff(const char *why);
