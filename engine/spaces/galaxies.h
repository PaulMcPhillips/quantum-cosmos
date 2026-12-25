// Two galaxies that collide. The GPU adds the gravity of all pairs of particles.
#pragma once
#include "../physics/pacing.h"
#include "../render/draw.h"
#include "../world/stepped.h"

namespace qc {
// Positions (kpc) with mass, velocities with the star type, and time in millions of years.
struct GalState {
    std::vector<vec4> pos, vel;
    double time = 0;
};

// Galaxies from many particles. The GPU adds the gravity of all pairs, thus the work is N squared.

class GalaxySpace : public Stepped<GalState> {
public:
    GalState cpu;
    Shader comp{"nbody.comp"}, pts{"nbody.vert", "stars.frag"};
    GLuint buf[3] = {}, vao = 0;
    int N = 40960, preset = 0;
    int sub = 6; // stars that the picture draws for each particle. More stars = a sharper galaxy
    double t = 0, bright = 1, dtM = 2, soft = .35, gScale = 1;
    double glow = .8; // soft light around the particles. 0 = only sharp stars, 1.5 = a soft galaxy
    bool halo = false, speedCol = false;
    static constexpr double G = .044985, KMS = .00102271; // kpc^3 / (1e10 Msun Myr^2); km/s in kpc/Myr
    using Stepped::Stepped;

    const char *name() const override { return "Galaxies"; }

    const char *scale() const override { return "10\u00b2\u00b2 m"; }

    // Units: thousand parsecs, and million years for the time.
    double metre() const override { return 1000 * k::pc_km * 1000; }

    double second() const override { return 1e6 * k::year; }

    const char *info() const override;
    GalState &state() override;

    double stateTime() const override { return t; }

    double stepSize() const override { return dtM; }

    void push();
    void seek(double x) override;
    void pass(int p, double dt);
    void advance(int n) override;
    void galaxy(int first, int n, double M, double Rd, dvec3 c, dvec3 vel, dvec3 axis, int type, Rng &g);
    void choose(int i) override;

    vec3 background() const override { return {.0012f, .0014f, .0025f}; }

    void start() override;
    std::string timeText(double x) const override;
    std::string rateText() const override;

    double rateMin() const override { return 1; }

    double rateMax() const override { return 1000; }

    // One turn of the galaxy at the radius that the camera shows. Its stars move at about 200 km/s at
    // every radius, because the dark matter holds the outer parts; thus the time is the way, 2 pi r,
    // divided by that speed.
    double viewPeriod() const override {
        return 2 * k::pi * crossTime(std::max(cam.dist, .05) * metre(), 200e3);
    }

    void draw(const View &v) override;
};
} // namespace qc
