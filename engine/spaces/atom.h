// The electrons of one atom (see physics/atom.h).
#pragma once
#include "../world/space.h"

namespace qc {
// The space for one atom. It draws the electron cloud by ray marching through a texture (volume.frag).
// Lengths are in Bohr radii (52.9 pm) and times are in femtoseconds.

class AtomSpace : public Space {
public:
    // The vertex shader covers the screen. The fragment shader
    // follows one ray through the cloud for each pixel.
    Shader vol{"full.vert", "volume.frag"};
    // tex: 3D texture of psi (state 1 and state 2). lut: 1D
    // texture of the shell colour and density by radius.
    GLuint tex = 0, lut = 0;
    // z: atomic number. mode 0: one electron in an orbital. mode 1: all shells.
    // (n, l, m) and (n2, l2, m2): quantum numbers of state 1 and state 2.
    int z = 1, mode = 0, n = 3, l = 2, m = 0, n2 = 2, l2 = 1, m2 = 1;
    // mix: probability of state 2 (0 to 1). t: time, fs. gain: brightness. iso: level of the solid surface.
    // box: half side of the cube, Bohr radii. field: magnetic field, kilotesla. rabi: strength of the light.
    double mix = 0, t = 0, gain = 1, iso = 0, box = 20, field = 5, rabi = .3;
    // phase: colour shows the phase. cut: remove a quarter. dirty: the textures must be made again.
    // drive: light moves the electron between the two states.
    bool phase = true, cut = false, dirty = true, drive = false;
    double peak = 1; // largest |psi|^2 on the grid
    using Space::Space;

    // The name of the space.
    const char *name() const override { return "Atom"; }

    // The typical length of this space: 10^-10 m.
    const char *scale() const override { return "10\u207b\u00b9\u2070 m"; }

    // Units: Bohr radii, and femtoseconds for the time.
    double metre() const override { return k::a0; }

    double second() const override { return 1e-15; }

    const char *info() const override;

    // The time on the slider, fs.
    double now() const override { return t; }

    // The slider covers 40 fs.
    double tMax() const override { return 40; }

    // The state is an exact function of the time, thus a jump needs no calculation.
    void seek(double x) override { t = x; }

    // Slowest speed, fs per second.
    double rateMin() const override { return .001; }

    // Fastest speed, fs per second.
    double rateMax() const override { return 5; }

    std::string timeText(double x) const override;

    // The playback speed.
    std::string rateText() const override { return number(rate) + " fs per second"; }

    void start() override;
    void update(double dt) override;

    // The charge 1 in "All shells" mode, else z.
    double zEff() const { return mode ? 1 : z; }

    void build();

    // The probability of state 2. With light it follows a Rabi oscillation, sin^2(W t).
    // The factor 3 sets the speed of the oscillation on the screen.
    float excited() const { return drive ? float(std::pow(sin(rabi * t * 3), 2)) : float(mix); }

    void draw(const View &v) override;
};
} // namespace qc
