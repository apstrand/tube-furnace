#pragma once
#include <stdint.h>
#include <math.h>

// Compensates a slow (first-order) thermocouple: a probe with time constant
// tau reads T_probe, which approaches the true T as dT_probe/dt = (T - T_probe)/tau,
// so T ≈ T_probe + tau * dT_probe/dt.
// The slope comes from a least-squares line over the last N samples, which is
// far less noisy than a difference of two readings and adds no lag on a steady
// ramp. The line's value at the newest sample also stands in for T_probe, which
// smooths the 0.25 °C steps a little.
template <int N>
class LagComp {
public:
    explicit LagComp(float tauS) : tau_(tauS) {}

    void reset() { n_ = 0; }

    // t in seconds. Returns the compensated temperature.
    float update(float t, float v) {
        if (tau_ <= 0) return v;
        ts_[head_] = t;
        vs_[head_] = v;
        head_ = (head_ + 1) % N;
        if (n_ < N) n_++;
        if (n_ < 3) return v;   // not enough points for a slope yet

        float mt = 0, mv = 0;
        for (int i = 0; i < n_; i++) {
            mt += ts_[i];
            mv += vs_[i];
        }
        mt /= n_;
        mv /= n_;
        float sxx = 0, sxy = 0;
        for (int i = 0; i < n_; i++) {
            float dt = ts_[i] - mt;
            sxx += dt * dt;
            sxy += dt * (vs_[i] - mv);
        }
        if (sxx <= 0) return v;
        float slope = sxy / sxx;              // °C/s
        float fitNow = mv + slope * (t - mt); // fitted probe reading now
        slope_ = slope;
        return fitNow + tau_ * slope;
    }

    float slope() const { return slope_; }   // °C/s, for logging

private:
    float tau_;
    float ts_[N] = {}, vs_[N] = {};
    int head_ = 0, n_ = 0;
    float slope_ = 0;
};
