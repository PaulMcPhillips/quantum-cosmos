#include "membrane.h"
#include "../render/draw.h"

namespace qc {
// Starts experiment i.
void MembraneSpace::choose(int i) {
    preset = i;
    start();
}

// Makes the membrane and sets the camera. The genomes are made only at the first start.
void MembraneSpace::start() {
    sim.reset(preset, lipids);
    // tau per second.
    rate = 2.5;
    cam.minDist = 8;
    cam.maxDist = 220;
    if (!ready) evo.reset(600, 5);
    cam.setDist(sim.box * (preset == 1 ? 1.5 : 1.35));
    // A state each 1 tau. The slider goes to 200 tau at the start.
    begin(1, 200);
}

// 1 tau = 0.01 microseconds.
std::string MembraneSpace::timeText(double t) const {
    char b[48];
    snprintf(b, 48, "%.2f \u00b5s", t * .01);
    return b;
}

// The playback speed in nanoseconds per second (1 tau = 10 ns).
std::string MembraneSpace::rateText() const {
    return number(rate * 10) + " ns per second" + (slow ? " (limit of the CPU)" : "");
}

// Runs the membrane, then the evolution model, then the membrane measurements.
void MembraneSpace::update(double dt) {
    Stepped::update(dt);
    // Radiation multiplies the copy errors by 12. The limit is 0.7.
    evo.mutation = std::min(.7, mutation * (engine.ov.radiation ? 12 : 1));
    if (evolve && playing) {
        // 12 generations for each second of real time.
        carryEvo += dt * 12;
        while (carryEvo >= 1) {
            evo.step();
            carryEvo -= 1;
        }
    }
    // The measurements are slow, thus do them each 0.5 s only.
    if (engine.wall - last > .5) {
        last = engine.wall;
        groups = sim.clusters(&big);
        order = sim.order();
    }
}

// Draws the lipids, the genome coil, the radiation and the box.
void MembraneSpace::draw(const View &v) {
    auto &r = engine.r;
    r.ao = 1;
    r.aoRadius = 3;
    r.exposure = 1.1f;
    r.bloom = .06f;
    vec3 side = v.right;
    auto &s = sim.s;
    // "Cut open" applies to the vesicle experiments only.
    bool clip = cut && preset >= 2;
    // Three beads make one lipid: one head and two tail beads.
    for (size_t i = 0; i + 2 < s.r.size(); i += 3) {
        // Hide the lipids on the near right side, thus you can see into the vesicle.
        if (clip && glm::dot(s.r[i], vec3(v.fwd)) < -.3f && glm::dot(s.r[i], side) > -1.f) continue;
        for (int b = 0; b < 3; ++b)
            // The head is blue and larger. The tails are orange.
            r.spheres.push_back({v.rel(s.r[i + b]), b ? .43f : .52f,
                                 b ? vec4(.85f, .52f, .16f, 1) : vec4(.05f, .42f, .62f, 1)});
    }
    if (preset >= 2 && !evo.s.genome.empty()) {
        // Find the genome that is most similar to the target sequence.
        uint64_t g = evo.s.genome[0];
        int bst = 0;
        for (auto x : evo.s.genome)
            if (evo.matches(x) > bst) {
                bst = evo.matches(x);
                g = x;
            }
        // One colour for each of the four RNA letters. Each letter uses 2 bits of the genome.
        static const vec3 col[] = {{.9f, .15f, .15f}, {.95f, .75f, .1f}, {.15f, .8f, .3f}, {.2f, .4f, 1}};
        // R is the distance of each coil from the centre. Two vesicles have one coil each.
        float R = preset == 2 ? 0 : (sim.box - 10) / 4 + .6f;
        for (int side_ = 0; side_ < (preset == 2 ? 1 : 2); ++side_)
            for (int i = 0; i < Evolution::L; ++i) {
                // A helix: 0.62 rad and 0.24 length units for each letter.
                // It turns slowly. This is a picture only.
                // p is the backbone bead and c is the letter, nearer to the axis.
                float a = i * .62f + float(engine.wall) * .15f, z = (i - 15.5f) * .24f;
                vec3 p(std::cos(a) * 1.1f + (preset == 2 ? 0
                                             : side_     ? R
                                                         : -R),
                       std::sin(a) * 1.1f, z),
                    c(p.x - std::cos(a) * .55f, std::sin(a) * .55f, z);
                r.spheres.push_back({v.rel(p), .3f, {.55f, .57f, .62f, 1}});
                r.spheres.push_back({v.rel(c), .3f, vec4(col[g >> (2 * i) & 3], 1), .3f});
            }
    }
    // 40 violet lines show the radiation. They are decoration only.
    if (engine.ov.radiation)
        for (int i = 0; i < 40; ++i) {
            Rng g{uint64_t(i * 97 + int(engine.wall * 1.5 + i * .077) * 7919)};
            double f = std::fmod(engine.wall * 1.5 + i * .077, 1.);
            dvec3 p(g.range(-.6, .6) * sim.box, g.range(-.6, .6) * sim.box, (1 - 2 * f) * sim.box);
            r.line(v.rel(p), v.rel(p + dvec3(0, 0, 4)), {.7f, .3f, 1, 0}, {.8f, .45f, 1, .9f}, 2.5f);
        }
    drawBox(engine, v, sim.box, {.2f, .5f, .6f, .35f});
    r.flush();
}
} // namespace qc
