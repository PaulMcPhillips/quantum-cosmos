// A box of molecules that move, collide and react (see physics/chem.h).
#pragma once
#include "../physics/chem.h"
#include "../world/stepped.h"

namespace qc {
// The space for molecules: reactive molecular dynamics in a periodic box (physics/chem.h).
// Lengths are in angstrom, times in fs and energies in eV.

class MoleculeSpace : public Stepped<Chem::State> {
public:
    Chem sim;                              // the physics model
    int preset = 0, pick = -1, style = 0;  // pick: selected atom, -1 = none. style: 0 sticks, 1 full
    std::vector<Molecule> census;          // molecules in the box, for the table
    double lastCensus = -1;                // real time of the last count, s
    std::vector<std::vector<dvec3>> trail; // past positions of each tracked atom
    std::vector<int> tracked;              // atom numbers with a path
    using Stepped::Stepped;

    // The name of the space.
    const char *name() const override { return "Molecules"; }

    // The typical length of this space: 10^-9 m.
    const char *scale() const override { return "10\u207b\u2079 m"; }

    // Units: angstrom, and femtoseconds for the time.
    double metre() const override { return 1e-10; }

    double second() const override { return 1e-15; }

    // The description of the selected experiment.
    const char *info() const override { return Chem::presetInfo(preset); }

    // Gives the base class the state that it records and restores.
    Chem::State &state() override { return sim.s; }

    // The simulation time, fs.
    double stateTime() const override { return sim.s.time; }

    // The time step, fs.
    double stepSize() const override { return sim.dt; }

    // Calculates k_ time steps.
    void advance(int k_) override { sim.step(k_); }

    void restored() override;
    void choose(int i) override;
    void start() override;
    std::string timeText(double t) const override;
    std::string rateText() const override;

    // Slowest speed, fs per second.
    double rateMin() const override { return 1; }

    // Fastest speed, fs per second.
    double rateMax() const override { return 5000; }

    // A dark blue background.
    vec3 background() const override { return {.012f, .016f, .026f}; }

    void update(double dt) override;

    // The box is periodic: an atom that leaves on one side enters on the other side.
    // This gives the position in the range -box/2 to +box/2.
    dvec3 inBox(dvec3 p) const { return p - sim.box * glm::floor(p / sim.box + .5); }

    void draw(const View &v) override;
    void click(const View &v, vec2 m) override;
};
} // namespace qc
