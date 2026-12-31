#include "cell.h"
#include <algorithm>

namespace qc {
// ---------------------------------------------------------------- names and colours
const char *CellSpace::groupName(int g) {
    static const char *n[] = {"Reads the genes",      "Builds proteins",       "Makes energy",
                              "Helps other proteins", "Works in the membrane", "Other"};
    return n[std::clamp(g, 0, 5)];
}

vec3 CellSpace::groupColour(int g) { // linear light
    static const vec3 c[] = {{.95f, .42f, .06f}, {.10f, .30f, .62f}, {.16f, .50f, .24f},
                             {.42f, .22f, .60f}, {.75f, .16f, .20f}, {.4f, .4f, .42f}};
    return c[std::clamp(g, 0, 5)];
}

const std::vector<CellSpace::Preset> &CellSpace::presets() {
    static const std::vector<Preset> p{
        {"A living cell",
         "A bacterium with only 493 genes: JCVI-syn3A. It grows and divides each 105 minutes. The cell "
         "is open, thus you can see its molecules at their true size."},
        {"Before the division",
         "The cell has copied its DNA. Each copy goes to its own half, and the neck closes."},
        {"The molecules come together",
         "The cell from its parts: first the DNA, then the machines, then the membrane. "
         "In nature, this never happens: each cell comes from an older cell."},
        {"The DNA", "Only the DNA: one ring with 543 379 letter pairs. It is 0.18 mm long, and the cell has "
                    "a diameter of "
                    "0.0004 mm."},
        {"Hunger",
         "There is nearly no glucose in the water. The pumps are too slow, and the cell grows slowly."},
        {"An antibiotic", "Chloramphenicol stops the ribosomes. The cell cannot build proteins any more."},
        {"Radiation",
         "Fast particles break the DNA. The cell repairs it, but the copy of the DNA must wait."}};
    return p;
}

const char *CellSpace::info() const { return presets()[preset].info; }

std::string CellSpace::timeText(double t) const {
    char b[64];
    const int m = int(t);
    snprintf(b, 64, "%d h %02d min", m / 60, m % 60);
    return b;
}

std::string CellSpace::rateText() const {
    char b[96];
    if (rate >= 1)
        snprintf(b, 96, "%.3g min per second", rate);
    else
        snprintf(b, 96, "%.3g s per second", rate * 60);
    return b;
}

// ---------------------------------------------------------------- start
CellSpace::CellSpace(Engine &e) : Space(e) {
    rate = 1;
    cam.minDist = .6;
    cam.maxDist = 2600;
    cam.pitch = .32;
    cam.yaw = -.95;
    cam.setDist(780);
    cam.fov = .62;
}

CellSpace::~CellSpace() {
    if (job.valid()) job.wait(); // the second thread uses this object
}

void CellSpace::choose(int i) {
    preset = std::clamp(i, 0, int(presets().size()) - 1);
    live = {};
    cut = 0;
    build = 1;
    building = false;
    membrane = dna = true;
    for (bool &g : group) g = true;
    double begin = 0;
    engine.ov.radiation = false;
    if (preset == 1) begin = 96;
    if (preset == 2) build = 0, building = true, cut = .12;
    if (preset == 3) {
        membrane = false;
        for (bool &g : group) g = false;
        cut = 1;
    }
    if (preset == 4) live.food = .006;
    if (preset == 5) live.antibiotic = 12;
    if (preset == 6) live.damage = .4, engine.ov.radiation = true;
    used = live;
    life.solve(live, horizon);
    clock = begin;
    moment = life.at(clock);
    selected = 0;
    gene = -1;
    follow = false;
    twinWay = 0;
    remake = true;
    playing = true;
    cam.target = {0, 0, 0};
    cam.wantDist = 780;
}

void CellSpace::start() {
    if (!pictures) {
        pictures = std::make_unique<Crowd>();
        // The arrival of each kind in the build-up, 0 to 1: the parts of the DNA are first, the membrane is
        // last.
        const vec3 nucleic(.62f, .34f, .13f);
        for (auto &p : CellCrowd::parts()) {
            const float when = p.membrane     ? .72f
                               : p.group == 0 ? .12f
                               : p.group == 1 ? .2f + (p.count < 600 ? 0 : .1f)
                                              : .42f;
            kindOf.push_back(pictures->add(biomolecule(p.molecule), groupColour(p.group), nucleic, when, 260,
                                           std::max(64, p.count * 5)));
        }
        const vec3 gold(.86f, .58f, .14f), amber(.80f, .42f, .10f);
        for (const char *n : {"pair_at", "pair_cg", "pair_gc", "pair_ta"}) { // the order is a c g t
            const int k = pictures->add(biomolecule(n), gold, amber, 0, 90, 130000);
            if (!firstPair) firstPair = k;
        }
        // A straight piece of ten pairs stands for the DNA when the camera is far away.
        piece = pictures->add(dnaPiece({0, 1, 2, 3, 0, 3, 2, 1, 0, 3}), gold, amber, 0, 90, 120000);
        const vec3 fat[] = {{.62f, .56f, .36f}, {.54f, .52f, .40f}, {.66f, .48f, .30f}};
        int i = 0;
        for (const char *n : {"cholesterol", "sphingomyelin", "cardiolipin"}) {
            const int k = pictures->add(biomolecule(n), fat[i], fat[i], .8f, 60, 3000000);
            if (!firstFat) firstFat = k;
            ++i;
        }
        pictures->ready();
        // The area that each membrane protein needs between the fats: look at the atoms in the outer and in
        // the inner layer.
        for (auto &p : CellCrowd::parts()) {
            Mask m;
            if (p.membrane) {
                auto &b = biomolecule(p.molecule);
                m.n = int(std::ceil(b.radius / m.side)) * 2 + 3;
                for (auto &a : m.at) a.assign(size_t(m.n) * m.n, 0);
                for (auto &a : b.atoms)
                    for (int l = 0; l < 2; ++l) { // 0: outer layer, 1: inner layer
                        const float z = l ? -a.pos.z : a.pos.z;
                        if (z < -.2f || z > 2.4f) continue;
                        for (int y = -1; y <= 1; ++y)
                            for (int x = -1; x <= 1; ++x) {
                                int px = int(std::floor(a.pos.x / m.side + .5f)) + m.n / 2 + x,
                                    py = int(std::floor(a.pos.y / m.side + .5f)) + m.n / 2 + y;
                                if (px >= 0 && py >= 0 && px < m.n && py < m.n)
                                    m.at[l][size_t(py) * m.n + px] = 1;
                            }
                    }
            }
            masks.push_back(m);
        }
    }
    choose(preset);
    cutShown = 1; // the cell opens when the scene starts
}

void CellSpace::restart() {
    const auto keep = live;
    choose(preset);
    live = used = keep;
    life.solve(live, horizon);
}

// ---------------------------------------------------------------- the second thread
// Moves the molecules and prepares the lists for the graphics card.
CellSpace::Shot CellSpace::work(CellMoment m, bool create, double ns, uint64_t seed) {
    Shot s;
    if (create) {
        crowd.create(m, seed);
        divisions = m.divisions;
        s.jump = true;
    } else {
        if (m.divisions != divisions) { // the neck is closed: the second daughter goes away
            crowd.divide(false);
            divisions = m.divisions;
            s.jump = true;
        }
        crowd.follow(m);
    }
    // One step is 30 ns. A longer step would let the molecules jump through each other.
    for (double left = ns; left > .5; left -= 30) crowd.step(std::min(left, 30.));
    fill(s);
    return s;
}

// The direction of the DNA at each node, without a sudden turn around its own axis.
void CellSpace::frame(std::vector<CrowdNode> &out, const std::vector<vec3> &path,
                      const std::vector<uint8_t> *has, vec3 shift) {
    const int n = int(path.size());
    const size_t base = out.size();
    out.resize(base + n + 1);
    glm::quat turn(1, 0, 0, 0);
    for (int i = 0; i < n; ++i) {
        const int a = i ? i - 1 : n - 1, b = i + 1 < n ? i + 1 : 0;
        vec3 d = path[b] - path[a];
        const float l = glm::length(d);
        if (l > 1e-4f) {
            // Turn the last frame by the smallest angle that gives the new direction ("parallel transport").
            const vec3 old = turn * vec3(0, 0, 1);
            d /= l;
            const float c = glm::dot(old, d);
            const glm::quat q =
                c < -.9999f ? glm::quat(0, 1, 0, 0) : glm::normalize(glm::quat(1 + c, glm::cross(old, d)));
            turn = glm::normalize(q * turn);
        }
        const bool here = !has || (*has)[i];
        out[base + i] = {path[i] + shift, here ? float(i * 10) : -1.f, vec4(turn.x, turn.y, turn.z, turn.w)};
    }
    out[base + n] = {vec3(0), -1.f, vec4(0, 0, 0, 1)};
}

// Marks the area of the proteins in the membrane, so that no fats are there.
void CellSpace::place(Shot &s) {
    for (auto &f : s.full) f.assign(size_t(Crowd::fullW) * Crowd::fullH, 0);
    const float way =
        float(crowd.shape.ball + crowd.shape.half) * float(k::pi); // length from pole to pole, roughly
    for (auto &b : crowd.body) {
        auto &m = masks[b.kind];
        if (!m.n) continue;
        const float r = std::max(2.f, float(crowd.shape.fatRadius(b.u)));
        const float du = 1.f / Crowd::fullH, da = 2 * float(k::pi) / Crowd::fullW;
        const float half = m.n * m.side * .5f;
        // Length of one step of the table: along the outline and around the axis, nm.
        const int k = std::clamp(int(b.u * 256), 0, 255);
        const vec4 p = crowd.shape.ring[k], q = crowd.shape.ring[k + 1];
        const float along = std::max(.05f * way / 256, glm::length(vec2(q.x - p.x, q.y - p.y))) * 256 * du;
        const int ny = int(half / along) + 1, nx = std::min(Crowd::fullW / 2, int(half / (r * da)) + 1);
        const int cy = int(b.u * Crowd::fullH);
        const float a0 = b.angle / da;
        const vec3 round(-std::sin(b.angle), 0, std::cos(b.angle)), out = b.turn * vec3(0, 0, 1);
        const vec3 up = glm::cross(round, out).y > 0 ? -glm::cross(round, out) : glm::cross(round, out);
        const glm::quat back = glm::conjugate(b.turn);
        const vec3 ex = back * round, ey = back * up; // the axes of the table, in the axes of the protein
        for (int y = -ny; y <= ny; ++y) {
            const int row = cy + y;
            if (row < 0 || row >= Crowd::fullH) continue;
            for (int x = -nx; x <= nx; ++x) {
                const vec3 at = ex * (x * da * r) + ey * (y * along);
                const int mx = int(std::floor(at.x / m.side + .5f)) + m.n / 2,
                          my = int(std::floor(at.y / m.side + .5f)) + m.n / 2;
                if (mx < 0 || my < 0 || mx >= m.n || my >= m.n) continue;
                const int column = ((int(std::floor(a0)) + x) % Crowd::fullW + Crowd::fullW) % Crowd::fullW;
                for (int l = 0; l < 2; ++l)
                    if (m.at[l][size_t(my) * m.n + mx]) s.full[l][size_t(row) * Crowd::fullW + column] = 255;
            }
        }
    }
}

void CellSpace::fill(Shot &s) {
    const size_t n = crowd.body.size();
    s.bodies.resize(n);
    s.id.resize(n);
    s.counts.assign(CellCrowd::parts().size(), 0);
    for (size_t i = 0; i < n; ++i) {
        auto &b = crowd.body[i];
        s.bodies[i] = {b.pos, uint32_t(b.kind), vec4(b.turn.x, b.turn.y, b.turn.z, b.turn.w)};
        s.id[i] = b.id;
        ++s.counts[b.kind];
    }
    frame(s.nodes, crowd.dna[0], nullptr, vec3(0));
    if (!crowd.dna[1].empty()) frame(s.nodes, crowd.dna[1], &crowd.has, vec3(0));
    CrowdMembrane skin;
    skin.ring = crowd.shape.ring;
    // One fat molecule needs 0.55 nm^2 on average. The inner layer of a small ball is smaller than the outer
    // one.
    const double inside = std::pow(1 - 2 / crowd.shape.ball, 2);
    skin.outer = crowd.shape.surface / .55 * (2 - inside);
    skin.inner = crowd.shape.surface / .55 * inside;
    s.skins = {skin};
    place(s);
    s.micro = crowd.clock;
    s.diffusion = crowd.speed;
    s.crowding = crowd.crowding;
    s.ball = crowd.shape.ball;
    s.half = crowd.shape.half;
}

// ---------------------------------------------------------------- each frame
void CellSpace::seek(double t) {
    clock = std::clamp(t, 0., horizon);
    remake = true;
    twinWay = 0;
}

// The five stages of the life of a cell. A bacterium copies its DNA, then divides: these are the
// steps that a person can see and name, and the model calculates all of them.
const char *CellSpace::stageName(int i) const {
    static const char *t[] = {"The cell as it stands", "The DNA is a quarter copied",
                              "The DNA is half copied", "The DNA is copied",
                              "The cell has divided in two"};
    return t[std::clamp(i, 0, 4)];
}

bool CellSpace::stageDone(int i) const {
    static const double want[] = {0, .25, .5, 1, 2};
    if (i >= 4) return moment.divisions > divisionsAtStart;
    return moment.copied >= want[std::clamp(i, 0, 3)];
}

void CellSpace::update(double dt) {
    live.damage = engine.ov.radiation ? std::max(live.damage, .2) : 0;
    if (!(live == used)) { // new conditions are valid from now on. The past stays as it was
        used = live;
        life.solve(live, horizon, clock);
    }
    if (playing) clock = std::min(horizon, clock + shownRate() * dt); // "Slow" runs at a twelfth
    if (motion != MotionStages || !playing) divisionsAtStart = moment.divisions;
    holdAtStage();
    // The clock has no end. When it comes near the end of the calculated history, the model calculates
    // twice as much. At the same time it keeps only half of the samples for each minute, thus the memory
    // stays small. One sample for each ten minutes is the limit: the divisions must stay visible.
    if (playing && clock > horizon * .9) {
        if (life.per > 6 / 64.) {
            life.per /= 2;
            horizon *= 2;
            life.solve(live, horizon); // the complete history again, with the new number of samples
        } else {
            horizon *= 1.5;
            life.solve(live, horizon, clock);
        }
    }
    if (building) {
        build = std::min(1., build + dt / 26);
        if (build >= 1) building = false;
    }
    moment = life.at(clock);
    cutShown += (cut - cutShown) * (1 - std::exp(-dt * 2.2));

    // The second thread: take its result, and give it the next work.
    const bool done = job.valid() && job.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    if (done) {
        Shot s = job.get();
        if (!s.skins.empty() && s.jump && !next.bodies.empty() && !remake && next.half > 0) {
            // Division: the present picture has both daughters. The second one becomes a separate object.
            const vec3 mine(0, -float(next.half), 0);
            twinBodies.clear();
            twinNodes.clear();
            for (auto b : next.bodies)
                if (b.pos.y > 0) {
                    b.pos += mine;
                    twinBodies.push_back(b);
                }
            for (size_t i = crowd.nodes() + 1; i < next.nodes.size(); ++i) {
                twinNodes.push_back(next.nodes[i]);
                twinNodes.back().pos += mine;
            }
            twinSkin = s.skins[0];
            twinWay = 2 * next.half;
        }
        last = s.jump || next.bodies.empty() ? s : std::move(next);
        next = std::move(s);
        counts = next.counts;
        micro = next.micro;
        measured = next.diffusion;
        filled = next.crowding;
        const double took = engine.wall - jobStart;
        jobTime += (std::clamp(took, 1 / 60., .25) - jobTime) * .3;
        mixStart = engine.wall;
        fresh = true;
    }
    const bool idle = !job.valid();
    if (idle && (remake || next.bodies.empty())) {
        const auto m = moment;
        const uint64_t seed = live.seed + uint64_t(clock * 10);
        jobStart = engine.wall;
        job = std::async(std::launch::async, [this, m, seed] { return work(m, true, 0, seed); });
        remake = false;
        trail.clear();
        selected = 0;
    } else if (idle && playing && engine.wall - jobStart > 1 / 32.) {
        const auto m = moment;
        // "Slow" and "Steady shape" also slow the molecules themselves, which is the motion that makes
        // this scene hard to watch. The lower limit falls with them, or the step would stay the same.
        const double ns = std::clamp(microseconds * motionScale() * 1000 * (engine.wall - jobStart),
                                     motionScale(), 90.);
        jobStart = engine.wall;
        job = std::async(std::launch::async, [this, m, ns] { return work(m, false, ns, 0); });
    }
    if (twinWay > 0 && playing) {
        twinWay += dt * (30 + twinWay * .12);
        if (twinWay > 4000) twinWay = 0;
    }
    blend();
    // The camera and the path of the selected molecule
    if (selected) {
        const dvec3 p = selectedPlace();
        if (follow) cam.target += (p - cam.target) * (1 - std::exp(-dt * 6));
        if (playing && engine.wall - lastTrail > .05) {
            lastTrail = engine.wall;
            trail.push_back(p);
            if (trail.size() > 1200) trail.erase(trail.begin());
        }
    }
    if (engine.ov.radiation && playing && engine.wall > nextRay) {
        // The number of particles is only for the picture. The balance of the breaks is in CellLife.
        nextRay = engine.wall + .25 + rng.uniform() * .8;
        const vec3 d(rng.direction()), side(rng.direction());
        const vec3 c = side * float(120 * rng.uniform());
        rays.push_back({c - d * 900.f, c + d * 900.f, engine.wall, uint32_t(rng.uniform() * 1e6)});
    }
    std::erase_if(rays, [&](const Track &t) { return engine.wall - t.start > 2.5; });
}

// The picture between the last two calculated moments.
void CellSpace::blend() {
    if (next.bodies.empty()) return;
    const float f = float(std::clamp((engine.wall - mixStart) / jobTime, 0., 1.));
    now_.bodies = next.bodies;
    now_.nodes = next.nodes;
    if (f < 1 && !last.bodies.empty()) {
        const size_t n = std::min(last.bodies.size(), next.bodies.size());
        parallelFor(
            int(n),
            [&](int a, int e) {
                for (int i = a; i < e; ++i) {
                    if (last.id[i] != next.id[i]) continue; // a different molecule has this number now
                    auto &q = now_.bodies[i];
                    const auto &p = last.bodies[i];
                    const vec4 t = glm::dot(p.turn, q.turn) < 0 ? -p.turn : p.turn;
                    q.pos = p.pos + (q.pos - p.pos) * f;
                    q.turn = glm::normalize(t + (q.turn - t) * f);
                }
            },
            4096);
        const size_t m = last.nodes.size() == next.nodes.size() ? next.nodes.size() : 0;
        parallelFor(
            int(m),
            [&](int a, int e) {
                for (int i = a; i < e; ++i) {
                    auto &q = now_.nodes[i];
                    const auto &p = last.nodes[i];
                    if (p.letter != q.letter) continue;
                    const vec4 t = glm::dot(p.turn, q.turn) < 0 ? -p.turn : p.turn;
                    q.pos = p.pos + (q.pos - p.pos) * f;
                    q.turn = glm::normalize(t + (q.turn - t) * f);
                }
            },
            4096);
    }
    now_.id = next.id;
    now_.ball = next.ball;
    now_.half = next.half;
}

// ---------------------------------------------------------------- selection
const CellPart *CellSpace::part() const {
    for (size_t i = 0; i < now_.id.size(); ++i)
        if (now_.id[i] == selected && selected) return &CellCrowd::parts()[next.bodies[i].kind & 0xffff];
    return nullptr;
}

dvec3 CellSpace::selectedPlace() const {
    for (size_t i = 0; i < now_.id.size(); ++i)
        if (now_.id[i] == selected) return dvec3(now_.bodies[i].pos);
    return cam.target;
}

void CellSpace::select(uint32_t id, bool near_) {
    selected = id;
    gene = -1;
    trail.clear();
    if (!id || !near_) return;
    follow = true;
    if (auto *p = part()) cam.wantDist = std::max(5., double(biomolecule(p->molecule).radius) * 5);
}

void CellSpace::selectKind(int kind) {
    double best = 1e300;
    uint32_t id = 0;
    for (size_t i = 0; i < now_.id.size(); ++i) {
        const auto &b = now_.bodies[i];
        if (int(b.kind & 0xffff) != kind || away(b.pos)) continue;
        const double depth = plane.w - glm::dot(b.pos, vec3(plane)); // how far behind the cut
        const double score = depth * 4 + glm::length(b.pos);
        if (score < best) best = score, id = now_.id[i];
    }
    if (id) select(id, true);
}

void CellSpace::selectGene(int number) {
    selected = 0;
    gene = number;
    auto &g = smallestGenome();
    if (number < 0 || number >= int(g.genes.size())) return;
    const size_t node = size_t((g.genes[number].first + g.genes[number].last) / 20);
    if (node >= now_.nodes.size()) return;
    follow = false;
    cam.target = dvec3(now_.nodes[node].pos);
    cam.wantDist = 60;
}

vec3 CellSpace::ray(const View &v, vec2 m) const {
    const float x = (m.x / v.w * 2 - 1) * v.tanHalf * v.aspect(), y = (1 - m.y / v.h * 2) * v.tanHalf;
    return glm::normalize(v.fwd + v.right * x + v.up * y);
}

void CellSpace::click(const View &v, vec2 m) {
    const vec3 d = ray(v, m), eye(v.eye);
    float best = 1e9f;
    uint32_t id = 0;
    int node = -1;
    auto test = [&](vec3 p, float r) { // the distance to this ball along the ray, or a very large number
        const vec3 q = p - eye;
        const float b = glm::dot(q, d);
        if (b < 0 || away(p)) return 1e9f;
        const vec3 s = q - d * b;
        r = std::max(r, b * v.tanHalf / v.h * 6); // a small object is easier to select
        return glm::dot(s, s) < r * r ? b - r * .5f : 1e9f;
    };
    auto &parts = CellCrowd::parts();
    for (size_t i = 0; i < now_.bodies.size(); ++i) {
        const int k = int(now_.bodies[i].kind & 0xffff);
        if (!group[parts[k].group]) continue;
        const auto &b = now_.bodies[i];
        const glm::quat turn(b.turn.w, b.turn.x, b.turn.y, b.turn.z);
        const float t =
            test(b.pos + turn * vec3(0, 0, parts[k].inside), biomolecule(parts[k].molecule).solid);
        if (t < best) best = t, id = now_.id[i];
    }
    if (dna)
        for (size_t i = 0; i < now_.nodes.size(); ++i) {
            if (now_.nodes[i].letter < 0) continue;
            const float t = test(now_.nodes[i].pos, 1.6f);
            if (t < best) best = t, node = int(i);
        }
    if (node >= 0) {
        selected = 0;
        auto &g = smallestGenome();
        const Gene *q = g.at(int(now_.nodes[node].letter));
        gene = q ? int(q - g.genes.data()) : -1;
        cam.target = dvec3(now_.nodes[node].pos);
        follow = false;
        return;
    }
    select(id);
    if (id) follow = true;
}

bool CellSpace::cancel() {
    if (!selected && gene < 0 && !follow) return false;
    select(0);
    follow = false;
    cam.target = {0, 0, 0};
    cam.wantDist = 780;
    return true;
}

// ---------------------------------------------------------------- the picture
void CellSpace::draw(const View &v) {
    auto &r = engine.r;
    r.ao = .9f;
    r.exposure = 1.25f;
    r.bloom = .035f;
    r.contrast = 1.12f;
    r.vignette = .4f;
    if (next.bodies.empty() || !pictures) return;
    // The cut: a plane that looks to the front side of the first view. It goes through the middle of the
    // cell.
    const vec3 front = glm::normalize(vec3(.55f, -.72f, .42f));
    const float size = float(now_.ball + now_.half) + 14;
    plane = vec4(front, cutShown > .985 ? 1e9f : float(cutShown) * size);

    // The list of the molecules, without the groups that the user switched off
    static std::vector<CrowdBody> list;
    list.clear();
    auto &parts = CellCrowd::parts();
    const vec3 way(0, float(twinWay), 0);
    // With "Steady shape" the picture shows where each molecule has been over the last moments instead
    // of where it is in this one. A molecule that only shakes then stands still, and one that really
    // travels still travels: that is the difference the setting is there to show.
    static std::vector<vec3> at;
    at.resize(now_.bodies.size());
    for (size_t i = 0; i < at.size(); ++i) at[i] = now_.bodies[i].pos;
    const std::vector<vec3> &place = motion == MotionSteady ? still.of(at, steadyKeep()) : at;
    for (size_t i = 0; i < now_.bodies.size(); ++i) {
        CrowdBody b = now_.bodies[i];
        const int k = int(b.kind & 0xffff);
        const bool mine = now_.id[i] == selected && selected;
        if (!group[parts[k].group] && !mine) continue;
        b.pos = place[i];
        b.kind = uint32_t(kindOf[k]) | (mine ? CrowdBody::selected : 0);
        list.push_back(b);
    }
    if (twinWay > 0)
        for (CrowdBody b : twinBodies) {
            const int k = int(b.kind & 0xffff);
            if (!group[parts[k].group]) continue;
            b.kind = uint32_t(kindOf[k]);
            b.pos += way;
            list.push_back(b);
        }
    pictures->bodies(list);
    static std::vector<CrowdNode> nodes;
    nodes.clear();
    if (dna) {
        nodes = now_.nodes;
        if (twinWay > 0)
            for (CrowdNode n : twinNodes) {
                n.pos += way;
                nodes.push_back(n);
            }
    }
    pictures->dna(nodes, firstPair, piece);
    if (fresh) {
        fresh = false;
        pictures->full(0, next.full[0]);
        pictures->full(1, next.full[1]);
    }
    std::vector<CrowdMembrane> skins = next.skins;
    if (twinWay > 0) {
        skins.push_back(twinSkin);
        skins.back().shift = way;
    }
    if (!membrane) skins.clear();
    pictures->membrane(skins, firstFat);

    CrowdLook look;
    look.cut = plane;
    // Near an atom, the colours of the elements appear by themselves.
    const float near_ = float(std::clamp((30 - cam.dist) / 18, 0., 1.));
    look.elements = elements ? 1.f : near_ * .8f;
    look.build = build >= 1 ? 2.f : float(build) * 1.02f;
    look.closed = build >= 1 ? 1.f : float(std::clamp((build - .74) / .22, 0., 1.));
    const vec3 water = background() * 1.6f;
    look.fogStart = float(cam.dist * .9);
    look.fog = vec4(water, float(.35 / std::max(40., cam.dist)));
    look.focus = cam.target;
    look.reach = float(std::clamp(cam.dist * .75, 6., twinWay > 0 ? 900. : 480.));
    if (gene >= 0) {
        auto &g = smallestGenome().genes[gene];
        look.markFirst = g.first;
        look.markLast = g.last;
    }
    look.moment = float(std::fmod(engine.wall, 3600.));
    pictures->draw(v, look, r.framebuffer(), r.w, r.h);

    // Paths, names and radiation
    if (engine.ov.paths && trail.size() > 1)
        for (size_t i = 1; i < trail.size(); ++i) {
            const float a = float(i) / trail.size();
            r.line(v.rel(trail[i - 1]), v.rel(trail[i]), vec4(1, .85f, .3f, a * .9f),
                   vec4(1, .85f, .3f, a * .9f), 1.8f);
        }
    if (engine.ov.labels) {
        struct Name {
            float size;
            size_t i;
        };

        std::vector<Name> big;
        for (size_t i = 0; i < now_.bodies.size(); ++i) {
            const auto &b = now_.bodies[i];
            const int k = int(b.kind & 0xffff);
            if (!group[parts[k].group] || away(b.pos)) continue;
            const double d = glm::distance(v.eye, dvec3(b.pos));
            const float px = engine.onScreen(v, biomolecule(parts[k].molecule).solid, d);
            if (now_.id[i] == selected)
                big.push_back({1e9f, i});
            else if (px > 46 && plane.w - glm::dot(b.pos, vec3(plane)) < 14)
                big.push_back({px, i});
        }
        std::sort(big.begin(), big.end(), [](auto &a, auto &b) { return a.size > b.size; });
        for (size_t i = 0; i < std::min<size_t>(9, big.size()); ++i) {
            const auto &b = now_.bodies[big[i].i];
            engine.label(v, dvec3(b.pos), parts[b.kind & 0xffff].name,
                         big[i].size > 1e8f ? ink(255, 225, 130) : ink(225, 235, 250, 215));
        }
        if (gene >= 0) {
            auto &g = smallestGenome().genes[gene];
            const size_t node = size_t((g.first + g.last) / 20);
            if (node < now_.nodes.size())
                engine.label(v, dvec3(now_.nodes[node].pos), "gene " + (g.name.empty() ? g.product : g.name),
                             ink(255, 225, 130));
        }
        if (twinWay > 0)
            engine.label(v, dvec3(0, twinWay, now_.ball + 20), "second daughter cell",
                         ink(200, 225, 255, 220));
    }
    if (engine.ov.radiation) tracks(v);
    r.flush();
}

// Fast particles leave a row of broken molecules in the water.
void CellSpace::tracks(const View &v) {
    for (auto &t : rays) {
        const double age = engine.wall - t.start;
        const float light = float(std::exp(-age * 1.8));
        const float head =
            float(std::min(1., age / .12)); // the particle itself is much faster than the picture
        const vec3 c(.45f, .75f, 1.f);
        Rng g{t.seed};
        for (int i = 0; i < 170; ++i) {
            const float f = float(g.uniform());
            const vec3 p = t.a + (t.b - t.a) * f + vec3(g.direction()) * float(std::abs(g.normal()) * 3);
            if (f > head) continue;
            const float px = std::clamp(v.pixels(1.6, glm::distance(v.eye, dvec3(p))), 1.6f, 22.f);
            engine.r.points.push_back({v.rel(dvec3(p)), px, vec4(c * light, light)});
        }
    }
}

// ---------------------------------------------------------------- the description
void CellSpace::describe(Properties &p) {
    p.group("Conditions");
    p.number("food", "Glucose in the water", live.food,
             {.unit = "mmol/l",
              .least = .001,
              .most = 40,
              .log = true,
              .help = "The pumps work at half speed at 0.02",
              .wiki = "maths-cell-model"});
    p.number("temperature", "Temperature", live.temperature,
             {.unit = "\u00b0C", .least = 5, .most = 50, .format = "%.1f"});
    p.number("antibiotic", "Antibiotic", live.antibiotic,
             {.unit = "\u00b5mol/l", .least = 0, .most = 100, .help = "Chloramphenicol stops the ribosomes"});
    p.toggle("radiation", "Radiation", engine.ov.radiation);
    p.number("damage", "Breaks of the DNA", live.damage, {.unit = "per minute", .least = 0, .most = 5});
    p.group("Picture");
    // One button for the two views people actually want: the whole cell, or the same cell cut in
    // half so you can see what is inside it. The slider under it still gives every value between,
    // and a third turn of the knife takes away more than half. The cut itself slides open and shut
    // over about half a second, thus nothing jumps and you can follow a part as it is uncovered.
    p.action(
        "cutaway", cut > .5 ? "Cut the cell open" : "Close the cell",
        [this] { cut = cut > .5 ? 0. : 1.; },
        "Switches between the whole cell and a half cell with its inside open");
    p.number("cut", "Closed (1) or open (0)", cut, {.least = -.95, .most = 1, .format = "%.2f"});
    p.number("build", "Parts at their place", build, {.least = 0, .most = 1, .format = "%.2f"});
    p.toggle("membrane", "Membrane", membrane);
    p.toggle("dna", "DNA", dna);
    static const char *ids[] = {"genes", "builders", "energyMakers", "helpers", "membraneProteins"};
    for (int i = 0; i < 5; ++i) p.toggle(ids[i], groupName(i), group[i]);
    p.toggle("elements", "Colours of the elements", elements);
    p.number("microseconds", "Speed of the molecules", microseconds,
             {.unit = "\u00b5s per second", .least = 0, .most = 2.5, .wiki = "maths-cell-model"});
    describeMotion(p, "Heat. The water pushes every molecule millions of times a microsecond",
                   "A cell has no pump that carries a molecule from one end to the other. The water pushes each one millions of times in a millionth of a second, and the molecule arrives by chance; at this size chance is fast enough. The jitter is the transport. Slow runs at a twelfth of the speed. Steady shape draws where each molecule has been, thus the ones that only shake stand still. Stages stops at each step of the cell cycle.");
    p.group("Measurements");
    p.measure("energy", "Energy (ATP)", [this] { return moment.energy; }, {.unit = "mmol/l"});
    p.measure("proteins", "Proteins", [this] { return moment.protein * 1e6 / 330; });
    p.measure("ribosomes", "Ribosomes", [this] { return moment.ribosomes; }, {.format = "%.0f"});
    p.measure("copied", "Part of the DNA that is copied", [this] { return moment.copied * 100; },
              {.unit = "%"});
    p.measure("growth", "Doubling time", [this] { return moment.rate > 0 ? std::log(2.) / moment.rate : 0; },
              {.unit = "min"});
    p.measure("divisions", "Divisions", [this] { return double(moment.divisions); }, {.format = "%.0f"});
    p.measure("breaks", "Breaks in the DNA", [this] { return moment.breaks; });
    p.measure("volume", "Volume", [this] { return moment.volume * 1e-9; }, {.unit = "\u00b5m\u00b3"});
    p.measure("diffusion", "Diffusion of small proteins", [this] { return measured; },
              {.unit = "\u00b5m\u00b2/s"});
    p.action("buildUp", "Let the molecules come together", [this] {
        build = 0;
        building = true;
    });
    p.action("follow", "Show a ribosome", [this] { selectKind(0); });
    p.action("whole", "Show the complete cell", [this] { cancel(); });
}
} // namespace qc
