// The exact gravity between thousands of single rocks (Accretion).
#pragma once
#include "../physics/formation.h"
#include "../render/draw.h"
#include "../world/stepped.h"

namespace qc {
// The exact gravity between thousands of rocks. Units: au, years, solar masses.

class RockSpace : public Stepped<Accretion::State> {
public:
    Accretion sim;
    Shader sun{"planet.vert", "sun.frag"};
    int count = 1200;
    double show = 14;
    int pick = -1;
    std::map<int, std::vector<dvec3>> trails;
    int seed = 1;
    using Stepped::Stepped;

    const char *name() const override { return "Planet formation"; }

    const char *scale() const override { return "10\u00b9\u00b9 m"; }

    // Units: astronomical units and years.
    double metre() const override { return k::au_km * 1000; }

    double second() const override { return k::year; }

    const char *info() const override;

    Accretion::State &state() override { return sim.s; }

    double stateTime() const override { return sim.s.time; }

    double stepSize() const override { return sim.dt; }

    void advance(int k_) override { sim.step(k_); }

    void restored() override;
    void start() override;
    std::string timeText(double t) const override;
    std::string rateText() const override;

    double rateMin() const override { return .05; }

    double rateMax() const override { return 50; }

    float nearPlane() const override { return float(cam.dist * .005); }

    vec3 colour(const Accretion::P &p) const;
    int largest() const;
    void draw(const View &v) override;
};
} // namespace qc
