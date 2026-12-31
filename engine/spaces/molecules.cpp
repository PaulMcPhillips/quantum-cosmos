#include "molecules.h"
#include "../render/draw.h"
#include <algorithm>

namespace qc {
// After a jump back, the bonds and the atoms can differ. Discard the data that depends on them.
void MoleculeSpace::restored() {
    sim.topologyChanged();
    tracked.clear();
    trail.clear();
    pick = -1;
}

// Starts experiment i.
void MoleculeSpace::choose(int i) {
    preset = i;
    start();
}

// Makes the selected experiment and sets the camera and the history.
void MoleculeSpace::start() {
    sim.data = &engine.atoms;
    sim.preset(preset);
    // fs per second. A state is recorded each 100 fs.
    rate = 120;
    cam.minDist = 6;
    cam.maxDist = 160;
    if (!ready) cam.setDist(50);
    begin(100, 20000);
    census = sim.census();
    pick = -1;
    tracked.clear();
    trail.clear();
    // An experiment with ultraviolet light switches on the radiation overlay.
    if (sim.uv) engine.ov.radiation = true;
}

// The time in picoseconds.
std::string MoleculeSpace::timeText(double t) const {
    char b[40];
    snprintf(b, 40, "%.3f ps", t / 1000);
    return b;
}

// The playback speed. It tells the user when the processor cannot keep this speed.
std::string MoleculeSpace::rateText() const {
    return number(rate) + " fs per second" + (slow ? " (limit of the CPU)" : "");
}

// Calculates the steps, counts the molecules and extends the atom paths.
void MoleculeSpace::update(double dt) {
    sim.uv = engine.ov.radiation;
    Stepped::update(dt);
    // The count is slow, thus do it each 0.4 s only.
    if (engine.wall - lastCensus > .4) {
        lastCensus = engine.wall;
        sim.neighboursForUi();
        census = sim.census();
    }
    if (playing)
        for (size_t i = 0; i < tracked.size(); ++i) {
            auto &t = trail[i];
            t.push_back(sim.s.r[tracked[i]]);
            // Keep the last 500 points of each path.
            if (t.size() > 500) t.erase(t.begin());
        }
}

// Draws atoms as spheres, bonds as cylinders, then the box, the paths and the light.
void MoleculeSpace::draw(const View &v) {
    auto &r = engine.r;
    // Ambient occlusion (soft shadows), exposure and bloom (glow).
    r.ao = 1;
    r.aoRadius = 2.2f;
    r.exposure = 1.05f;
    r.bloom = .04f;
    auto &s = sim.s;
    // sel holds all atoms of the selected molecule. They glow.
    std::vector<int> sel;
    if (pick >= 0 && pick < int(s.z.size())) sim.moleculeAt(pick, &sel);
    for (size_t i = 0; i < s.z.size(); ++i) {
        auto &e = engine.atoms.elements[s.z[i] - 1];
        // The table colours are sRGB. The power 2.2 changes them to linear light.
        vec3 c = glm::pow(e.colour, vec3(2.2f));
        // Fixed colours for carbon (dark), hydrogen (white), oxygen (red) and nitrogen (blue).
        if (s.z[i] == 6) c = vec3(.035f);
        if (s.z[i] == 1) c = vec3(.75f);
        if (s.z[i] == 8) c = {.75f, .02f, .02f};
        if (s.z[i] == 7) c = {.03f, .1f, .8f};
        // Approximate van der Waals radius, angstrom.
        double vdw = s.z[i] == 1 ? 1.1 : s.z[i] < 11 ? 1.6 : 1.9;
        // "Full size" uses vdw. "Ball and stick" uses small balls, and
        // fixed sizes for positive and negative ions.
        float rad = float(style == 1    ? vdw
                          : s.charge[i] ? (s.charge[i] > 0 ? 1.0 : 1.6)
                          : s.z[i] == 1 ? .27
                                        : .30 + .012 * s.z[i]);
        // This overlay colours by partial charge: red is negative, blue is positive, grey is neutral.
        if (engine.ov.magnetic && i < sim.q.size()) {
            float q = float(glm::clamp(sim.q[i] / .8, -1., 1.));
            c = q < 0 ? glm::mix(vec3(.6f), vec3(.9f, .05f, .05f), -q)
                      : glm::mix(vec3(.6f), vec3(.05f, .15f, .95f), q);
        }
        float g = std::find(sel.begin(), sel.end(), int(i)) != sel.end() ? .7f : 0;
        // The last value makes iron (Z = 26) look like a metal.
        r.spheres.push_back({v.rel(inBox(s.r[i])), rad, vec4(c, 1), g, s.z[i] == 26 ? 1.f : 0.f});
    }
    if (style == 0)
        for (auto &b : s.bonds) {
            // d is the bond vector to the nearest periodic image of atom b.
            dvec3 a = inBox(s.r[b.a]), d = sim.wrap(s.r[b.b] - s.r[b.a]), c = inBox(s.r[b.b]);
            // Do not draw very long bonds.
            if (glm::length(d) > 3.4) continue;
            vec4 k(.32f, .34f, .38f, 1);
            // A side direction for double and triple bonds. It is at
            // right angles to the bond and to the view.
            vec3 off = glm::normalize(glm::cross(vec3(d), v.fwd) + vec3(1e-6f));
            for (int o = 0; o < b.order; ++o) {
                vec3 h = off * (float(o) - (b.order - 1) * .5f) * .2f;
                float w = b.order == 1 ? .1f : .065f;
                // Draw a half bond from each atom. Then a bond across the box edge stays correct.
                r.cylinders.push_back({v.rel(a) + h, w, v.rel(a + d * .5) + h, 0, k, k});
                r.cylinders.push_back({v.rel(c) + h, w, v.rel(c - d * .5) + h, 0, k, k});
            }
        }
    // The edges of the periodic box.
    drawBox(engine, v, sim.box, {.25f, .4f, .65f, .5f});
    if (engine.ov.paths)
        for (auto &t : trail)
            for (size_t i = 1; i < t.size(); ++i) {
                dvec3 a = inBox(t[i - 1]), b = inBox(t[i]);
                // A long segment means that the atom crossed the box edge. Do not draw it.
                if (glm::distance(a, b) > sim.box / 3) continue;
                // Old points are more transparent.
                float f = float(i) / t.size();
                r.line(v.rel(a), v.rel(b), {.3f, 1, .7f, f * .8f}, {.3f, 1, .7f, f * .8f}, 2);
            }
    // 26 violet lines fall through the box to show the light. They
    // are decoration, not the photons of the model.
    if (sim.uv)
        for (int i = 0; i < 26; ++i) {
            // A new random place each time a line starts again at the top.
            Rng g{uint64_t(i * 97 + int(engine.wall * 1.3 + i * .077) * 7919)};
            double f = std::fmod(engine.wall * 1.3 + i * .077, 1.);
            dvec3 p(g.range(-.5, .5) * sim.box, g.range(-.5, .5) * sim.box, (1 - 2 * f) * sim.box * .8);
            r.line(v.rel(p), v.rel(p + dvec3(0, 0, 3)), {.7f, .3f, 1, 0}, {.8f, .45f, 1, .9f}, 2.5f);
        }
    r.flush();
    if (!sel.empty()) engine.label(v, inBox(s.r[pick]), sim.moleculeAt(pick), ink(255, 255, 255, 255));
}

// Selects the atom under the mouse. If two atoms overlap, the nearer one wins.
void MoleculeSpace::click(const View &v, vec2 m) {
    double best = 1e30;
    pick = -1;
    for (size_t i = 0; i < sim.s.r.size(); ++i) {
        vec2 p;
        dvec3 w = inBox(sim.s.r[i]);
        if (!v.project(w, p)) continue;
        double d = glm::distance(v.eye, w);
        // The click area is the screen size of a 0.6 angstrom radius, but at least 6 pixels of the window.
        if (glm::distance(p, m) < std::max(6 * engine.r.renderScale, v.pixels(.6, d)) && d < best) {
            best = d;
            pick = int(i);
        }
    }
}
} // namespace qc
