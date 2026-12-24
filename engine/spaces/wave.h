// A wave function that moves in two dimensions (see physics/tdse.h).
#pragma once
#include "../physics/tdse.h"
#include "../world/stepped.h"

namespace qc {
// The space for a wave function that moves in two dimensions (time-dependent Schrodinger equation).
// It uses atomic units. The recorded state is the pair of psi and the time.

class WaveSpace : public Stepped<std::pair<std::vector<Tdse::C>, double>> {
public:
    Tdse sim;                                   // the solver
    std::pair<std::vector<Tdse::C>, double> st; // copy of psi and time for the recorder
    // Draws a grid as a surface. The height is |psi|^2 and the colour is the phase.
    Shader wave{"wave.vert", "wave.frag"};
    // tp: texture of psi. tv: texture of the potential V.
    GLuint tp = 0, tv = 0;
    int preset = 0;               // experiment number (Tdse::Preset)
    double height = 1, light = 0; // height: scale of the surface. light: strength of the electric field
    float smooth = 0;             // moving average of the largest |psi|^2. 0 = no value yet
    std::vector<vec2> hits;       // measured positions, Bohr radii
    bool potDirty = true;         // true: upload the potential texture again
    using Stepped::Stepped;

    // The name of the space.
    const char *name() const override { return "Quantum wave"; }

    // The typical length of this space: 10^-9 m.
    const char *scale() const override { return "10\u207b\u2079 m"; }

    // Units: atomic units: Bohr radii, and 24.19 attoseconds.
    double metre() const override { return k::a0; }

    double second() const override { return 2.418884e-17; }

    // The description of the selected experiment.
    const char *info() const override { return Tdse::presetInfo(preset); }

    void choose(int i) override;
    std::pair<std::vector<Tdse::C>, double> &state() override;

    // The simulation time, atomic units.
    double stateTime() const override { return sim.time; }

    // The time step, atomic units.
    double stepSize() const override { return sim.dt; }

    void advance(int k_) override;
    void seek(double t) override;
    void start() override;
    std::string timeText(double t) const override;

    // The playback speed in attoseconds per second.
    std::string rateText() const override { return number(rate * 24.18884) + " as per second"; }

    // Slowest speed, atomic time units per second.
    double rateMin() const override { return .1; }

    // Fastest speed, atomic time units per second.
    double rateMax() const override { return 40; }

    void update(double dt) override;
    void draw(const View &v) override;
};
} // namespace qc
