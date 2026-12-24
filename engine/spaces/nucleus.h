// One atomic nucleus, or two nuclei that collide (see physics/nucleus.h).
#pragma once
#include "../physics/nucleus.h"
#include "../world/stepped.h"

namespace qc {
// The space for one atomic nucleus. It shows a classical model of the protons and neutrons
// (physics/nucleus.h). Lengths are in fm, times in fm/c and energies in MeV. The base class records states
// for the time slider.

class NucleusSpace : public Stepped<Nucleus::State> {
public:
    Nucleus sim; // the physics model
    // z, n: protons and neutrons for "Build an element".
    // (tz, tn) and (pz, pn): protons and neutrons of the two nuclei in the collider.
    int z = 6, n = 6, tz = 1, tn = 1, pz = 1, pn = 2;
    double energy = .6; // collision energy, MeV
    bool quarks = true; // true: draw three quarks in each nucleon
    using Stepped::Stepped;

    // The name of the space.
    const char *name() const override { return "Nucleus"; }

    // The typical length of this space: 10^-15 m (1 femtometre).
    const char *scale() const override { return "10\u207b\u00b9\u2075 m"; }

    // Units: fm, and fm/c for the time.
    double metre() const override { return 1e-15; }

    double second() const override { return 3.33564e-24; }

    const char *info() const override;

    // Gives the base class the state that it records and restores.
    Nucleus::State &state() override { return sim.s; }

    // The simulation time, fm/c.
    double stateTime() const override { return sim.s.time; }

    // The time step of the simulation, fm/c.
    double stepSize() const override { return sim.dt; }

    // Calculates k time steps.
    void advance(int k) override { sim.step(k); }

    // The state holds all the data of the simulation, thus a restore needs no more work.
    void restored() override {}

    void start() override;

    // 1 fm/c = 3.33564e-24 s.
    std::string timeText(double t) const override { return number(t * 3.33564e-24) + " s"; }

    // The playback speed in seconds of nuclear time for each second.
    std::string rateText() const override { return number(rate * 3.33564e-24) + " s per second"; }

    // Slowest speed, fm/c per second.
    double rateMin() const override { return 1; }

    // Fastest speed, fm/c per second.
    double rateMax() const override { return 400; }

    void rebuild();
    void draw(const View &v) override;
    void fire();
};
} // namespace qc
