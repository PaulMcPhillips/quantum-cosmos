// Fat molecules that make a membrane by themselves, and genomes that evolve (see physics/life.h).
#pragma once
#include "../physics/life.h"
#include "../world/stepped.h"

namespace qc {
// The space for the start of life: a coarse-grained lipid membrane and an evolution model (physics/life.h).
// The membrane uses reduced units: sigma (about 0.9 nm), epsilon and tau (about 10 ns).

class MembraneSpace : public Stepped<Membrane::State> {
public:
    Membrane sim;                   // lipid model
    Evolution evo;                  // genome model, separate from the membrane
    int preset = 2, lipids = 900;   // preset 2 = vesicle
    bool cut = true, evolve = true; // cut: open the vesicle. evolve: run the genome model
    // mutation: copy errors per letter. carryEvo: part of a generation not yet run
    double mutation = .008, carryEvo = 0;
    int groups = 0, big = 0; // number of lipid groups and lipids in the largest one
    float order = 0;         // mean alignment of near lipids, 0 to 1
    double last = -1;        // real time of the last measurement, s
    using Stepped::Stepped;

    // The name of the space.
    const char *name() const override { return "Life"; }

    // The typical length of this space: 10^-8 m.
    const char *scale() const override { return "10\u207b\u2078 m"; }

    // Units: sigma = 0.9 nm, and tau = 10 ns for the time.
    double metre() const override { return .9e-9; }

    double second() const override { return 1e-8; }

    // The description of the selected experiment.
    const char *info() const override { return Membrane::presetInfo(preset); }

    // Gives the base class the state that it records and restores.
    Membrane::State &state() override { return sim.s; }

    // The simulation time, tau.
    double stateTime() const override { return sim.s.time; }

    // The time step, tau.
    double stepSize() const override { return sim.dt; }

    // Calculates k_ time steps.
    void advance(int k_) override { sim.step(k_); }

    void choose(int i) override;
    void start() override;
    std::string timeText(double t) const override;
    std::string rateText() const override;

    // Slowest speed, tau per second.
    double rateMin() const override { return .1; }

    // Fastest speed, tau per second.
    double rateMax() const override { return 2000; }

    // A dark blue-green background, like water.
    vec3 background() const override { return {.008f, .02f, .03f}; }

    void update(double dt) override;
    void draw(const View &v) override;
};
} // namespace qc
