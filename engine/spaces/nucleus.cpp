#include "nucleus.h"
#include <algorithm>

namespace qc {
// The short description of the space.
const char *NucleusSpace::info() const {
    return "Protons and neutrons, with three quarks in each. The nuclear force holds them together "
           "against the electric repulsion of the protons. The number of protons selects the element.";
}

// Makes the nucleus and sets the camera.
void NucleusSpace::start() {
    sim.data = &engine.atoms;
    sim.set(z, n);
    // rate is in fm/c for each second of real time. The camera
    // distance grows with A^(1/3), as the radius does.
    rate = 25;
    cam.minDist = 3;
    cam.maxDist = 70;
    cam.setDist(6 + 4.2 * std::cbrt(z + n));
    // Record a state each 5 fm/c. The time slider goes to 600 fm/c at the start.
    begin(5, 600);
}

// Makes a new nucleus after a change of z or n, and clears the recorded history.
void NucleusSpace::rebuild() {
    sim.set(z, n);
    begin(5, 600);
    cam.wantDist = 6 + 4.2 * std::cbrt(z + n);
}

// Draws the nucleons, the quarks, the magnetic moment lines and the particles from decays.
void NucleusSpace::draw(const View &v) {
    auto &r = engine.r;
    // Renderer settings: ambient occlusion (soft shadows between
    // near spheres), exposure and bloom (glow).
    r.ao = .8f;
    r.aoRadius = 1.2f;
    r.exposure = 1.1f;
    r.bloom = .06f;
    float t = float(sim.s.time);
    for (size_t i = 0; i < sim.s.r.size(); ++i) {
        // rel() gives the position relative to the camera, which keeps the precision in float.
        vec3 p = v.rel(sim.s.r[i]);
        bool pr = sim.s.proton[i];
        // Protons are red and neutrons are grey-blue. The colour is a convention only.
        vec3 c = pr ? vec3(.9f, .13f, .1f) : vec3(.35f, .42f, .52f);
        // 0.84 fm is approximately the charge radius of a proton.
        // The sphere is transparent to show the quarks.
        r.spheres.push_back({p, .84f, vec4(c, quarks ? .38f : 1.f)});
        if (quarks) { // three quarks move at almost the speed of light. The lines are the gluon field
                      // (string tension 0.9 GeV/fm).
            // This is a schematic picture. The quark positions do not come from a simulation.
            // cc holds the three "colour charges" of quantum chromodynamics: red, green and blue.
            vec3 q[3], cc[3] = {{1, .12f, .1f}, {.15f, 1, .2f}, {.2f, .35f, 1}};
            // A different phase for each nucleon, thus the nucleons do not move in the same way.
            float ph = float(i) * 2.1f;
            for (int k = 0; k < 3; ++k) {
                // Each quark follows a small closed path. 2.0944 rad =
                // 120 degrees, which keeps the quarks apart.
                float a = t * (.55f + .1f * k) + ph + k * 2.0944f;
                vec3 o(std::cos(a) * .4f, std::sin(a * 1.13f + ph) * .4f, std::sin(a * .81f + k + ph) * .36f);
                q[k] = p + o;
                // The colour of each quark changes with time, to show the exchange of colour by gluons.
                r.spheres.push_back({q[k], .13f, vec4(cc[(k + int(t * .4f + i)) % 3], 1), .7f});
            }
            // Join the three quarks at their centre with "Y" shaped lines.
            vec3 m = (q[0] + q[1] + q[2]) / 3.f;
            for (int k = 0; k < 3; ++k) r.line(q[k], m, {1, .9f, .6f, .75f}, {1, .9f, .6f, .75f}, 2.2f);
        }
        if (engine.ov.magnetic) {
            // The arrow is the magnetic moment. Nucleons of the same type make pairs with opposite spins,
            // thus the spin changes its sign from one nucleon to the next of this type. The moment of a
            // neutron points against its spin. The length of the arrow is proportional to the moment.
            int same = 0;
            for (size_t q = 0; q < i; ++q) same += sim.s.proton[q] == sim.s.proton[i];
            double spin = same % 2 ? -1 : 1, moment = pr ? 2.793 : -1.913, a = sim.s.time * .02 + i,
                   half = .5 * std::abs(moment);
            dvec3 m = glm::normalize(dvec3(.35 * cos(a), .35 * sin(a), spin * (moment > 0 ? 1 : -1))),
                  side = glm::normalize(glm::cross(m, dvec3(v.fwd))), tip = sim.s.r[i] + m * half;
            vec4 col = pr ? vec4(1, .55f, .3f, .95f) : vec4(.4f, .7f, 1, .95f);
            r.line(v.rel(sim.s.r[i] - m * half), v.rel(tip), col * .5f, col, 3);
            for (double q : {-1., 1.})
                r.line(v.rel(tip), v.rel(tip - m * .4 + side * (.22 * q)), col, col, 3);
        }
    }
    // Draw the particles that leave the nucleus. The tables below use the order of Nucleus::Tracer.
    for (auto &q : sim.s.rays) {
        static const vec4 c[] = {{.3f, .6f, 1, 1},    {1, .4f, .8f, 1}, {.7f, .7f, .7f, .5f}, {1, 1, .4f, 1},
                                 {.6f, .65f, .8f, 1}, {1, .3f, .2f, 1}, {1, .75f, .3f, 1}};
        static const char *nm[] = {"electron", "positron", "neutrino",      "gamma photon",
                                   "neutron",  "proton",   "alpha particle"};
        vec3 p = v.rel(q.r);
        vec4 k = c[q.type];
        // Larger particles get larger spheres: alpha (type 6), then
        // neutron and proton. The others are small.
        r.spheres.push_back({p, q.type == 6 ? 1.3f : q.type >= 4 ? .8f : .22f, vec4(vec3(k), 1), 2});
        // A tail of 7 fm shows the direction. It fades to transparent.
        if (engine.ov.paths || engine.ov.radiation)
            r.line(p, p - vec3(glm::normalize(q.v)) * 7.f, k, vec4(vec3(k), 0), 3);
        engine.label(v, q.r, nm[q.type], ink(230, 230, 200, 255));
    }
    r.flush();
    if (!engine.ov.labels) return;
    // The name of the nucleus, a little above it. During a collision, each nucleus has its own name.
    const dvec3 above(0, 0, 1.6 * std::cbrt(sim.s.r.size() + 1.) + 1.2);
    dvec3 at(0);
    for (int g = 0; g < 2 && sim.s.flying; ++g) {
        const std::string name = sim.label(g, at);
        engine.label(v, at + above * .7, name, ink(255, 255, 255, 255));
    }
    if (!sim.s.flying) engine.label(v, above, sim.label(), ink(255, 255, 255, 255));
}

// Starts a new collision of the two selected nuclei and moves the camera back to show both.
void NucleusSpace::fire() {
    sim.collide(tz, tn, pz, pn, energy);
    // The nuclei start about 9 fm from the contact. Select the clock so that the flight needs about 4 s.
    const double a = tz + tn, b = pz + pn, mu = 939 * a * b / (a + b);
    rate = std::clamp(9 / std::sqrt(2 * energy / mu) / 4, 10., 200.);
    begin(5, 600);
    cam.wantDist = 42;
    playing = true;
}
} // namespace qc
