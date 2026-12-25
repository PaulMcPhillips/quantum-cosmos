#include "worm.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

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
    cam.maxDist = 4000; // far enough to hold the whole adult worm, which is 1.4 millimetres long
    cam.yaw = -1.35;
    cam.pitch = .22;
    cam.setDist(preset == 4 ? 190 : 120);
    shown = -1;
    autoDist = -1;
    rebuildT = -1;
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
    // The worm is a tube inside a tube. Every kind of cell has its own place in the cross-section, and
    // the places below are those of a real Caenorhabditis elegans:
    //   skin      the outer wall of the body
    //   muscle    four rows that run the length of the body, two at the back and two at the belly
    //   nerve     a ring behind the throat, and a cord that runs along the belly
    //   throat    the pharynx, a pump in the first fifth of the body
    //   gut       one tube through the middle
    //   germ      the gonad, in the middle of the body, which makes the eggs
    uint64_t rng = 991;
    const auto rand01 = [&rng] {
        rng = rng * 6364136223846793005ull + 1442695040888963407ull;
        return double(rng >> 11) / double(1ull << 53);
    };
    // The skin of a worm is not a heap of separate balls: the hypodermis is one sheet that wraps the
    // whole body, and the four rows of muscle are smooth bands under it. Cells placed at random angles
    // leave holes in that sheet and clump elsewhere. The two counters below hand each skin cell and
    // each muscle cell its own slot, thus the cells spread evenly and the surface closes.
    //
    // The skin uses the golden angle, 137.5 degrees. Turning by that angle for each new cell is the
    // way a sunflower packs its seeds: no two cells ever line up, and the gaps stay equal. Plants use
    // it for the same reason, which is why it is the best spread with no plan and no search.
    int skinAt = 0, muscleAt = 0;
    for (int i : last) {
        const vec3 p = embryo.place(i, measured);
        Body b;
        b.along = std::clamp((p.x - lo) / std::max(1.f, hi - lo), 0.f, 1.f);
        // The angle that the cell already has in the ball of cells. It keeps it where it can, thus the
        // left and right halves of the worm come from the left and right halves of the embryo.
        const float had = std::atan2(p.z, p.y);
        const std::string &nm = embryo.cell[i].name;
        switch (embryo.cell[i].kind) {
        case Embryo::Skin:
            b.ring = .95f + .03f * float(rand01());
            b.angle = float(skinAt++) * 2.39996323f; // the golden angle, see the note above
            break;
        case Embryo::Muscle: {
            // Four rows at 45, 135, 225 and 315 degrees. The row follows from the half of the embryo
            // that the cell comes from, thus a cell does not jump across the body. Inside a row the
            // cells take turns, which makes a smooth band instead of a string of lumps.
            const int row = (p.y > 0 ? 0 : 1) + (p.z > 0 ? 0 : 2);
            static const float at[4] = {.785f, 2.356f, -.785f, -2.356f};
            b.ring = .78f + .04f * float((muscleAt / 4) % 3);
            b.angle = at[row] + float((muscleAt++ % 3) - 1) * .13f;
            break;
        }
        case Embryo::Nerve:
            // The nervous system of the worm has three parts that you can see. The nerve ring is a
            // collar of about 180 nerve fibres that wraps the isthmus of the pharynx; it is the brain.
            // Two cords run from it to the tail, a thick one along the belly and a thin one along the
            // back. The rest gather in ganglia at the head and at the tail.
            if (b.along < .085f) { // the ganglia in front of the ring, at the nose
                b.ring = .62f + .20f * float(rand01());
                b.angle = had;
            } else if (b.along < .20f) { // the nerve ring itself: a narrow collar, not a cloud
                b.along = .108f + float(rand01() - .5) * .018f;
                b.ring = .70f + .05f * float(rand01());
                b.angle = had;
            } else if (b.along > .90f) { // the ganglia of the tail
                b.ring = .60f + .22f * float(rand01());
                b.angle = float(k::pi) + float(rand01() - .5) * .9f;
            } else if (rand01() < .17) { // one nerve in six runs along the back
                b.ring = .84f;
                b.angle = float(rand01() - .5) * .16f;
                b.along = .20f + b.along * .70f;
            } else { // the cord along the belly, which is the thick one
                b.ring = .84f;
                b.angle = float(k::pi) + float(rand01() - .5) * .16f;
                b.along = .20f + b.along * .70f;
            }
            break;
        case Embryo::Throat:
            WormParts::pharynx(nm, had, rand01(), b.along, b.ring, b.angle);
            break;
        case Embryo::Support:
            WormParts::glia(nm, had, rand01(), b.along, b.ring, b.angle);
            break;
        case Embryo::Other:
            WormParts::other(nm, had, rand01(), b.along, b.ring, b.angle);
            break;
        case Embryo::Gut:
            b.along = .21f + float(rand01()) * .72f;
            b.ring = .30f * float(std::sqrt(rand01()));
            b.angle = float(rand01() * 2 * k::pi);
            break;
        case Embryo::Germ:
            // Two arms of the gonad, one on each side of the middle.
            b.along = .40f + float(rand01()) * .22f;
            b.ring = .40f + .14f * float(rand01());
            b.angle = (p.z > 0 ? .5f : -.5f) * float(k::pi) + float(rand01() - .5) * .5f;
            break;
        default: // a cell that is still dividing, or one that is about to die: it keeps its place
            b.ring = std::min(1.f, std::sqrt(p.y * p.y + p.z * p.z) / 12.5f);
            b.angle = had;
            break;
        }
        b.kind = embryo.cell[i].kind;
        // How large a cell of this kind is. The cells of a worm are not all one size: a skin cell is
        // a wide flat sheet that covers a part of the body, a gut cell is one of twenty that fill a
        // whole tube, and a nerve cell body is a tiny ball with a long thin fibre that no microscope
        // picture of this kind can show. The numbers below are the measured widths, as a part of the
        // mean. They also close the surfaces: the skin becomes one sheet and the gut one tube.
        static const float wide[Embryo::KindCount] = {
            1.f,   // divides
            .8f,   // dies
            .75f,  // germ
            1.65f, // gut: twenty very large cells make the whole tube
            1.35f, // muscle: long spindles under the skin
            .55f,  // nerve: a small body, and a fibre too thin to draw
            .85f,  // other
            1.80f, // skin: the hypodermis, a sheet over the whole animal
            .95f,  // support
            1.05f  // throat
        };
        b.size = wide[std::clamp(b.kind, 0, int(Embryo::KindCount) - 1)];
        body.push_back(b);
        bodyOf.push_back(i);
    }
    growBody();
}

// The cells that the worm adds after it hatches.
//
// Caenorhabditis elegans is counted cell by cell: 558 cells at hatching and 959 as an adult, so about
// 400 cells are born in the four larval steps. The gonad is separate and much larger: it holds about
// a thousand germ cells, and it is the reason an adult looks full while a larva looks thin. The worm
// also grows by making its cells larger, not only by making more of them.
void WormSpace::growBody() {
    uint64_t rng = 20261225;
    const auto rand01 = [&rng] {
        rng = rng * 6364136223846793005ull + 1442695040888963407ull;
        return double(rng >> 11) / double(1ull << 53);
    };
    const auto add = [&](int kind, double born, float along, float ring, float angle, float size) {
        Body b;
        b.along = along;
        b.ring = ring;
        b.angle = angle;
        b.kind = kind;
        b.born = born;
        b.size = size;
        body.push_back(b);
        bodyOf.push_back(-1);
    };
    // 1. The body cells of the four larval steps. A worm hatches with 558 cells and ends with 959,
    //    thus 401 are born after it hatches. Sulston and Horvitz counted every one of them in 1977,
    //    and the numbers below are theirs: about 90 skin cells from the seam rows, 57 neurons that
    //    join the cord along the belly, 22 that build the vulva, 14 muscle cells, a few glia and the
    //    cells of the rectum. The gut gains no cells at all; it grows by copying its DNA instead.
    //    Each cell goes to the place its kind holds in the body, thus nothing is left as a loose ball.
    struct Batch { int kind, count; };
    static const Batch batches[] = {{Embryo::Skin, 92},   {Embryo::Nerve, 71}, {Embryo::Other, 34},
                                    {Embryo::Muscle, 14}, {Embryo::Support, 8}};
    int made = 0, skinAt = 7919; // the skin keeps turning by the golden angle, see makeBody()
    for (const auto &g : batches)
        for (int n = 0; n < g.count; ++n, ++made) {
            const int step = made * 4 / 401;                // which of the four larval steps
            const double born = WormLife::moult[step] - 40 * rand01();
            const float along = float(.05 + rand01() * .9);
            switch (g.kind) {
            case Embryo::Muscle: { // the four rows grow longer, not wider
                static const float at[4] = {.785f, 2.356f, -.785f, -2.356f};
                add(g.kind, born, along, .74f + .06f * float(rand01()), at[int(rand01() * 4)], 1.35f);
                break;
            }
            case Embryo::Nerve: // they join the cord along the belly, as a real worm does
                add(g.kind, born, .20f + along * .70f, .84f,
                    float(k::pi) + float(rand01() - .5) * .16f, .55f);
                break;
            case Embryo::Support: // more seam cells, one row down each side
                add(g.kind, born, along, .95f, rand01() < .5 ? -float(k::pi) * .5f : float(k::pi) * .5f, .95f);
                break;
            case Embryo::Other: // the vulva, a ring on the belly at the middle, and the rectum
                if (n < 22)
                    add(g.kind, born, float(.47 + (rand01() - .5) * .035), .62f + .34f * float(rand01()),
                        float(k::pi) + float(rand01() - .5) * .5f, .85f);
                else
                    add(g.kind, born, float(.90 + rand01() * .05), .55f,
                        float(k::pi) * float(.8 + .4 * rand01()), .85f);
                break;
            default: // skin: the outer wall of the body
                add(g.kind, born, along, .95f + .03f * float(rand01()), float(skinAt++) * 2.39996323f, 1.80f);
                break;
            }
        }
    // 2. The gonad. It begins to fill after the third moult and holds about a thousand germ cells in
    //    two arms, one on each side of the middle of the body.
    for (int n = 0; n < 1000; ++n) {
        const double u = double(n) / 1000;
        const double born = WormLife::moult[2] + u * (WormLife::laying - WormLife::moult[2]);
        const float side = rand01() < .5 ? 1.f : -1.f;
        add(Embryo::Germ, born, float(.30 + rand01() * .42), .38f + .17f * float(rand01()),
            side * (.5f * float(k::pi)) + float(rand01() - .5) * .7f, .62f);
    }
    // 3. The eggs in the uterus. A worm holds about a dozen at a time while it lays.
    for (int n = 0; n < 14; ++n)
        add(Embryo::Germ, WormLife::laying + n * 18., float(.46 + (n % 7) * .018), .34f,
            float(k::pi) * (n % 2 ? .5f : 1.5f), 2.6f);
}

// How many cells exist now. The list is sorted by birth after the cells of the egg, thus a count is
// enough and no search is needed in each frame.
int WormSpace::bodyNow(double minute) const {
    int n = 0;
    for (const auto &b : body) n += b.born <= minute;
    return n;
}

// Length of the body. In the egg the ball of cells becomes a worm of 250 micrometres. After hatching
// the measured growth of the animal takes over: it reaches about 1.4 millimetres as an adult.
double WormSpace::bodyLength(double minute) const {
    if (minute >= hatch) return WormLife::lengthAt(minute);
    const double s = std::clamp((minute - measured) / (hatch - measured), 0., 1.);
    return 44 * (1 + 4.68 * s * s * (3 - 2 * s)); // slow at the start, then faster
}

// Half the thickness of the body. In the egg the body keeps the volume of the egg: V = pi r^2 L, thus
// it becomes thin while it becomes long. After hatching the worm eats and grows, and it then becomes
// thicker as well as longer; a worm is about 17 times as long as it is thick.
float WormSpace::bodyRadius(double minute) const {
    if (minute < hatch) return float(std::sqrt(eggVolume / (k::pi * bodyLength(minute))));
    const double L = bodyLength(minute);
    // The young worm is slimmer than the adult: the ratio goes from 15 to 17.5 with the length.
    const double ratio = 15 + 2.5 * std::clamp((L - 250) / 1150, 0., 1.);
    return float(L / (2 * ratio));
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
        // Crawling: a wave with 1.6 periods moves backwards, and the body goes forward. An old worm
        // moves slowly and its wave is shallow, which is how age shows in a real worm.
        const double t = minute - hatch;
        const double go = WormLife::vigourAt(minute);
        const double beat = t * .55 * go;
        const double w = 2 * k::pi * (u * 1.6 - beat);
        const double A = L * .11 * std::min(1., t / 12) * (.4 + .6 * go);
        p = {(u - .5) * L, std::sin(w) * A, 0};
        dx = L;
        dy = std::cos(w) * A * 2 * k::pi * 1.6;
        // The worm crawls away from the shell on a wide curve, thus it stays in the picture instead of
        // leaving it. The curve is slow: one turn in about three days.
        const double path = beat * 3.6;
        p.x -= std::sin(path * .02) * L * 1.1 + path * .5;
        p.z += (1 - std::cos(path * .02)) * L * 1.1;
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
    // The cell holds its place as a part of the radius, thus the whole body grows together.
    const float r = bodyRadius(minute) * b.ring;
    return vec3(mid) + side * (r * std::cos(b.angle)) + up * (r * std::sin(b.angle));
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
    if (clock >= hatch) return WormLife::tellAt(clock);
    if (clock >= measured) return "Model: the body becomes longer and coils in the egg";
    const int n = living();
    if (clock < 3) return "The egg: one cell";
    if (n < 30) return "The first divisions";
    if (n < 180) return "The cells move to their places";
    if (n < 500) return "The kinds of cells appear";
    return "All cells are in place";
}

// The eight stages, by the minute at which each one is reached. All of them are measured values; see
// WormLife in physics/lifecycle.h for where the numbers come from.
double WormSpace::stageTime(int i) {
    const double t[] = {0, 150, measured, hatch, WormLife::moult[0], WormLife::moult[1],
                        WormLife::moult[2], WormLife::adult};
    return t[std::clamp(i, 0, 7)];
}

const char *WormSpace::stageName(int i) const {
    static const char *t[] = {"One cell: the egg",
                              "The first divisions",
                              "All cells are in place",
                              "It hatches and begins to crawl",
                              "First moult",
                              "Second moult",
                              "Third moult",
                              "An adult that lays eggs"};
    return t[std::clamp(i, 0, 7)];
}

bool WormSpace::stageDone(int i) const { return clock >= stageTime(i); }

void WormSpace::select(int cell) {
    selected = cell >= 0 && cell < int(embryo.cell.size()) ? cell : -1;
    // The cell must exist at this time, else the view jumps to the time of its birth.
    if (selected >= 0 && clock < embryo.cell[selected].first) clock = embryo.cell[selected].first;
}

void WormSpace::update(double dt) {
    // The rebuild runs in real time, not in the time of the worm: it is an animation, not a model.
    if (rebuildT >= 0) {
        rebuildT += std::min(dt, .1);
        const float S = kHuman;
        // The camera holds the ring of clusters first, then the person, and it walks with them.
        const bool ring = rebuildT < Rebuild::hold + Rebuild::perStep;
        const double want = ring ? 4.4 * S : 3.7 * S;
        cam.target = {rebuild.forward(rebuildT), 0, .95 * S};
        cam.wantDist += (want - cam.wantDist) * std::min(1., dt * 1.1);
        // The camera comes down to the height of the person and turns to the front of the walk, thus
        // the figure is seen from the side as it goes past.
        cam.pitch += (.09 - cam.pitch) * std::min(1., dt * .9);
        const double aim = -1.15;
        cam.yaw += (aim - cam.yaw) * std::min(1., dt * .9);
        return;
    }
    if (playing) clock = std::min(end_, clock + shownRate() * dt); // "Slow" runs at a twelfth
    holdAtStage();
    if (clock < measured) embryo.living(clock, live);
    // The young worm becomes six times as long as the egg. The camera goes back with it, but only while the
    // user does not move it: `autoDist` holds the last value that this function set.
    if (clock > measured) {
        // The young worm crawls away from the shell of the egg. The camera stays at the middle of its body.
        if (clock > hatch) cam.target = axis(.5, clock);
        const double need = std::max(34., bodyLength(clock) * 1.45);
        if (autoDist < 0 || std::abs(cam.wantDist - autoDist) < autoDist * .01) {
            cam.wantDist = std::clamp(std::max(cam.wantDist, need), cam.minDist, cam.maxDist);
            autoDist = cam.wantDist;
        }
    }
    changesUntil(clock);
}

std::string WormSpace::timeText(double t) const {
    char b[64];
    // Minutes while the egg develops, then days: the whole life is nearly three weeks long.
    if (t < 1440) snprintf(b, 64, "%d h %02d min", int(t) / 60, int(t) % 60);
    else snprintf(b, 64, "day %.1f", (t - hatch) / 1440);
    return b;
}

std::string WormSpace::rateText() const { return number(rate) + " min per second"; }

// Which cells can touch?
// Which cells touch each other? The picture draws a wall where two cells meet, thus a body of cells
// looks like tissue and not like a heap of balls. An adult worm holds about two thousand cells, and
// testing every pair would cost four million tests in each frame. One row of boxes along the x axis
// is enough: a cell then tests only the cells in its own box and in the two boxes beside it.
void WormSpace::wallsFor(int n) {
    float wide = 0;
    vec3 low(1e9f), high(-1e9f);
    for (int i = 0; i < n; ++i) {
        wide = std::max(wide, bodies[i].radius);
        low = glm::min(low, bodies[i].pos);
        high = glm::max(high, bodies[i].pos);
    }
    const float step = std::max(2 * wide, 1e-3f);
    const int boxes = std::clamp(int((high.x - low.x) / step) + 1, 1, 4096);
    boxStart.assign(size_t(boxes) + 1, 0);
    order.resize(n);
    const auto boxOf = [&](int i) {
        return std::clamp(int((bodies[i].pos.x - low.x) / step), 0, boxes - 1);
    };
    for (int i = 0; i < n; ++i) ++boxStart[size_t(boxOf(i)) + 1];      // count the cells of each box
    for (int b = 0; b < boxes; ++b) boxStart[size_t(b) + 1] += boxStart[size_t(b)]; // where each box begins
    {
        std::vector<int> fill(boxStart.begin(), boxStart.end() - 1);
        for (int i = 0; i < n; ++i) order[size_t(fill[size_t(boxOf(i))]++)] = i;
    }
    Cells::makeWalls(bodies, walls, [&](int i, auto f) {
        const int b = boxOf(i);
        for (int k = std::max(0, b - 1); k <= std::min(boxes - 1, b + 1); ++k)
            for (int q = boxStart[size_t(k)]; q < boxStart[size_t(k) + 1]; ++q) {
                const int j = order[size_t(q)];
                if (j != i && glm::distance(bodies[i].pos, bodies[j].pos) < bodies[i].radius + bodies[j].radius)
                    f(j);
            }
    });
}

// ---------------------------------------------------------------- the rebuild
//
// The button takes the cells of the worm, sorts them into one cluster for each kind of tissue of a
// person, and then builds a person out of them: the skeleton first, then the organs, the muscle, the
// skin and the clothes. The person walks away in a park at the end.

void WormSpace::startRebuild() {
    // The cells of the worm as they stand now. They are the starting places of the animation.
    std::vector<vec3> from;
    const bool model = clock >= measured;
    if (model) {
        for (size_t i = 0; i < body.size(); ++i)
            if (body[i].born <= clock) from.push_back(late(int(i), clock));
    } else {
        embryo.living(clock, live);
        for (int c : live) from.push_back(embryo.place(c, clock));
    }
    rebuild.begin(from, 20261225, kHuman);
    rebuildT = 0;
    playing = false; // the clock of the worm stops: the rebuild has its own time
    selected = -1;
    cut = 1;
    follow = false;
}

// Back to the worm. The camera has walked across a park, thus it must be put back where it can see
// the worm, or the user would be left looking at empty space.
void WormSpace::endRebuild() {
    rebuildT = -1;
    specks.clear();
    cam.target = clock > hatch ? axis(.5, clock) : dvec3(0);
    cam.yaw = -1.35;
    cam.pitch = .22;
    cam.setDist(std::clamp(std::max(34., bodyLength(clock) * 1.45), cam.minDist, cam.maxDist));
    autoDist = cam.wantDist;
    shown = -1;
}

// How much of the park is visible. It comes in while the skin and the clothes are added, thus the
// person is not left standing in empty space.
float WormSpace::parkFade() const {
    if (rebuildT < 0) return 0;
    const double from = Rebuild::hold + 3 * Rebuild::perStep;
    return float(std::clamp((rebuildT - from) / (Rebuild::built - from), 0., 1.));
}

void WormSpace::drawFigure(const View &v) {
    rebuild.at(rebuildT, specks);
    const int n = int(specks.size());
    bodies.resize(n);
    kinds.resize(n);
    for (int i = 0; i < n; ++i) {
        const auto &s = specks[i];
        auto &b = bodies[i];
        b.pos = s.pos;
        b.radius = s.size;
        // A cell on its way is brighter, thus the eye can follow the group that moves now.
        b.colour = vec4(s.colour * (1 + s.lit * .9f), 1);
        b.nucleus = vec4(vec3(.05f, .05f, .14f), s.tissue == Flesh::Cloth ? 0.f : .34f);
        b.glow = s.lit * .5f;
        // Skin and clothes are dry and flat; the organs inside are wet and round.
        b.flat_ = s.tissue == Flesh::Skin || s.tissue == Flesh::Cloth ? .8f : .3f;
        kinds[i] = uint8_t(s.tissue);
    }
    // The person is 1.75 m tall and holds six thousand cells, thus each cell is about a pixel while the
    // whole body is in the picture. The melt turns each cluster into solid bone, organ, muscle, skin or
    // cloth, which is the point of the whole animation.
    kinds.resize(n);
    Cells::melt(bodies, kinds, Cells::meltAt(v, dvec3(0), bodies));
    wallsFor(n); // after the melt: the walls must fit the new radii
    CellsLook look;
    look.focus = cam.target;
    look.reach = 3000;
    painter->draw(v, bodies, walls, look, engine.r.framebuffer(), engine.r.w, engine.r.h);
    // The name of each cluster, while the clusters stand and wait.
    if (rebuildT < Rebuild::built) {
        for (int k = 0; k < int(Flesh::Count); ++k) {
            const Flesh f = Flesh(k);
            // A name fades out when its cells have gone into the body.
            const double gone = Rebuild::hold + tissueStep(f) * Rebuild::perStep + Rebuild::perStep;
            if (rebuildT > gone) continue;
            const float a = float(std::clamp((rebuildT - Rebuild::apart * .6) / 1.2, 0., 1.));
            if (a <= 0) continue;
            const vec3 c = rebuild.clusterAt(f, rebuildT);
            engine.label(v, dvec3(c) + dvec3(0, .30 * kHuman, 0), tissueName(f),
                         ink(205, 225, 250, int(225 * a)));
        }
    }
}

// The park. The ground is one very large ball: the ground of a world is round, and a ball gives a
// true horizon without a single flat surface in the picture. A ball of six kilometres across puts the
// horizon about 145 metres away, which is the size of a park.
void WormSpace::drawPark(const View &v) {
    const float day = parkFade();
    if (day <= 0) return;
    auto &r = engine.r;
    const float S = kHuman; // units in one metre
    const float ahead = rebuild.forward(rebuildT);
    const auto P = [&](vec3 p) { return v.rel(dvec3(p)); };
    // 1. The ground. Its top touches the feet of the person. A ball of this size puts the horizon
    //    about 320 metres away, thus the ship in the distance still stands above it.
    const float R = 30000 * S;
    const vec4 grass(vec3(.050f, .115f, .042f) * day, 1);
    r.spheres.push_back({P({ahead, 0, -R}), R, grass, 0, 0});
    // 2. The path. Flat discs, not one long cylinder: a cylinder that lies on its side is a tube, and
    //    the camera would then be inside it.
    const vec4 sand(vec3(.145f, .120f, .090f) * day, 1);
    for (int k = -8; k <= 30; ++k) {
        const float x = ahead + k * 2.2f * S;
        r.cylinders.push_back({P({x, 0, -.05f * S}), 1.7f * S, P({x, 0, .002f * S}), 0, sand, sand});
    }
    // 3. The trees. Their places come from a fixed list, thus the park is the same in every run.
    static const float tree[][3] = {{-16, -21, 5.5f}, {-9, 24, 6.8f},  {4, -24, 7.4f},  {12, 14, 5.0f},
                                    {20, -19, 8.1f},  {28, 20, 6.2f},  {36, -16, 7.0f}, {44, 17, 5.6f},
                                    {52, -26, 8.8f},  {60, 15, 6.4f},  {68, -18, 7.2f}, {76, 21, 5.9f},
                                    {-24, 27, 7.6f},  {-32, -25, 6.1f}};
    const vec4 bark(vec3(.075f, .048f, .028f) * day, 1), leaf(vec3(.068f, .150f, .050f) * day, 1);
    for (const auto &t : tree) {
        const float x = ahead * .0f + t[0] * S, y = t[1] * S, h = t[2] * S;
        r.cylinders.push_back({P({x, y, 0}), .17f * S, P({x, y, h * .62f}), 0, bark, bark});
        for (int k = 0; k < 5; ++k) {
            const float a = k * 1.257f, rr = k == 0 ? 0.f : .85f * S;
            r.spheres.push_back(
                {P({x + std::cos(a) * rr, y + std::sin(a) * rr, h * (k == 0 ? .86f : .70f)}),
                 (k == 0 ? 1.5f : 1.15f) * S, leaf, 0, 0});
        }
    }
    // 4. The ship that is being built, 135 metres away and 34 metres tall. It stands near the edge of
    //    the park, behind the trees, thus a person who looks at the walking figure can miss it.
    // The camera looks along the line below, thus the ship stands near the middle of the picture but
    // well to one side of the person, and 130 metres away.
    const float sx = ahead - 62 * S, sy = 212 * S, sh = 42 * S;
    const vec4 hull(vec3(.26f, .27f, .30f) * day, 1), dark(vec3(.115f, .125f, .145f) * day, 1);
    r.cylinders.push_back({P({sx, sy, 0}), 2.6f * S, P({sx, sy, sh}), 0, hull, hull});
    r.spheres.push_back({P({sx, sy, sh + 2.2f * S}), 2.5f * S, hull, 0, .3f}); // the nose
    const float gx = sx + 5.4f * S, gy = sy + 1.3f * S;                        // the gantry beside it
    for (int k = 0; k < 9; ++k) {
        const float z = sh * (.06f + k * .105f);
        r.line(P({gx, gy, z}), P({sx + 2.6f * S, sy, z}), dark, dark, 1.2f);
        r.line(P({gx, gy, z}), P({gx, gy, z + sh * .105f}), dark, dark, 1.6f);
    }
    // Two lamps on the gantry. They are the only bright points there, thus the eye finds the ship
    // slowly, as it finds a crane on a far hill.
    for (int k = 0; k < 2; ++k)
        r.points.push_back({P({gx, gy, sh * (.35f + k * .5f)}), 3.f, vec4(vec3(.85f, .52f, .24f) * day, 1.6f)});
}

// The square in the corner. It shows the same body, cut in half, with only the parts that are built
// up to now. A cutaway tells the eye what a cluster of cells becomes much better than a name alone.
void WormSpace::drawPanel(const View &v) {
    if (rebuildT < 0 || rebuildT > Rebuild::built + 3) return;
    auto &r = engine.r;
    // The panel sits in front of the camera, in the bottom right corner. Its size is a part of the
    // height of the picture, thus it keeps its place when the window changes.
    const float d = 2.2f;                              // metres in front of the eye
    const float half = v.tanHalf * d * .21f;           // half the side of the square
    const float mx = v.tanHalf * d * v.aspect() * .97f - half;
    const float my = v.tanHalf * d * .72f - half; // above the row of buttons at the foot of the window
    const vec3 c = v.fwd * d - v.right * mx - v.up * my;
    const vec4 edge(.42f, .55f, .70f, 1);
    // The border of the panel.
    const vec3 a1 = c - v.right * half - v.up * half, a2 = c + v.right * half - v.up * half;
    const vec3 a3 = c + v.right * half + v.up * half, a4 = c - v.right * half + v.up * half;
    r.line(a1, a2, edge, edge, 1.4f);
    r.line(a2, a3, edge, edge, 1.4f);
    r.line(a3, a4, edge, edge, 1.4f);
    r.line(a4, a1, edge, edge, 1.4f);
    // What the panel shows. While the clusters stand and wait, it shows one kind of cell at a time,
    // alone and large: that answers the question "what do these cells make?". While the body is
    // built, it shows the whole body up to the step that runs now.
    const HumanBody &h = rebuild.figure();
    const int step = Rebuild::stepOf(rebuildT);
    const int one = step >= 0 ? -1 : int(rebuildT / Rebuild::hold * int(Flesh::Count)) % int(Flesh::Count);
    const Flesh only = Flesh(std::max(0, one));
    // The part that is drawn must fill the panel, thus its size is measured first.
    vec3 lo(1e9f), hi(-1e9f);
    for (const auto &bc : h.cell) {
        if (one >= 0 ? bc.tissue != only : tissueStep(bc.tissue) > step) continue;
        const vec3 p = h.place(bc, 0, 0);
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }
    if (hi.y < lo.y) return; // nothing to show
    const vec3 mid = (lo + hi) * .5f;
    const float tall = std::max(.08f, std::max(hi.y - lo.y, (hi.x - lo.x) * .8f));
    const float k = half * 1.6f / tall;
    const double turn = rebuildT * .55; // it turns, thus the cut shows every side in turn
    for (const auto &bc : h.cell) {
        if (one >= 0 ? bc.tissue != only : tissueStep(bc.tissue) > step) continue;
        const vec3 p = h.place(bc, 0, 0) - mid;
        if (p.z > 0) continue; // the front half is cut away: that is what makes it a cutaway
        const vec3 q = vec3(float(p.x * std::cos(turn) - p.z * std::sin(turn)), p.y,
                            float(p.x * std::sin(turn) + p.z * std::cos(turn)));
        const vec3 col = tissueColour(bc.tissue);
        r.spheres.push_back({c + v.right * (q.x * k) + v.up * (q.y * k) + v.fwd * (q.z * k * .35f),
                             bc.size * k * 1.45f, vec4(col * 1.55f, 1), .10f, 0});
    }
    // What the panel shows now, written under it.
    const char *built[] = {"the skeleton", "the organs in place", "the muscles", "the skin", "dressed"};
    const std::string what = one >= 0 ? tissueName(only) : built[std::clamp(step, 0, 4)];
    engine.label(v, dvec3(v.eye) + dvec3(c - v.up * (half * 1.16f)), "Cutaway: " + what,
                 ink(190, 215, 245, 235));
}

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
    if (rebuildT >= 0) {
        // The park is drawn first, thus the cells stand in front of it.
        drawPark(v);
        r.flush();
        drawFigure(v);
        drawPanel(v);
        engine.label(v, dvec3(rebuild.forward(rebuildT), 0, 1.95 * kHuman),
                     rebuildT < Rebuild::hold          ? "The worm comes apart into its kinds of cell"
                     : rebuildT < Rebuild::built       ? "The cells build a person"
                                                       : "A person, 1.75 m tall. The worm was 1.4 mm",
                     ink(205, 225, 250, 235));
        return;
    }
    const bool model = clock >= measured;
    if (!model && shown != clock) {
        shown = clock;
        embryo.living(clock, live);
    }
    const int n = model ? bodyNow(clock) : int(live.size());
    bodies.resize(n);
    kinds.resize(n);
    // The cells fill the egg: their radius comes from the volume of the egg and their number. In the
    // worm, the cells grow with the body, because a worm grows mostly by making its cells larger.
    const float R =
        model ? bodyRadius(clock) * .30f : std::max(1.6f, 13.5f / std::cbrt(float(std::max(1, n))) * 2.1f);
    int at = 0;
    for (int i = 0; i < int(model ? body.size() : live.size()); ++i) {
        if (model && body[i].born > clock) continue; // this cell is not born yet
        const int c = model ? bodyOf[i] : live[i];
        // A cell born after hatching has no measured track: its kind is held in `body`.
        static const Embryo::Cell blank{};
        const auto &cell = c >= 0 ? embryo.cell[c] : blank;
        const int kind = c >= 0 ? cell.kind : body[i].kind;
        const vec3 p = model ? late(i, clock) : embryo.place(c, clock);
        vec3 colour = Embryo::kindColour(kind);
        if (colours == 1 && c >= 0) {
            static const vec3 fam[] = {{.06f, .20f, .58f}, {.60f, .14f, .06f}, {.06f, .40f, .20f},
                                       {.66f, .42f, .05f}, {.34f, .14f, .56f}, {.05f, .42f, .50f},
                                       {.60f, .14f, .36f}, {.36f, .46f, .10f}};
            colour = fam[cell.family & 7];
        }
        if (colours == 2 && c >= 0)
            colour = glm::mix(vec3(.70f, .40f, .06f), vec3(.06f, .22f, .56f),
                              std::min(1.f, float(cell.tree.size()) / 11));
        if (colours == 3 && c >= 0) { // the selected cell and all cells that come from it
            bool mine = false;
            for (int k = c; k >= 0; k = embryo.cell[k].mother)
                if (k == selected) {
                    mine = true;
                    break;
                }
            colour = mine ? vec3(.75f, .35f, .03f) : vec3(.10f, .17f, .26f);
        }
        // A cell that will die becomes dark and small.
        float size = R * (model ? body[i].size : 1.f);
        if (kind == Embryo::Dies && !model) {
            const float left = float(cell.last - clock);
            if (left < 12) {
                colour = glm::mix(vec3(.06f, .05f, .05f), colour, std::clamp(left / 12, 0.f, 1.f));
                size *= .6f + .4f * std::clamp(left / 12, 0.f, 1.f);
            }
        }
        // A cell that has just been born grows to its full size over about an hour.
        if (model && body[i].born > 0) size *= .45f + .55f * std::clamp(float(clock - body[i].born) / 60, 0.f, 1.f);
        kinds[at] = uint8_t(std::clamp(kind, 0, 63));
        auto &b = bodies[at++];
        b.pos = p;
        b.radius = size * 1.35f;
        b.colour = vec4(colour, 1);
        b.nucleus = vec4(vec3(.05f, .05f, .18f), .42f);
        b.glow = c == selected && c >= 0 ? .9f : 0;
        b.flat_ = model ? .35f : 0;
    }
    bodies.resize(at);
    kinds.resize(at);
    // With "Steady shape" each cell is drawn where it has been over the last moments. A cell that only
    // trembles then stands still, while a cell that really crawls to a new place still crawls, only
    // smoothly. The beat of the body is a slow movement, thus it stays: this setting calms the jitter
    // and not the worm.
    if (motion == MotionSteady) {
        static std::vector<vec3> at2;
        at2.resize(at);
        for (int i = 0; i < at; ++i) at2[i] = bodies[i].pos;
        const std::vector<vec3> &place = still.of(at2, steadyKeep());
        for (int i = 0; i < at; ++i) bodies[i].pos = place[i];
    }
    // Far away a single cell is smaller than a pixel. The cells then melt into sheets: the skin becomes
    // one surface, the gut one tube and the muscle four bands, which is what a worm looks like under a
    // weak microscope. The cells only melt by colour when the colour shows the kind of tissue.
    const float m = Cells::meltAt(v, dvec3(0), bodies);
    static const std::vector<uint8_t> noKinds;
    Cells::melt(bodies, colours == 0 ? kinds : noKinds, m);
    wallsFor(at); // after the melt: the walls must fit the new radii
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
    if (rebuildT >= 0) { // Escape takes the view back to the worm
        endRebuild();
        return true;
    }
    if (selected < 0 && !follow) return false;
    selected = -1;
    follow = false;
    return true;
}

void WormSpace::describe(Properties &p) {
    describeMotion(p, "It beats twice a second, and this clock runs hours in one second",
                   "The worm beats its body about twice a second, and this clock runs hours in one second of yours. Its cells move as well: a cell of an embryo crawls over its neighbours to reach its place, and that is how the body takes shape. Slow runs at a twelfth of the speed. Steady shape calms the trembling of the cells and leaves the crawl. Stages stops at the egg, the hatching and each moult.");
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
    p.action(
        "rebuild", rebuildT < 0 ? "Rebuild as a human" : "Back to the worm",
        [this] {
            if (rebuildT < 0) startRebuild();
            else endRebuild();
        },
        "The worm comes apart into one cluster for each kind of cell. The clusters then build a "
        "person: the skeleton, the organs, the muscles, the skin and the clothes.");
    p.measure("cells", "Cells that live", [this] { return double(living()); }, {.format = "%.0f"});
    p.measure("dead", "Cells that died", [this] { return double(dead()); }, {.format = "%.0f"});
    p.measure("all", "Cells in the family tree", [this] { return double(embryo.cell.size()); },
              {.format = "%.0f"});
    p.measure("length", "Length of the body", [this] { return clock < measured ? 52. : bodyLength(clock); },
              {.unit = "\u00b5m", .format = "%.0f"});
    p.measure("eggs", "Eggs laid", [this] { return clock < hatch ? 0. : WormLife::eggsBy(clock); },
              {.format = "%.0f"});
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
