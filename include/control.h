#pragma once
#include <math.h>
#include "config.h"

// Ramp-limited PI temperature controller.
// The setpoint moves toward the target at no more than the given rate, and
// waits (holds) while the furnace lags more than CTRL_MAX_LEAD_C behind it, so
// the furnace itself never has to change faster than the rate to keep up.
// Output is 0..1, applied as time-proportional on/off over CTRL_WINDOW_MS.
class RampPI {
public:
    void start(float measured) {
        sp_ = measured;
        integ_ = 0;
        out_ = 0;
    }

    float setpoint() const { return sp_; }

    // dt in seconds.
    float update(float measured, float target, float ratePerMin, float dt) {
        float step = ratePerMin / 60.0f * dt;
        float d = target - sp_;
        if (d > 0) {
            float next = sp_ + fminf(step, d);
            sp_ = fmaxf(sp_, fminf(next, measured + CTRL_MAX_LEAD_C));
        } else if (d < 0) {
            float next = sp_ - fminf(step, -d);
            sp_ = fminf(sp_, fmaxf(next, measured - CTRL_MAX_LEAD_C));
        }

        float e = sp_ - measured;
        float p = CTRL_KP * e;
        // Integrate only while that doesn't push further into saturation.
        float trial = integ_ + CTRL_KI * e * dt;
        float u = p + trial;
        if ((u < 1.0f || e < 0) && (u > 0.0f || e > 0)) integ_ = clamp(trial);
        out_ = clamp(p + integ_);
        return out_;
    }

private:
    static float clamp(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
    float sp_ = 0, integ_ = 0, out_ = 0;
};
