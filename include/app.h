#pragma once
#include <stdint.h>
// What main.cpp exposes to the network/web code. All calls happen on the
// Arduino loop task, so no locking is needed.

struct Reading {
    bool ok = false;
    float c = 0;
};

// Off: heater off. Manual: heater on at a fixed power (100% from the touch
// screen). Auto: TC1 follows the target, ramping no faster than the rate.
enum class Mode : uint8_t { Off, Manual, Auto };
const char *modeName(Mode m);   // "off", "manual", "auto"

struct AppStatus {
    Reading tc1, tc2;           // as displayed and controlled on (lag-compensated if enabled)
    Reading tc1Raw, tc2Raw;     // straight from the MAX6675s
    Mode mode;
    bool heater;        // heater output right now
    float power;        // 0..1: share of time the heater is on
    float manualPower;  // 0..1: power used in Manual
    float target;       // °C
    float rate;         // °C/min
    bool remote;        // target and rate set over the API rather than the knobs
    float setpoint;     // ramped setpoint, °C (Auto only)
    float pTerm, iTerm, dTerm, ffTerm;   // controller terms (Auto only)
    float kp, ki, kd, ffLoss, ffRad, ffHeat;
    float maxC;         // heater trips off above this (≤ HEATER_MAX_C)
    float maxPower;     // 0..1 cap on heater power, Auto and Manual
    const char *trip;   // why the heater was last refused or forced off, or nullptr
    int ain1Mv, ain2Mv;
};

AppStatus appStatus();

// Each returns nullptr on success, else why it was refused.
const char *appSetMode(Mode m);                 // same safety checks as the touch buttons
const char *appSetManualPower(float p);         // 0..1
const char *appSetTarget(float target, float rate);   // takes over from the knobs
void appUseKnobs();                             // knobs set target and rate again
const char *appSetGains(float kp, float ki, float kd, float ffLoss, float ffRad, float ffHeat, bool save);
const char *appSetMaxPower(float p, bool save);   // 0..1
const char *appSetMaxC(float c);                // lowers (or restores) the trip temperature

// Forces the heater off immediately (OTA update, restart).
void appHeaterOff(const char *why);
