#pragma once
#include <math.h>
#include "config.h"

struct Gains {
    float kp = CTRL_KP;   // output per °C of error
    float ki = CTRL_KI;   // output per °C·s of accumulated error
    float kd = CTRL_KD;   // output per °C/s of rise (acts on the measurement, not the setpoint)
    float ffLoss = CTRL_FF_LOSS;   // feed-forward: hold power per °C above ambient
    float ffRad = CTRL_FF_RAD;     // feed-forward: radiated hold power per (K/1000)^4
    float ffHeat = CTRL_FF_HEAT;   // feed-forward: °C/s per unit power (0 = no ramp feed-forward)
};

// Ramp-limited PID temperature controller.
// The setpoint moves toward the target at no more than the given rate, and
// waits (holds) while the furnace lags more than CTRL_MAX_LEAD_C behind it, so
// the furnace itself never has to change faster than the rate to keep up.
// Output is 0..cap (cap ≤ 1), applied as the heater on-time fraction.
class RampPI {
public:
    Gains gains;
    float cap = CTRL_MAX_POWER;

    void start(float measured) {
        sp_ = measured;
        integ_ = 0;
        out_ = 0;
        prev_ = measured;
        dFilt_ = 0;
    }

    float setpoint() const { return sp_; }
    float pTerm() const { return p_; }
    float iTerm() const { return integ_; }
    float dTerm() const { return d_; }
    float ffTerm() const { return ff_; }

    // dt in seconds.
    float update(float measured, float target, float ratePerMin, float dt) {
        float diff = target - sp_;
        float step = fminf(ratePerMin / 60.0f * dt, fabsf(diff) * dt / CTRL_APPROACH_S);
        float spBefore = sp_;
        if (diff > 0) {
            float next = sp_ + fminf(step, diff);
            sp_ = fmaxf(sp_, fminf(next, measured + CTRL_MAX_LEAD_C));
        } else if (diff < 0) {
            float next = sp_ - fminf(step, -diff);
            sp_ = fminf(sp_, fmaxf(next, measured - CTRL_MAX_LEAD_C));
        }

        // Derivative on measurement, smoothed: MAX6675 steps are 0.25 °C.
        float rise = dt > 0 ? (measured - prev_) / dt : 0;
        prev_ = measured;
        dFilt_ += CTRL_D_SMOOTHING * (rise - dFilt_);

        // Feed-forward: power to hold the setpoint plus power to move it.
        float spRate = dt > 0 ? (sp_ - spBefore) / dt : 0;
        // Conduction grows linearly with temperature, radiation with its 4th power.
        ff_ = gains.ffLoss * (sp_ - CTRL_AMBIENT_C) + gains.ffRad * (k4(sp_) - k4(CTRL_AMBIENT_C)) + (gains.ffHeat > 0 ? spRate / gains.ffHeat : 0);
        if (ff_ < 0) ff_ = 0;

        float e = sp_ - measured;
        p_ = gains.kp * e;
        d_ = -gains.kd * dFilt_;
        // Integrate only while that doesn't push further into saturation.
        // The integral may go negative to cancel too much feed-forward.
        float trial = integ_ + gains.ki * e * dt;
        float u = ff_ + p_ + trial + d_;
        if ((u < cap || e < 0) && (u > 0.0f || e > 0)) integ_ = fmaxf(-cap, fminf(cap, trial));
        out_ = clamp(ff_ + p_ + integ_ + d_);
        return out_;
    }

private:
    static float k4(float c) {   // absolute temperature in 1000 K, to the 4th power
        float k = (c + 273.15f) / 1000.0f;
        return k * k * k * k;
    }
    float clamp(float v) const { return v < 0 ? 0 : v > cap ? cap : v; }
    float sp_ = 0, integ_ = 0, out_ = 0, prev_ = 0, dFilt_ = 0, p_ = 0, d_ = 0, ff_ = 0;
};
