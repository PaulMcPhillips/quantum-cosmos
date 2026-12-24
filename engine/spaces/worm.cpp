#include "worm.h"
#include <algorithm>

namespace qc {
const std::vector<WormSpace::Preset> &WormSpace::presets() {
    static const std::vector<Preset> p{
        {"From one cell to a worm",
         "Each cell of this embryo follows its measured path. Researchers found every cell of "
         "the worm C. elegans in a microscope. It is the only animal with a complete family "
         "tree: 1332 cells, and the plan is the same in every embryo.",
         0},
        {"The first divisions",
         "The egg divides into unequal halves. Already the first two cells are different: AB "
         "builds the skin and most nerves, P1 builds the gut, the muscles and the germ cells.",
         0},
        {"The kinds of cells appear",
         "After about four hours, the cells stop dividing. Each one now has its work: skin, "
         "muscle, nerve, gut, throat. The colours show these kinds.",
         150},
        {"Cells that must die",
         "131 cells of the worm die in a planned way. Their death is part of the plan, not an "
         "error. This discovery won the Nobel Prize in 2002.",
         180},
        {"The worm takes its shape",
         "The ball of cells becomes long and thin. The body coils three times in the egg. "
         "After 14 hours, the young worm hatches.",
         330}};
    return p;
}

void WormSpace::choose(int i) {
    preset = std::clamp(i, 0, int(presets().size()) - 1);
    start();
}

void WormSpace::start() {
    if (!painter) painter = std::make_unique<Cells>();
    if (!embryo.ready()) embryo.load(findPath("data"));
    clock = presets()[preset].start;
    rate = preset == 1 ? 3 : 8;
    colours = preset == 3 ? 0 : preset == 1 ? 1 : 0;
    cut = 1;
    shell = true;
    tracks = false;
    follow = false;
    selected = preset == 1 ? find("AB") : -1;
    playing = true;
    cam.fov = .7;
    cam.target = {0, 0, 0};
    cam.minDist = 8;
    cam.maxDist = 900;
    cam.yaw = -1.35;
    cam.pitch = .22;
    cam.setDist(preset == 4 ? 190 : 120);
    shown = -1;
    autoDist = -1;
    makeBody();
}

// ---------------------------------------------------------------- the young worm
void WormSpace::makeBody() {
    body.clear();
    bodyOf.clear();
    if (!embryo.ready()) return;
    std::vector<int> last;
    embryo.living(measured, last);
    float lo = 1e9f, hi = -1e9f;
    for (int i : last) {
        const float x = embryo.place(i, measured).x;
        lo = std::min(lo, x);
        hi = std::max(hi, x);
    }
    for (int i : last) {
        const vec3 p = embryo.place(i, measured);
        Body b;
        b.along = std::clamp((p.x - lo) / std::max(1.f, hi - lo), 0.f, 1.f);
        b.across = vec3(0, p.y, p.z);
        body.push_back(b);
        bodyOf.push_back(i);
    }
}

// Length of the body. The ball of cells is 44 micrometres long, and the young worm is 250 micrometres long.
double WormSpace::bodyLength(double minute) const {
    const double s = std::clamp((minute - measured) / (hatch - measured), 0., 1.);
    return 44 * (1 + 4.68 * s * s * (3 - 2 * s) / 1); // slow at the start, then faster
}

// The body keeps its volume: V = pi r^2 L. Thus it becomes thin while it becomes long.
float WormSpace::bodyRadius(double minute) const {
    return float(std::sqrt(eggVolume / (k::pi * bodyLength(minute))));
}

// The middle line of the body. In the egg it is a coil with up to three turns. Outside, it is a wave that
// moves from the head to the tail, and the worm goes forward.
dvec3 WormSpace::axis(double along, double minute, vec3 *forward) const {
    const double L = bodyLength(minute);
    const double u = std::clamp(along, 0., 1.);
    dvec3 p;
    double dx = 1, dy = 0, dz = 0;
    if (minute < hatch) {
        // A coil inside the egg. The body must stay in the shell, thus the radius of the coil is the free
        // space between the shell and the body. The number of turns follows from the length of the body.
        const double R = std::max(2.5, 12.2 - bodyRadius(minute));
        const double turns = std::sqrt(std::max(0., L * L - 40 * 40)) / (2 * k::pi * R);
        const double a = (u - .5) * turns * 2 * k::pi;
        p = {(u - .5) * 40, std::cos(a) * R, std::sin(a) * R};
        dx = 40;
        dy = -std::sin(a) * R * turns * 2 * k::pi;
        dz = std::cos(a) * R * turns * 2 * k::pi;
    } else {
        // Crawling: a wave with 1.6 periods moves backwards, and the body goes forward.
        const double t = minute - hatch, w = 2 * k::pi * (u * 1.6 - t * .55);
        const double A = 14 * std::min(1., t / 12);
        p = {(u - .5) * L, std::sin(w) * A, 0};
        dx = L;
        dy = std::cos(w) * A * 2 * k::pi * 1.6;
        p.x -= t * 2.2; // the worm leaves the shell of the egg
    }
    if (forward) *forward = glm::normalize(vec3(dx, dy, dz));
    return p;
}

vec3 WormSpace::late(int i, double minute) const {
    const Body &b = body[i];
    vec3 fwd;
    const dvec3 mid = axis(b.along, minute, &fwd);
    // A frame that follows the body: `up` stays as near to the z axis as possible.
    const vec3 side = glm::normalize(glm::cross(vec3(0, 0, 1), fwd)), up = glm::cross(fwd, side);
    const float shrink = bodyRadius(minute) / 12.5f;
    return vec3(mid) + side * (b.across.y * shrink) + up * (b.across.z * shrink);
}

int WormSpace::find(const std::string &tree) const {
    for (size_t i = 0; i < embryo.cell.size(); ++i)
        if (embryo.cell[i].tree == tree) return int(i);
    return -1;
}

int WormSpace::dead() const {
    int n = 0;
    for (auto &c : embryo.cell) n += c.kind == Embryo::Dies && clock > c.last;
    return n;
}

std::string WormSpace::stage() const {
    if (clock >= hatch) return "The young worm has left the egg";
    if (clock >= measured) return "Model: the body becomes longer and coils in the egg";
    const int n = living();
    if (clock < 3) return "The egg: one cell";
    if (n < 30) return "The first divisions";
    if (n < 180) return "The cells move to their places";
    if (n < 500) return "The kinds of cells appear";
    return "All cells are in place";
}

void WormSpace::select(int cell) {
    selected = cell >= 0 && cell < int(embryo.cell.size()) ? cell : -1;
    // The cell must exist at this time, else the view jumps to the time of its birth.
    if (selected >= 0 && clock < embryo.cell[selected].first) clock = embryo.cell[selected].first;
}

void WormSpace::update(double dt) {
    if (playing) clock = std::min(end_, clock + rate * dt);
    // The measurement ends, but the model of the young worm runs on. The slider becomes longer before
    // the clock reaches its end.
    if (clock > end_ * .95) end_ *= 1.5;
    if (clock < measured) embryo.living(clock, live);
    // The young worm becomes six times as long as the egg. The camera goes back with it, but only while the
    // user does not move it: `autoDist` holds the last value that this function set.
    if (clock > measured) {
        // The young worm crawls away from the shell of the egg. The camera stays at the middle of its body.
        if (clock > hatch) cam.target = axis(.5, clock);
        const double need = std::max(34., bodyLength(clock) * 1.15);
        if (autoDist < 0 || std::abs(cam.wantDist - autoDist) < autoDist * .01) {
            cam.wantDist = std::clamp(std::max(cam.wantDist, need), cam.minDist, cam.maxDist);
            autoDist = cam.wantDist;
        }
    }
    changesUntil(clock);
}

std::string WormSpace::timeText(double t) const {
    char b[64];
    snprintf(b, 64, "%d h %02d min", int(t) / 60, int(t) % 60);
    return b;
}

std::string WormSpace::rateText() const { return number(rate) + " min per second"; }

// ---------------------------------------------------------------- the picture
void WormSpace::draw(const View &v) {
    auto &r = engine.r;
    r.ao = 1.2f;
    r.aoRadius = 3.f;
    r.exposure = 1.1f;
    r.bloom = .05f;
    r.contrast = 1.14f;
    r.vignette = .45f;
    if (!embryo.ready()) {
        engine.label(v, dvec3(0), "The data of the worm is missing: python tools/fetch_data.py worm",
                     ink(255, 160, 140));
        return;
    }
    const bool model = clock >= measured;
    if (!model && shown != clock) {
        shown = clock;
        embryo.living(clock, live);
    }
    const int n = model ? int(body.size()) : int(live.size());
    bodies.resize(n);
    // The cells fill the egg: their radius comes from the volume of the egg and their number.
    const float R =
        model ? bodyRadius(clock) * .40f : std::max(1.6f, 13.5f / std::cbrt(float(std::max(1, n))) * 2.1f);
    for (int i = 0; i < n; ++i) {
        const int c = model ? bodyOf[i] : live[i];
        const auto &cell = embryo.cell[c];
        const vec3 p = model ? late(i, clock) : embryo.place(c, clock);
        vec3 colour = Embryo::kindColour(cell.kind);
        if (colours == 1) {
            static const vec3 fam[] = {{.06f, .20f, .58f}, {.60f, .14f, .06f}, {.06f, .40f, .20f},
                                       {.66f, .42f, .05f}, {.34f, .14f, .56f}, {.05f, .42f, .50f},
                                       {.60f, .14f, .36f}, {.36f, .46f, .10f}};
            colour = fam[cell.family & 7];
        }
        if (colours == 2)
            colour = glm::mix(vec3(.70f, .40f, .06f), vec3(.06f, .22f, .56f),
                              std::min(1.f, float(cell.tree.size()) / 11));
        if (colours == 3) { // the selected cell and all cells that come from it
            bool mine = false;
            for (int k = c; k >= 0; k = embryo.cell[k].mother)
                if (k == selected) {
                    mine = true;
                    break;
                }
            colour = mine ? vec3(.75f, .35f, .03f) : vec3(.10f, .17f, .26f);
        }
        // A cell that will die becomes dark and small.
        float size = R;
        if (cell.kind == Embryo::Dies && !model) {
            const float left = float(cell.last - clock);
            if (left < 12) {
                colour = glm::mix(vec3(.06f, .05f, .05f), colour, std::clamp(left / 12, 0.f, 1.f));
                size *= .6f + .4f * std::clamp(left / 12, 0.f, 1.f);
            }
        }
        auto &b = bodies[i];
        b.pos = p;
        b.radius = size * 1.35f;
        b.colour = vec4(colour, 1);
        b.nucleus = vec4(vec3(.05f, .05f, .18f), .42f);
        b.glow = c == selected ? .9f : 0;
        b.flat_ = model ? .35f : 0;
    }
    // Which cells can touch? A simple grid is not necessary for 600 cells: each cell tests all others that
    // are near enough. The list of walls then keeps only the nearest ones.
    Cells::makeWalls(bodies, walls, [&](int i, auto f) {
        for (int j = 0; j < n; ++j)
            if (j != i && glm::distance(bodies[i].pos, bodies[j].pos) < bodies[i].radius + bodies[j].radius)
                f(j);
    });
    CellsLook look;
    const vec3 side = glm::normalize(-v.fwd + v.right * .5f + v.up * .3f);
    look.cut = vec4(side, cut < 1 ? float(cut) * 26 : 1e9f);
    look.focus = cam.target;
    look.reach = model && clock > hatch ? 120 : 34;
    painter->draw(v, bodies, walls, look, r.framebuffer(), r.w, r.h);
    // The shell of the egg
    if (shell && clock < hatch + 30) {
        const float fade = clock < hatch ? 1 : 1 - float(clock - hatch) / 30;
        const int rings = 22;
        for (int i = 0; i <= rings; ++i) {
            const double a = i * 2 * k::pi / rings, b = (i + 1) * 2 * k::pi / rings;
            for (int k = 0; k < 2; ++k) { // two circles: one around x, one around z
                const dvec3 p = k ? dvec3(26 * std::cos(a), 12.6 * std::sin(a), 0)
                                  : dvec3(26 * std::cos(a), 0, 12.6 * std::sin(a));
                const dvec3 q = k ? dvec3(26 * std::cos(b), 12.6 * std::sin(b), 0)
                                  : dvec3(26 * std::cos(b), 0, 12.6 * std::sin(b));
                r.line(v.rel(p), v.rel(q), {.45f, .62f, .80f, .30f * fade}, {.45f, .62f, .80f, .30f * fade},
                       1.6f);
            }
        }
    }
    // The paths of the cells in the last 30 minutes
    if ((tracks || engine.ov.paths) && !model && tracks)
        for (int i = 0; i < n; ++i) {
            const int c = live[i];
            const double from = std::max(double(embryo.cell[c].first), clock - 30);
            dvec3 before = embryo.place(c, from);
            for (double t = from + 3; t <= clock; t += 3) {
                const dvec3 q = embryo.place(c, t);
                const float f = float((t - from) / std::max(1., clock - from));
                r.line(v.rel(before), v.rel(q), {.5f, .7f, 1, .05f}, {.6f, .8f, 1, .45f * f}, 1.4f);
                before = q;
            }
        }
    if (engine.ov.radiation && !model) // ultraviolet light, which breaks the DNA
        for (int i = 0; i < 16; ++i) {
            const double f = std::fmod(engine.wall * 1.1 + i * .381966, 1.);
            Rng g{hash64(i * 31 + uint64_t(engine.wall * 1.1 + i * .381966) * 977)};
            const dvec3 a(g.range(-24, 24), g.range(-12, 12), 30 - 70 * f);
            r.line(v.rel(a), v.rel(a + dvec3(0, 0, 7)), {.6f, .35f, 1, 0}, {.75f, .5f, 1, .85f}, 2);
        }
    if (selected >= 0 && embryo.alive(selected, clock) && !model) {
        const auto &c = embryo.cell[selected];
        const dvec3 p = embryo.place(selected, clock);
        engine.label(v, p, c.name.empty() ? c.tree : c.tree + "  " + c.name, ink(255, 225, 150));
        if (follow) cam.target = p;
    }
    if (engine.ov.labels) {
        engine.label(v, dvec3(0, 0, 20), stage(), ink(185, 210, 245, 230));
        if (!model) { // the head and the tail of the embryo
            engine.label(v, dvec3(-25, 0, 0), "nose", ink(150, 180, 220, 160));
            engine.label(v, dvec3(25, 0, 0), "tail", ink(150, 180, 220, 160));
        }
    }
    r.flush();
}

void WormSpace::click(const View &v, vec2 m) {
    if (!embryo.ready() || clock >= measured) return;
    const vec2 ndc(m.x / v.w * 2 - 1, 1 - m.y / v.h * 2);
    const dvec3 d = glm::normalize(dvec3(v.fwd) + dvec3(v.right) * double(ndc.x * v.tanHalf * v.aspect()) +
                                   dvec3(v.up) * double(ndc.y * v.tanHalf));
    double best = 1e300;
    int hit = -1;
    const vec3 side = glm::normalize(-v.fwd + v.right * .5f + v.up * .3f);
    for (size_t i = 0; i < bodies.size() && i < live.size(); ++i) {
        if (cut < 1 && glm::dot(bodies[i].pos, side) > cut * 26) continue;
        const dvec3 q = dvec3(bodies[i].pos) - v.eye;
        const double b = glm::dot(q, d), rad = bodies[i].radius * .9;
        const double h = rad * rad - glm::dot(q - d * b, q - d * b);
        if (h > 0 && b > 0 && b - std::sqrt(h) < best) best = b - std::sqrt(h), hit = live[i];
    }
    selected = hit;
}

bool WormSpace::cancel() {
    if (selected < 0 && !follow) return false;
    selected = -1;
    follow = false;
    return true;
}

void WormSpace::describe(Properties &p) {
    p.group("Picture");
    p.choice(
        "colours", "Colours", colours,
        {"Kinds of tissue", "The 8 families", "Number of divisions", "The selected cell and its children"},
        {.wiki = "scene-worm"});
    p.number("cut", "Cut", cut,
             {.least = -.9, .most = 1, .help = "1: closed. 0: open to the middle", .format = "%.2f"});
    p.toggle("shell", "Shell of the egg", shell);
    p.toggle("tracks", "Paths of the cells", tracks);
    p.toggle("follow", "The camera follows the cell", follow);
    p.group("Measurements");
    p.fact("stage", "Step", [this] { return stage(); });
    p.measure("cells", "Cells that live", [this] { return double(living()); }, {.format = "%.0f"});
    p.measure("dead", "Cells that died", [this] { return double(dead()); }, {.format = "%.0f"});
    p.measure("all", "Cells in the family tree", [this] { return double(embryo.cell.size()); },
              {.format = "%.0f"});
    p.measure("length", "Length of the body", [this] { return clock < measured ? 52. : bodyLength(clock); },
              {.unit = "\u00b5m", .format = "%.0f"});
    p.measure("width", "Width of the body", [this] { return clock < measured ? 25. : 2 * bodyRadius(clock); },
              {.unit = "\u00b5m", .format = "%.0f"});
    p.group("Selected cell");
    p.fact("cell", "Name", [this] {
        if (selected < 0) return std::string("Click a cell");
        const auto &c = embryo.cell[selected];
        return c.tree + (c.name.empty() || c.name == c.tree ? "" : "  (" + c.name + ")");
    });
    p.fact("kind", "Kind", [this] {
        return selected < 0 ? std::string("-") : std::string(Embryo::kindName(embryo.cell[selected].kind));
    });
    p.fact("work", "Work in the worm",
           [this] { return selected < 0 ? std::string("-") : embryo.cell[selected].text; });
    p.fact("family", "Divisions from the egg", [this] {
        if (selected < 0) return std::string("-");
        int n = 0;
        for (int k = selected; embryo.cell[k].mother >= 0; k = embryo.cell[k].mother) ++n;
        return std::to_string(n + 1) + ", " + std::to_string(embryo.cell[selected].child.size()) +
               " daughters";
    });
    p.action("mother", "Go to the mother cell", [this] {
        if (selected >= 0 && embryo.cell[selected].mother >= 0) select(embryo.cell[selected].mother);
    });
    p.action("daughter", "Go to the first daughter", [this] {
        if (selected >= 0 && !embryo.cell[selected].child.empty()) select(embryo.cell[selected].child[0]);
    });
    p.action("first", "Go to the first cell", [this] { select(find("AB")); });
}
} // namespace qc
