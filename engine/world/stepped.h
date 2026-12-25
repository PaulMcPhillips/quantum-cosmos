// A space whose simulation calculates step by step.
#pragma once
#include "../core/recorder.h"
#include "../core/text.h"
#include "space.h"
#include <chrono>

namespace qc {
// Base class for simulations that calculate step by step. It records states, thus the slider can go back.
// When you go forward, it calculates all steps up to the selected time.
template <class State>
class Stepped : public Space {
public:
    using Space::Space;
    Recorder<State> rec;
    double target = -1, carry = 0, horizon = 1;
    bool slow = false;
    virtual State &state() = 0;
    virtual double stateTime() const = 0;
    virtual double stepSize() const = 0;
    virtual void advance(int steps) = 0;

    virtual void restored() {}

    // Starts a new recording with the present state as time zero.
    void begin(double interval, double horizon_, size_t limit = 240) {
        rec.limit = limit;
        rec.clear(interval);
        rec.add(stateTime(), state());
        target = -1;
        carry = 0;
        horizon = horizon_;
        settingsAt(stateTime());
    }

    double now() const override { return stateTime(); }

    double tMax() const override { return std::max(horizon, rec.last()); }

    bool busy() const override { return target >= 0; }

    // The time slider. Backward: load a saved state. Forward: set a target that update() then calculates.
    void seek(double t) override {
        t = std::max(0., t);
        if (t < stateTime()) {
            double at;
            if (auto *s = rec.rewind(t, at)) {
                state() = *s;
                restored();
                settingsAt(stateTime());
            }
        }
        if (t > stateTime() + stepSize())
            target = t;
        else
            target = -1;
    }

    // Calculates the steps for this frame. A time budget keeps the picture smooth:
    // if the computer is too slow, the simulation runs slower but does not stop the menu.
    void update(double dt) override {
        auto t0 = std::chrono::steady_clock::now();
        auto ms = [&] {
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        };
        bool catchUp = target >= 0;
        double budget = catchUp ? 45 : 13;
        slow = false;
        if (!catchUp) {
            if (!playing) return;
            carry += shownRate() * dt / stepSize(); // "Slow" and "Steady" run at a twelfth
        }
        while (catchUp ? stateTime() < target : carry >= 1) {
            int n = catchUp ? std::max(1, int(std::min(8., std::ceil((target - stateTime()) / stepSize()))))
                            : int(std::min(4., carry));
            // Stop exactly at the time of the next change. Then the result does not depend on the speed of
            // the clock.
            const double next = nextChange();
            if (next < stateTime() + n * stepSize())
                n = std::max(1, int(std::ceil((next - stateTime()) / stepSize())));
            advance(n);
            changesUntil(stateTime());
            carry -= n;
            if (rec.due(stateTime())) rec.add(stateTime(), state());
            if (ms() > budget) {
                slow = !catchUp && carry > 4;
                if (!catchUp) carry = std::min(carry, 1.);
                break;
            }
        }
        if (catchUp) carry = 0;
        if (catchUp && stateTime() >= target - 1e-12) target = -1;
        if (stateTime() > horizon * .98) horizon *= 1.5;
    }
};
} // namespace qc
