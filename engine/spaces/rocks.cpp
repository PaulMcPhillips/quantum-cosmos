#include "rocks.h"
#include "../physics/orbit.h"
#include <algorithm>

namespace qc {

const char *RockSpace::info() const {
    return "Rocks and ice orbit a young star. Gravity pulls them together. They collide, merge and "
           "become planets.";
}

// After a jump in time, the old paths are not correct.
void RockSpace::restored() {
    trails.clear();
    pick = -1;
}

// Makes a new disc and starts the recording.
void RockSpace::start() {
    sim.reset(count, seed);
    sim.gasDrag = .002;
    rate = 3;
    cam.minDist = .3;
    cam.maxDist = 60;
    if (!ready) {
        cam.setDist(11);
        cam.pitch = .6;
    }
    begin(1, 400);
    trails.clear();
    pick = -1;
}

std::string RockSpace::timeText(double t) const {
    char b[40];
    snprintf(b, 40, "%.1f years", t);
    return b;
}

std::string RockSpace::rateText() const {
    return number(rate) + " years per second" + (slow ? " (limit of the CPU)" : "");
}

// Brown for rock, blue for ice.
vec3 RockSpace::colour(const Accretion::P &p) const {
    return glm::mix(vec3(.55f, .3f, .17f), vec3(.45f, .65f, .9f), p.ice / .75f);
}

// The number of the heaviest body.
int RockSpace::largest() const {
    int b = -1;
    for (int i = 0; i < int(sim.s.p.size()); ++i)
        if (b < 0 || sim.s.p[i].m > sim.s.p[b].m) b = i;
    return b;
}

// Draws the dust, the bodies, their orbits and the overlays.
void RockSpace::draw(const View &v) {
    auto &r = engine.r;
    r.ao = 0;
    r.exposure = 1;
    r.bloom = .12f;
    auto &P = sim.s.p;
    const double ME = k::Mearth / k::Msun;
    double age = sim.s.time, clear = std::exp(-age / 160);
    for (int i = 0; i < 1500 && clear > .02; ++i) {
        Rng g{uint64_t(i) * 31 + 7};
        double R = .35 + (sim.outer + .8) * std::sqrt(g.uniform()),
               a = g.uniform() * 2 * k::pi + 2 * k::pi * std::sqrt(sim.starMass) * age / std::pow(R, 1.5),
               z = g.normal() * .035 * R;
        dvec3 p(R * cos(a), R * sin(a), z);
        float s = std::clamp(v.pixels(.38 * std::sqrt(R), glm::distance(p, v.eye)), 4.f, 500.f);
        vec3 c =
            glm::mix(vec3(1, .55f, .25f), vec3(.35f, .5f, .8f), float(std::clamp((R - 1.2) / 3, 0., 1.)));
        r.points.push_back({v.rel(p), s, vec4(c, float(.028 * clear / (.35 + R * .35)))});
    } // the dust and gas: it becomes thin while the planets grow
    // The limits for paths and names: only the heaviest planets get them, otherwise they hide the disc.
    std::vector<double> heavy;
    for (auto &p : P) heavy.push_back(p.m);
    std::sort(heavy.rbegin(), heavy.rend());
    auto limit = [&](size_t n) { return std::max(.05 * ME, heavy.size() > n ? heavy[n] : 0.); };
    const double named = limit(8), traced = limit(16);
    for (size_t i = 0; i < P.size(); ++i) {
        auto &p = P[i];
        double R = p.radius * show * 40;
        float px = v.pixels(R, glm::distance(p.r, v.eye));
        vec3 c = colour(p);
        if (px < 1.4f)
            r.points.push_back({v.rel(p.r), 5 + 3 * std::sqrt(px), vec4(c, 1.5f)});
        else
            r.spheres.push_back({v.rel(p.r), float(R), vec4(c, 1), .05f});
        if (p.m > named) {
            char b[64];
            snprintf(b, 64, "%.2f Earth masses", p.m / ME);
            if (px > 1.5f) engine.label(v, p.r, b, ink(200, 215, 235, 230));
        }
    }
    if (engine.ov.paths) {
        for (size_t i = 0; i < P.size(); ++i)
            if (P[i].m > traced) {
                auto e = elementsFromState(4 * k::pi * k::pi * sim.starMass, P[i].r, P[i].v);
                if (e.e >= 1) continue;
                dvec3 a, b;
                orbitAxes(e.i, e.node, e.peri, a, b);
                vec3 last;
                vec4 c(colour(P[i]) * 1.3f, .55f);
                for (int q = 0; q <= 96; ++q) {
                    double E = q * 2 * k::pi / 96;
                    vec3 x = v.rel(e.a * ((cos(E) - e.e) * a + std::sqrt(1 - e.e * e.e) * sin(E) * b));
                    if (q) r.line(last, x, c, c, 1.4f);
                    last = x;
                }
            }
    }
    double L = starLuminosity(sim.starMass);
    if (engine.ov.radiation) lightZones(engine, v, L, 2.7 * std::sqrt(L));
    if (engine.ov.gravity) {
        const int N = 60;
        double S = 7;
        std::vector<vec3> g((N + 1) * (N + 1));
        parallelFor(
            N + 1,
            [&](int a, int b) {
                for (int j = a; j < b; ++j)
                    for (int i = 0; i <= N; ++i) {
                        double x = (i / double(N) * 2 - 1) * S, y = (j / double(N) * 2 - 1) * S,
                               h = sim.starMass / std::sqrt(x * x + y * y + .15);
                        for (auto &p : P)
                            if (p.m > .03 * ME)
                                h += p.m * 8000 /
                                     std::sqrt(std::pow(x - p.r.x, 2) + std::pow(y - p.r.y, 2) + .02);
                        g[j * (N + 1) + i] = v.rel({x, y, -.55 * h - .3});
                    }
            },
            4);
        vec4 c(.25f, .5f, 1, .3f);
        for (int j = 0; j <= N; ++j)
            for (int i = 0; i <= N; ++i) {
                if (i < N) r.line(g[j * (N + 1) + i], g[j * (N + 1) + i + 1], c, c, 1);
                if (j < N) r.line(g[j * (N + 1) + i], g[(j + 1) * (N + 1) + i], c, c, 1);
            }
    }
    if (engine.ov.magnetic) magnetLines(engine, v, {.5, .9, 1.4});
    r.flush();
    drawStar(engine, sun, v, {0, 0, 0}, .06 * std::pow(sim.starMass, .8), starTemperature(sim.starMass), 1.6f,
             mat3(1), 0);
}
} // namespace qc
