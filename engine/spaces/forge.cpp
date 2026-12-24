#include "forge.h"
#include "../core/text.h"
#include "../physics/orbit.h"
#include <algorithm>

namespace qc {

const char *ForgeSpace::info() const {
    return "Select the elements and the mass. The laws of physics decide what you get: an asteroid, a "
           "planet, a star, a white dwarf, a neutron star or a black hole.";
}

void ForgeSpace::seek(double t) {
    age = std::max(t, 0.);
    dirty = true;
}

// Starts from one of these objects.
void ForgeSpace::choose(int i) {
    auto &q = presets()[std::clamp(i, 0, int(presets().size()) - 1)];
    preset(q.mass, q.mix);
    age = q.age;
    au = q.au;
}

// All data of the object, for the painter and for the solar system
CustomBody ForgeSpace::forged() const {
    CustomBody c;
    c.name = nm;
    c.kind = obj.kind;
    c.massKg = obj.mass;
    c.radiusKm = obj.radius / 1000;
    c.temperature = obj.temperature;
    c.luminosity = obj.luminosity;
    c.au = au;
    c.layers = obj.layers;
    return c;
}

// Sets the mass and the elements.
void ForgeSpace::preset(double m, const std::map<std::string, double> &x) {
    logM = std::log10(m);
    for (auto &[a, b] : mix) b = x.count(a) ? x.at(a) : 0;
    dirty = true;
}

// Shows an object with the mass of the Earth first.
void ForgeSpace::start() {
    choose(1);
    rate = 20;
    playing = false;
    cam.minDist = 1.15;
    cam.maxDist = 40;
    cam.setDist(3.6);
    cam.pitch = .25;
}

// Uses the mass and the elements of an object from a different space.
void ForgeSpace::load(const CustomBody &b) {
    std::map<std::string, double> m;
    for (auto &[a, c] : b.mix) m[a] = c * 100;
    preset(b.massKg, m);
    age = 100;
    au = std::clamp(b.au, .02, 60.);
}

// Calculates the structure again if a slider moved, and burns fuel in the star core.
void ForgeSpace::update(double dt) {
    if (playing) {
        age = std::min(age + rate * dt, tMax());
        dirty = true;
    }
    if (dirty) {
        dirty = false;
        std::vector<std::pair<std::string, double>> v;
        double s = 0;
        for (auto &[a, b] : mix) s += b;
        for (auto &[a, b] : mix) v.push_back({a, s > 0 ? b / s : 0});
        obj = composeObject(std::pow(10, logM), v, age);
        prof = obj.mass < .0124 * k::Msun ? planetStructure(obj.mass, obj.layers) : Profile{};
    }
    if (burnOn) {
        burn.advance(std::pow(10, burnRate) * dt);
        hist.push_back({});
        for (int i = 0; i < 8; ++i) hist.back()[i] = float(burn.x[i]);
        if (hist.size() > 400) hist.erase(hist.begin());
    }
}

// Selects the shader for the type of object: black hole, star or planet.
void ForgeSpace::draw(const View &v) {
    auto &r = engine.r;
    r.ao = 0;
    r.exposure = 1;
    r.bloom = .1f;
    const CustomBody made = forged();
    bool star = made.shines(), bh = made.hole();
    glDisable(GL_DEPTH_TEST);
    hole.use();
    hole.set("uEye", bh ? vec3(v.eye) * 3.2f : vec3(v.eye) * 1000.f);
    hole.set("uTime", float(engine.wall * 6));
    hole.set("uDiscIn", 3.f);
    hole.set("uDiscOut", 11.f);
    hole.set("uTemp", 7000.f);
    hole.set("uDiscOn", bh ? .8f : 0.f);
    hole.set("uJet", 0.f);
    hole.set("uLensing", bh ? 1.f : 0.f);
    hole.set("uSky", bh ? 1.f : star ? .35f : .10f); // near a bright object the stars look faint
    hole.set("uDoppler", 1.f);
    hole.set("uBodies", 0);
    if (bh) r.exposure = .5f;
    if (bh)
        r.fullscreen();
    else { sky(v); }
    glEnable(GL_DEPTH_TEST);
    if (bh) return;
    if (star) {
        r.exposure = .62f;
        r.bloom = .05f;
        r.contrast = 1.1f;
        drawStar(engine, sun, v, {0, 0, 0}, 1, obj.temperature, 1.1f, mat3(1), 0);
        if (engine.ov.magnetic) field(v);
        r.flush();
        return;
    }
    PlanetLook p;
    p.centre = vec3(-v.eye);
    p.sun = glm::normalize(vec3(.8f, -.55f, .28f));
    float a = float(engine.wall * .05);
    p.rot[0] = {std::cos(a), std::sin(a), 0};
    p.rot[1] = {-std::sin(a), std::cos(a), 0};
    p.sunAngle = float(.00465 / au); // near the Sun, its large disc makes the shadows soft
    forgedLook(p, made, 1 / (au * au));
    r.exposure = 1.15f;
    r.bloom = .02f;
    r.contrast = 1.18f;
    planet.draw(r, p);
    if (engine.ov.magnetic && obj.layers.iron + obj.layers.gas > .1) field(v);
    r.flush();
}

// Dipole field lines: r = L sin^2(theta).
void ForgeSpace::field(const View &v) {
    for (int q = 0; q < 12; ++q)
        for (double S : {1.6, 2.4, 3.6}) {
            vec3 l;
            for (int i = 0; i <= 48; ++i) {
                double t0 = std::asin(std::sqrt(1 / S)), th = t0 + i * (k::pi - 2 * t0) / 48,
                       R = S * sin(th) * sin(th), a = q * k::pi / 6;
                vec3 x = v.rel({R * sin(th) * cos(a), R * sin(th) * sin(a), R * cos(th)});
                if (i) engine.r.line(l, x, {.35f, .6f, 1, .6f}, {.35f, .6f, 1, .6f}, 1.5f);
                l = x;
            }
        }
}
} // namespace qc
