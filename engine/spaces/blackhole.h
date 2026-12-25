// A black hole with a disc of hot gas. The picture shows how its gravity bends the light.
#pragma once
#include "../physics/pacing.h"
#include "../render/draw.h"
#include "../world/stepped.h"

namespace qc {
// A star that falls around the black hole. Units: r in horizon radii, time in horizon radius / c.
struct Probe {
    dvec3 r, v;
    double radius;
    vec3 colour;
    bool lost;
};

struct ProbeState {
    std::vector<Probe> p;
    double time = 0;
};

// A black hole that does not rotate (Schwarzschild). The shader follows each light ray backward.

class BlackHoleSpace : public Stepped<ProbeState> {
public:
    ProbeState s;
    Shader hole{"full.vert", "blackhole.frag"};
    double logM = std::log10(4.297e6), disc = 1, discOut = 13, temp = 6500, lens = 1, dopp = 1, dist = 9,
           speed = 1;
    std::vector<std::vector<dvec3>> trail;
    GLuint fbo = 0, tex = 0;
    int fw = 0, fh = 0;
    Shader blit{"full.vert", "blit.frag"};
    int captured = 0;
    using Stepped::Stepped;

    const char *name() const override { return "Black hole"; }

    const char *scale() const override { return "10\u00b9\u2070 m"; }

    // Units: the radius of the event horizon, and the time of light for this distance.
    double metre() const override { return rsKm() * 1000; }

    double second() const override { return unit(); }

    const char *info() const override;

    ProbeState &state() override { return s; }

    double stateTime() const override { return s.time; }

    double stepSize() const override { return .05; }

    void advance(int n) override;
    void add(double r, double f, double incl, vec3 c, double size);
    void start() override;

    // Radius of the event horizon: 2.95 km for each solar mass.
    double rsKm() const { return 2.95325 * std::pow(10, logM); }

    // One unit of simulation time in seconds.
    double unit() const { return rsKm() / k::c_km; }

    std::string timeText(double t) const override { return number(t * unit()) + " s"; }

    std::string rateText() const override { return number(rate * unit()) + " s per second"; }

    double rateMin() const override { return .5; }

    double rateMax() const override { return 300; }

    // One orbit at the distance of the camera. The unit of length is the radius of the horizon and the
    // unit of time is that radius divided by the speed of light, thus Kepler loses its constants:
    // T = 2 pi sqrt(2 r^3). At three radii, which is the last stable orbit, this gives 46 units.
    double viewPeriod() const override {
        const double r = std::max(cam.dist, 1.1);
        return 2 * k::pi * std::sqrt(2 * r * r * r) * unit();
    }

    void restored() override { trail.assign(s.p.size(), {}); }

    void update(double dt) override;
    void draw(const View &v) override;

    // The image that the scene draws to.
    GLuint sceneFbo() const { return engine.r.framebuffer(); }
};
} // namespace qc
