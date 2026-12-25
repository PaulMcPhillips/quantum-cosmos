#include "tissue.h"
#include <algorithm>

namespace qc {
const std::vector<TissueSpace::Preset> &TissueSpace::presets() {
    static const std::vector<Preset> p{
        {"One egg becomes an embryo",
         "The egg divides ten times. Then each cell knows its outer side, and the ball becomes "
         "hollow. At last, the lower cells fold in: this will be the gut. A sea urchin does "
         "this in one day."},
        {"Cells find a shape",
         "1000 cells with random directions. They only know three rules about their neighbours. No "
         "cell knows the plan, but sheets, tubes and hollow spaces appear."},
        {"A ball becomes a tube",
         "All cells of a hollow ball point in one direction around it. They move between each "
         "other, and the ball becomes long and thin. Blood vessels and the gut grow in this way."},
        {"The embryo folds in",
         "The lower third of a hollow ball makes its outer sides narrow. The sheet bends, goes to "
         "the inside and becomes the first gut."},
        {"The spinal cord closes",
         "A strip in the middle of the sheet bends, and its edges meet. In this way, the tube for "
         "the brain and the spinal cord starts in week 4 of a human embryo."},
        {"Two kinds of cells sort themselves",
         "Two kinds of cells are mixed. One kind sticks more strongly. The cells move "
         "until the strong kind is in the middle, as oil and water separate."},
        {"One cell forgets the rules",
         "One cell in a healthy tissue loses its direction and divides again and again: a "
         "tumour. Radiation makes more of these cells."}};
    return p;
}

const char *TissueSpace::stage() const {
    const int n = int(tissue.s.cell.size());
    if (preset) return presets()[preset].name;
    if (tissue.s.phase >= 2) return "Gastrula: the lower cells go inside";
    if (tissue.s.phase == 1)
        return n < tissue.most ? "Blastula: a hollow ball" : "The hollow ball is complete";
    return n == 1 ? "One egg cell" : n < 16 ? "The first divisions" : "Morula: a full ball of cells";
}

void TissueSpace::choose(int i) {
    preset = std::clamp(i, 0, int(presets().size()) - 1);
    start();
}

void TissueSpace::start() {
    if (!painter) painter = std::make_unique<Cells>();
    ++seed;
    auto &t = tissue;
    for (auto &k : t.kind) k = {};
    t.unlike = 1;
    t.pressure = 0;
    t.skin = 0;
    t.squeeze = 0;
    t.stuck = false;
    opened = false;
    t.most = 1000;
    t.kind[1] = {.bend = .5f};
    t.kind[2] = {.plain = true, .divide = 260, .growing = true}; // a tumour
    t.kind[3] = {.plain = true};                                 // a dead cell
    heat = .0025;
    selected = 0;
    cut = 1;
    clear = 0;
    arrows = false;
    colours = 0;
    playing = true;
    cam.fov = .7;
    cam.target = {0, 0, 0};
    cam.minDist = 3;
    cam.maxDist = 400;
    cam.yaw = -.9;
    cam.pitch = .3;
    double end = 400, size = 62;
    rate = 14;
    switch (preset) {
    case 0:
        t.egg(10);
        t.kind[0].plain = true;
        t.kind[0].divide = 400; // 40 minutes
        t.most = 1024;
        cam.pitch = -.25; // the camera sees the lower side, because the gut starts there
        rate = 18;
        end = 1100;
        size = 58;
        break;
    case 1:
        t.ball(1000, seed);
        break;
    case 2:
        t.hollow(1000, seed, true);
        t.kind[0] = {.side = .41f, .order = .5f, .along = .09f};
        cam.pitch = .1;
        size = 90;
        break;
    case 3:
        t.hollow(1000, seed, false);
        t.lower(.2f);
        cam.pitch = -.45;
        cut = .02;
        break;
    case 4: {
        t.sheet(1300, seed);
        // The strip in the middle becomes the tube. Other cells hold its two ends.
        for (auto &c : t.s.cell) c.kind = std::abs(c.pos.x) < 9.5f && std::abs(c.pos.y) < 21;
        t.kind[0] = {.side = .8f, .order = .2f};
        t.kind[1] = {.side = .9f, .order = .1f, .bend = .5f};
        t.squeeze = .02f;
        cam.pitch = .35;
        cam.yaw = -1.2;
        size = 105;
        break;
    }
    case 5: {
        t.ball(900, seed);
        Rng g{hash64(seed)};
        for (auto &c : t.s.cell) c.kind = g.uniform() < .5;
        t.kind[0] = {.plain = true, .stick = 1.f};
        t.kind[1] = {.plain = true, .stick = 1.4f};
        t.unlike = 1.f;
        heat = .045;
        cut = 0;
        size = 48;
        break;
    }
    case 6:
        t.hollow(700, seed, false);
        t.most = 2200;
        if (!t.s.cell.empty())
            t.s.cell[t.s.cell.size() / 3].kind = 2, t.s.cell[t.s.cell.size() / 3].next = 40;
        break;
    }
    t.neighbours();
    cam.setDist(size);
    begin(4, end);
}

void TissueSpace::restored() { tissue.neighbours(); }

void TissueSpace::advance(int n) {
    auto &t = tissue;
    t.noise = float(heat);
    if (preset == 0) {
        // The rules of the cells change at two times. The state knows which changes are done, thus the result
        // is the same after a jump of the time slider.
        t.kind[0].plain = t.s.phase == 0;
        const int cells = int(t.s.cell.size());
        if (t.s.phase == 0 && cells >= 64) {
            t.s.phase = 1; // from now on, each cell knows its outer side
            t.kind[0].plain = false;
            t.outward();
        }
        if (t.s.phase == 1 && cells >= t.most && t.s.time > 5200) {
            t.s.phase = 2;
            t.lower(.2f);
        }
        // A thin layer around the embryo holds the cells together. After the ball is complete, it dissolves.
        // The radius: first the volume of the egg, later the area that all cells need side by side.
        float area = 0;
        for (auto &c : t.s.cell) area += .866f * Tissue::rest * Tissue::rest * c.size * c.size;
        const float full = std::cbrt(float(t.most)) * 1.06f, wide = std::sqrt(area / 12.566f);
        t.stuck = t.s.phase == 1;
        t.skin = t.s.phase == 0 ? full : t.s.phase == 1 ? std::max(full, wide) : 0;
    }
    // Radiation breaks the DNA of the cells. Most of these cells die. Few of them forget the rules.
    if (engine.ov.radiation && !t.s.cell.empty()) {
        Rng g{hash64(t.s.steps * 31 + 5)};
        if (g.uniform() < n * .02) {
            auto &c = t.s.cell[size_t(g.uniform() * t.s.cell.size()) % t.s.cell.size()];
            if (c.kind < 2) {
                const bool tumour = g.uniform() < .08;
                c.kind = tumour ? 2 : 3;
                if (tumour) c.next = float(t.s.time + 100);
            }
        }
    }
    t.step(n);
}

int TissueSpace::count(int kind) const {
    int n = 0;
    for (auto &c : tissue.s.cell) n += c.kind == kind;
    return n;
}

void TissueSpace::kill(uint32_t id) {
    const int i = tissue.find(id);
    if (i >= 0) tissue.s.cell[i].kind = 3;
}

void TissueSpace::divide(uint32_t id) {
    const int i = tissue.find(id);
    if (i < 0) return;
    tissue.split(size_t(i));
    tissue.neighbours();
}

void TissueSpace::mutate(uint32_t id) {
    const int i = tissue.find(id);
    if (i < 0) return;
    tissue.s.cell[i].kind = 2;
    tissue.s.cell[i].next = float(tissue.s.time + 30);
    tissue.most = std::max(tissue.most, 2200);
}

std::string TissueSpace::timeText(double t) const {
    char b[64];
    snprintf(b, 64, "%d h %02d min", int(t) / 60, int(t) % 60);
    return b;
}

std::string TissueSpace::rateText() const {
    return number(rate) + " min per second" + (slow ? " (limit of the CPU)" : "");
}

// ---------------------------------------------------------------- the picture
// The colours of the 8 families, in linear light
static vec3 familyColour(int i) {
    static const vec3 c[] = {{.05f, .22f, .62f}, {.62f, .12f, .10f}, {.06f, .42f, .22f}, {.74f, .42f, .05f},
                             {.30f, .16f, .62f}, {.05f, .45f, .52f}, {.65f, .15f, .38f}, {.38f, .50f, .10f}};
    return c[i & 7];
}

void TissueSpace::draw(const View &v) {
    auto &r = engine.r;
    if (preset == 0 && tissue.s.phase == 2 &&
        !opened) { // the interesting part is inside now: open the embryo
        cut -= .012;
        opened = cut <= .1;
    }
    r.ao = 1.2f;
    r.aoRadius = 2.2f;
    r.exposure = 1.1f;
    r.bloom = .04f;
    r.contrast = 1.12f;
    r.vignette = .45f;
    const auto &cell = tissue.s.cell;
    const int n = int(cell.size());
    bodies.resize(n);
    kinds.resize(n);
    float R = 1; // radius of the tissue
    for (auto &c : cell) R = std::max(R, glm::length(c.pos) + c.size);
    for (int i = 0; i < n; ++i) {
        const auto &c = cell[i];
        vec3 colour = c.kind == 0   ? vec3(.13f, .30f, .46f)
                      : c.kind == 1 ? vec3(.70f, .22f, .06f)
                      : c.kind == 2 ? vec3(.42f, .06f, .20f)
                                    : vec3(.16f, .15f, .13f);
        if (preset == 5)
            colour = c.kind == 0 ? vec3(.10f, .42f, .50f) : c.kind == 1 ? vec3(.78f, .34f, .08f) : colour;
        if (colours == 1 && c.kind < 2) colour = familyColour(c.family);
        if (colours == 3 && c.kind < 2)
            colour = glm::mix(vec3(.75f, .45f, .10f), vec3(.06f, .20f, .55f), std::min(1.f, c.age / 10.f));
        if (colours == 2) { // blue outside, orange inside
            const float s = glm::dot(c.p, glm::normalize(v.rel(dvec3(c.pos)))) * -.5f + .5f;
            colour = glm::mix(vec3(.80f, .32f, .06f), vec3(.06f, .28f, .62f), s);
        }
        auto &b = bodies[i];
        b.pos = c.pos;
        b.radius = c.size * 1.42f;
        b.colour = vec4(colour, 1);
        const float open_ = c.kind == 2 ? .52f : .40f; // a tumour cell has a large nucleus
        b.nucleus = vec4(c.kind == 2 ? vec3(.10f, .01f, .10f) : vec3(.07f, .06f, .26f), open_);
        b.glow = c.id == selected ? .8f : 0;
        b.flat_ = 0;
        kinds[i] = uint8_t(std::min(c.kind, 63));
    }
    // Pulled back far enough to see the whole sheet, the single cells disappear. They then melt into one
    // skin, one layer of muscle and one lump of tumour, which is how a tissue looks to the naked eye.
    static const std::vector<uint8_t> noKinds;
    Cells::melt(bodies, colours == 0 ? kinds : noKinds, Cells::meltAt(v, dvec3(0), bodies));
    // Only neighbours can touch, and the model has a list of them. The walls come after the melt, thus
    // they fit the new radii.
    Cells::makeWalls(bodies, walls, [&](int i, auto f) { tissue.near(i, f); });
    CellsLook look;
    // The cut faces the camera, a little from its side. Thus you see the wall and the hollow space.
    const vec3 side = glm::normalize(-v.fwd + v.right * .55f + v.up * .25f);
    look.cut = vec4(side, cut < 1 ? float(cut) * R : 1e9f);
    look.reach = R * 1.2f;
    look.clear = float(clear);
    painter->draw(v, bodies, walls, look, r.framebuffer(), r.w, r.h);
    if (arrows)
        for (int i = 0; i < n; ++i) {
            if (glm::dot(cell[i].pos, side) > look.cut.w || cell[i].kind > 1) continue;
            const dvec3 a = cell[i].pos + cell[i].p * .9f, b = cell[i].pos + cell[i].p * 2.6f;
            r.line(v.rel(a), v.rel(b), {.3f, .8f, 1, .9f}, {.9f, 1, 1, .9f}, 2);
        }
    if (engine.ov.radiation) // gamma rays go through the tissue
        for (int i = 0; i < 14; ++i) {
            const double f = std::fmod(engine.wall * 1.3 + i * .381966, 1.);
            Rng g{hash64(i * 77 + uint64_t(engine.wall * 1.3 + i * .381966) * 1013)};
            const dvec3 d = glm::normalize(dvec3(g.normal() * .3, g.normal() * .3, -1)),
                        c(g.range(-R, R), g.range(-R, R), 0), q = c - d * (R * 2.2 * (1 - 2 * f));
            r.line(v.rel(q), v.rel(q - d * (R * .5)), {1, .75f, .25f, .9f}, {1, .5f, .1f, 0}, 2);
        }
    if (engine.ov.labels && n) {
        if (preset == 0) engine.label(v, dvec3(0, 0, R * 1.12), stage(), ink(190, 215, 245, 230));
        const int i = tissue.find(selected);
        if (i >= 0) engine.label(v, cell[i].pos, "cell " + std::to_string(selected), ink(255, 235, 170));
    }
    r.flush();
}

void TissueSpace::click(const View &v, vec2 m) {
    // The ray of the mouse. The nearest cell on it gets the selection.
    const vec2 ndc(m.x / v.w * 2 - 1, 1 - m.y / v.h * 2);
    const dvec3 d = glm::normalize(dvec3(v.fwd) + dvec3(v.right) * double(ndc.x * v.tanHalf * v.aspect()) +
                                   dvec3(v.up) * double(ndc.y * v.tanHalf));
    float R = 1;
    for (auto &c : tissue.s.cell) R = std::max(R, glm::length(c.pos) + c.size);
    const vec3 side = glm::normalize(-v.fwd + v.right * .55f + v.up * .25f);
    double best = 1e300;
    uint32_t hit = 0;
    for (auto &c : tissue.s.cell) {
        if (cut < 1 && glm::dot(c.pos, side) > cut * R) continue; // this cell is cut away
        const dvec3 q = dvec3(c.pos) - v.eye;
        const double b = glm::dot(q, d), r = c.size * 1.15, h = r * r - glm::dot(q - d * b, q - d * b);
        if (h > 0 && b - std::sqrt(h) < best && b > 0) best = b - std::sqrt(h), hit = c.id;
    }
    selected = hit;
}

bool TissueSpace::cancel() {
    if (!selected) return false;
    selected = 0;
    return true;
}

void TissueSpace::describe(Properties &p) {
    auto &a = tissue.kind[0], &b = tissue.kind[1];
    p.group("Rules of the cells");
    p.number("side", "Side by side", a.side,
             {.least = 0,
              .most = 1,
              .help = "The outer sides of two neighbours point in the same direction. This makes a sheet",
              .wiki = "maths-tissue-rules",
              .format = "%.2f"});
    p.number("order", "The same direction", a.order,
             {.least = 0,
              .most = 1,
              .help = "The cells agree on one direction in the sheet",
              .wiki = "maths-tissue-rules",
              .format = "%.2f"});
    p.number("along", "Longer and thinner", a.along,
             {.least = 0,
              .most = .4,
              .help = "The cells move between each other. The sheet becomes a tube",
              .format = "%.2f"});
    p.number("bend", "The lower cells bend", b.bend,
             {.unit = "rad",
              .least = 0,
              .most = .8,
              .help = "The outer side of these cells becomes narrow. The sheet folds in",
              .format = "%.2f"});
    p.number("glue", "Glue between two kinds", tissue.unlike, {.least = .3, .most = 1.5, .format = "%.2f"});
    p.number("motion", "Random motion", heat, {.least = 0, .most = .15, .format = "%.3f"});
    p.number("water", "Water pressure inside", tissue.pressure, {.least = 0, .most = .1, .format = "%.3f"});
    p.number(
        "cycle", "Time between two divisions", [this] { return tissue.kind[0].divide * unitMinutes; },
        [this](double v) { tissue.kind[0].divide = v / unitMinutes; },
        {.unit = "min", .least = 0, .most = 120, .help = "0 = no divisions", .format = "%.0f"});
    p.whole("most", "Largest number of cells", tissue.most, {.least = 1, .most = 4000});
    p.group("Picture");
    p.choice(
        "colours", "Colours", colours,
        {"Kinds of cells", "Families of the first 8 cells", "Outer and inner sides", "Number of divisions"});
    p.number("cut", "Cut", cut,
             {.least = -.9, .most = 1, .help = "1: closed. 0: open to the middle", .format = "%.2f"});
    p.number("clear", "Transparent", clear, {.least = 0, .most = 1, .format = "%.2f"});
    p.toggle("arrows", "Arrows on the outer sides", arrows);
    p.group("Measurements");
    p.fact("stage", "Step", [this] { return std::string(stage()); });
    p.measure("cells", "Cells", [this] { return double(tissue.s.cell.size()); }, {.format = "%.0f"});
    p.measure("neighbours", "Neighbours of each cell", [this] { return double(tissue.touching()); },
              {.format = "%.1f"});
    p.measure("hollow", "Hollow", [this] { return tissue.hollowness() * 100; },
              {.unit = "%", .help = "0: a full ball. 100: all cells are on the surface", .format = "%.0f"});
    p.measure("tumour", "Tumour cells", [this] { return double(count(2)); }, {.format = "%.0f"});
    p.group("Selected cell");
    p.fact("cell", "Cell", [this] {
        const int i = tissue.find(selected);
        if (i < 0) return std::string("Click a cell");
        auto &c = tissue.s.cell[i];
        const char *kind[] = {"outer layer", "inner layer", "tumour", "dead"};
        return std::to_string(c.id) + ", " + kind[c.kind & 3] + ", " + std::to_string(c.age) + " divisions";
    });
    p.action("divide", "Divide this cell", [this] { divide(selected); });
    p.action(
        "kill", "Destroy this cell", [this] { kill(selected); },
        "A laser destroys the cell. Its neighbours close the hole");
    p.action(
        "mutate", "Make it a tumour cell", [this] { mutate(selected); },
        "The cell forgets the rules and divides without end");
}
} // namespace qc
