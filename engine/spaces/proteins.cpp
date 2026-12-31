#include "proteins.h"
#include <algorithm>

namespace qc {
const std::vector<ProteinSpace::Preset> &ProteinSpace::presets() {
    static const std::vector<Preset> p{
        {"A chain folds into a protein",
         "Protein G. A chain of 56 amino acids moves because of heat. It finds its shape by "
         "itself: one helix on a sheet of four strands. The order of the amino acids "
         "decides the shape.",
         0, -1, false},
        {"A ribosome makes a protein",
         "The ribosome reads a message and adds one amino acid after the other. The chain "
         "comes out of a tunnel and folds outside. The machine is cut open.",
         1, -1, true},
        {"The store for oxygen",
         "Myoglobin: 151 amino acids make eight helices around a ring with iron. The ring holds "
         "one oxygen molecule. Muscles are red because of it.",
         2, -1, false},
        {"A protein that glows",
         "The green fluorescent protein of a jellyfish. Its strands make a barrel. Only the "
         "complete barrel makes light.",
         3, -1, false},
        {"Four proteins carry oxygen",
         "Haemoglobin: two pairs of proteins find each other in the water. One red blood "
         "cell has 270 million of these machines.",
         -1, 0, false},
        {"DNA winds around proteins",
         "The nucleosome: eight proteins hold 147 letter pairs of DNA. Thus 2 m of DNA fit "
         "into a cell nucleus of 0.006 mm.",
         -1, 1, false},
        {"A motor builds itself",
         "ATP synthase: the ring turns in the membrane, and the head makes ATP, the energy "
         "for nearly all work of a cell.",
         -1, 2, false},
        {"A ribosome builds itself",
         "50 proteins and three RNA chains make the machine that builds all proteins. Its "
         "complete structure needed 40 years of research.",
         -1, 3, false},
        {"A virus builds itself",
         "60 equal proteins close to a shell. There is no plan and no builder: the shape of "
         "the protein is sufficient.",
         -1, 4, false}};
    return p;
}

// One time unit of the folding model, ns
static constexpr double foldUnit = Folding::unitTime * 1e9;

ProteinState &ProteinSpace::state() {
    both.chain = fold.s;
    both.kit = kit.s;
    return both;
}

void ProteinSpace::restored() {
    still.clear(); // after a jump in time the old mean would creep into the picture
    if (folding())
        fold.s = both.chain;
    else
        kit.s = both.kit;
    last = -1;
}

double ProteinSpace::stateTime() const { return folding() ? fold.s.time * foldUnit : kit.s.time; }

double ProteinSpace::stepSize() const { return folding() ? Folding::dt * foldUnit : Assembly::dt; }

void ProteinSpace::advance(int n) {
    fold.celsius = kit.celsius = celsius;
    kit.glue = glue;
    if (folding())
        fold.step(n);
    else
        kit.step(n);
}

void ProteinSpace::choose(int i) {
    preset = std::clamp(i, 0, int(presets().size()) - 1);
    start();
}

// A colour for each part. Neighbours in the list have very different colours.
static vec3 partColour(int i, bool nucleic) {
    if (nucleic) return i % 2 ? vec3(.62f, .33f, .10f) : vec3(.72f, .46f, .14f);
    static const uint32_t table[] = {0x4e8fc7, 0xe0605e, 0x4fb286, 0xe8b04a, 0x8f7ad6, 0x4cc3cf,
                                     0xd977a8, 0x9bbf5a, 0xe28a4d, 0x6f86e0, 0x5aa79b, 0xc98bd9};
    const uint32_t c = table[i % 12];
    const vec3 s = vec3(c >> 16, c >> 8 & 255, c & 255) / 255.f;
    return glm::pow(s, vec3(2.2f)) * .85f; // the table has screen colours, the renderer needs linear light
}

void ProteinSpace::start() {
    if (!crowd) {
        crowd = std::make_unique<Crowd>();
        ribbon = std::make_unique<Ribbon>();
    }
    const auto &p = presets()[preset];
    celsius = 37;
    glue = 1;
    playing = true;
    cam.minDist = .8;
    cam.maxDist = 160;
    cam.pitch = .25;
    cam.yaw = -1.2;
    cam.target = {0, 0, 0};
    cam.fov = .7;
    ++seed;
    crowd->clear();
    kindOf.clear();
    if (folding()) {
        fold.make(p.protein);
        // Atoms that share electrons: they are nearer than 0.19 nm (0.22 nm with sulphur).
        if (bondsFor != p.protein) {
            bondsFor = p.protein;
            bonds.clear();
            light = -1;
            auto &m = fold.molecule();
            for (size_t r = 0; r < m.residues.size(); ++r) {
                auto &a = m.residues[r];
                if (a.letter == 'x' && a.count > 12 && m.chains[a.chain].kind == BioProtein) light = int(r);
                for (size_t q = r; q <= r + 1 && q < m.residues.size(); ++q) {
                    auto &b = m.residues[q];
                    for (uint32_t i = a.first; i < a.first + a.count; ++i)
                        for (uint32_t j = std::max(b.first, i + 1); j < b.first + b.count; ++j) {
                            const float most =
                                m.atoms[i].element == 16 || m.atoms[j].element == 16 ? .22f : .19f;
                            if (glm::distance(m.atoms[i].pos, m.atoms[j].pos) < most)
                                bonds.push_back({int(i), int(j)});
                        }
                }
            }
        }
        if (p.grows) {
            fold.grow(seed);
            // The tunnel of the ribosome: from the place where the amino acids join to the outer side. The
            // proteins L22, L23, L24 and L29 stand around its exit.
            auto &m = biomolecule("ribosome");
            vec3 inside(0), outside(0);
            int ni = 0, no = 0;
            for (auto &c : m.chains) {
                const bool peptide = c.name == "nascent peptide",
                           gate = c.name.find("L22") != std::string::npos ||
                                  c.name.find("L23") != std::string::npos ||
                                  c.name.find("L24") != std::string::npos ||
                                  c.name.find("L29") != std::string::npos;
                if (!peptide && !gate) continue;
                for (uint32_t r = c.first; r < c.first + c.count; ++r)
                    for (int k = 0; k < m.residues[r].count; ++k) {
                        const vec3 q = m.atoms[m.residues[r].first + k].pos;
                        peptide ? (inside += q, ++ni) : (outside += q, ++no);
                    }
            }
            inside /= float(std::max(1, ni));
            outside /= float(std::max(1, no));
            const vec3 axis = glm::normalize(outside - inside);
            float far_ = 0; // the last atom near the axis is at the exit
            for (auto &a : m.atoms) {
                const vec3 q = a.pos - inside;
                const float along = glm::dot(q, axis);
                if (glm::length(q - axis * along) < 1.6f) far_ = std::max(far_, along);
            }
            const float c = axis.x; // the shortest turn from the axis to +x
            ribosomeTurn = glm::normalize(glm::quat(1 + c, glm::cross(axis, vec3(1, 0, 0))));
            ribosomePos = -(ribosomeTurn * (inside + axis * far_)) - vec3(.2f, 0, 0);
            tunnel = vec3(-far_, 0, 0);
            kindOf = {crowd->add(m, {.13f, .30f, .55f}, {.42f, .33f, .24f}, 0, 0, 4)};
            crowd->ready();
            cam.target = {-1, 0, 0};
            cam.setDist(25);
            cam.yaw = -1.75;
        } else {
            fold.unfold(seed);
            cam.setDist(p.protein >= 2 ? 10.5 : 7.5);
        }
        // Small proteins fold in less time. The speed of the clock gives 10 to 20 seconds for each one.
        rate = p.grows ? .075 : p.protein == 0 ? .05 : p.protein == 1 ? .06 : .12;
        begin(.004, 2);
    } else {
        kit.make(p.kit);
        if (kit.equal) // the same protein with five colours, thus you can see the single parts
            for (int i = 0; i < 5; ++i)
                kindOf.push_back(
                    crowd->add(kit.kinds[0], partColour(i, false), {.72f, .46f, .14f}, 0, 0, 200));
        else
            for (size_t i = 0; i < kit.kinds.size(); ++i) {
                const bool nucleic = kit.kinds[i].chains[0].kind != BioProtein;
                kindOf.push_back(
                    crowd->add(kit.kinds[i], partColour(int(i), nucleic), partColour(int(i), true), 0, 0, 8));
            }
        crowd->ready();
        kit.scatter(seed);
        const float size = std::max(kit.room.x, std::max(kit.room.y, kit.room.z));
        cam.setDist(size * (size > 24 ? 2. : 2.5));
        rate = kit.equal ? 50 : 150;
        begin(4, 4000);
    }
    last = -1;
}

void ProteinSpace::unfold() {
    if (!folding()) return;
    fold.chainGrows = false;
    fold.unfold(++seed);
    begin(.004, 2);
}

void ProteinSpace::complete() {
    folding() ? fold.native() : kit.complete();
    fold.chainGrows = false;
    begin(folding() ? .004 : 4, folding() ? 2 : 4000);
}

void ProteinSpace::scatter() {
    if (folding()) return;
    kit.scatter(++seed);
    begin(4, 4000);
}

std::string ProteinSpace::sequence() const {
    std::string s;
    if (folding())
        for (int r : fold.residue) s += fold.molecule().residues[r].letter;
    return s;
}

std::string ProteinSpace::timeText(double t) const {
    char b[64];
    if (t < 1000)
        snprintf(b, 64, "%.*f ns", folding() ? 2 : 0, t);
    else
        snprintf(b, 64, "%.2f \u00b5s", t / 1000);
    return b;
}

std::string ProteinSpace::rateText() const {
    return number(rate) + " ns per second" + (slow ? " (limit of the CPU)" : "");
}

// The five stages of the story. A chain folds, thus its stages are the contacts that have formed; a
// machine builds itself, thus its stages are the parts that have joined. Both run from nothing to done.
const char *ProteinSpace::stageName(int i) const {
    static const char *chain[] = {"The chain is made", "A quarter of the contacts are made",
                                  "Half of the contacts are made", "Nearly folded",
                                  "Folded, as the measurement shows it"};
    static const char *made[] = {"The parts are apart", "The first parts have joined",
                                 "A quarter of the parts are in one piece", "Half of the parts",
                                 "The machine is built"};
    const auto &t = folding() ? chain : made;
    return t[std::clamp(i, 0, 4)];
}

bool ProteinSpace::stageDone(int i) const {
    if (folding()) {
        static const double want[] = {0, .25, .5, .75, .95};
        return fold.s.grown >= fold.size() && built >= want[std::clamp(i, 0, 4)];
    }
    const int parts = std::max(1, int(kit.s.part.size()));
    static const double want[] = {0, .08, .25, .5, .9};
    return double(group) / parts >= want[std::clamp(i, 0, 4)];
}

void ProteinSpace::update(double dt) {
    Stepped::update(dt);
    holdAtStage(); // stops at the next stage when the player asked for stages
    drawn = dt;
    if (engine.wall - last > .1) { // these measurements need some time
        last = engine.wall;
        built = folding() ? fold.formed() : kit.built();
        rmsd = folding() ? fold.distance() : 0;
        group = folding() ? 0 : kit.largest();
    }
}

// ---------------------------------------------------------------- the picture
void ProteinSpace::draw(const View &v) {
    auto &r = engine.r;
    r.ao = 1.1f;
    r.aoRadius = folding() ? .5f : 1.6f;
    r.exposure = 1.15f;
    r.bloom = .05f;
    r.contrast = 1.1f;
    r.vignette = .4f;
    if (!folding())
        drawKit(v);
    else {
        if (presets()[preset].grows) drawRibosome(v);
        drawChain(v);
    }
    if (engine.ov.radiation) // ultraviolet light from above
        for (int i = 0; i < 26; ++i) {
            const double f = std::fmod(engine.wall * .9 + i * .381966, 1.);
            const double R = folding() ? 5 : 14;
            const dvec3 q(std::cos(i * 2.4) * R * std::sqrt(i / 26.),
                          std::sin(i * 2.4) * R * std::sqrt(i / 26.), (1 - 2 * f) * R * 1.4);
            r.line(v.rel(q), v.rel(q + dvec3(0, 0, R * .3)), {.45f, .25f, 1, 0}, {.6f, .4f, 1, .8f}, 2);
        }
    r.flush();
}

void ProteinSpace::drawChain(const View &v) {
    auto &r = engine.r;
    const auto &m = fold.molecule();
    const int n = fold.s.grown;
    // Where the picture takes its places from. With "Steady shape" it is the mean of the last moments,
    // which stands still and shows the fold; otherwise it is the chain as it is in this moment.
    const std::vector<vec3> &x = motion == MotionSteady ? still.of(fold.s.x, steadyKeep()) : fold.s.x;
    // The colour shows the place in the chain: blue is the start, red is the end.
    auto rainbow = [&](int i) {
        const float t = float(i) / std::max(1, fold.size() - 1);
        const vec3 c[] = {{.05f, .16f, .75f},
                          {.03f, .52f, .62f},
                          {.10f, .60f, .16f},
                          {.85f, .60f, .05f},
                          {.80f, .08f, .06f}};
        const float x = t * 3.999f;
        const int k = int(x);
        return c[k] + (c[k + 1] - c[k]) * (x - k);
    };
    const float shine = light >= 0 ? glm::smoothstep(.72f, .88f, float(built)) : 0;
    const vec3 green(.12f, 1.f, .28f);
    if (style <= 1 && n >= 4) {
        std::vector<vec3> side;
        fold.sides(side);
        const auto shape = fold.shapes();
        std::vector<Ribbon::Node> node(n);
        for (int i = 0; i < n; ++i) {
            node[i] = {x[i], side[i], int(shape[i]), rainbow(i), 0};
            if (shine > 0)
                node[i].colour = glm::mix(node[i].colour, vec3(.05f, .62f, .16f), shine),
                node[i].glow = .22f * shine;
        }
        ribbon->add(node, v, drawn);
        ribbon->draw();
    }
    if (style == 3)
        for (int i = 0; i < n; ++i) {
            r.spheres.push_back({v.rel(x[i]), .19f, vec4(rainbow(i), 1)});
            if (i)
                r.cylinders.push_back({v.rel(x[i - 1]), .06f, v.rel(x[i]), 0,
                                       vec4(rainbow(i - 1), 1), vec4(rainbow(i), 1)});
        }
    // The atoms. Near the camera, they also appear in the ribbon view.
    std::vector<vec3> at;
    const bool helpers = style == 0;
    fold.atoms(at);
    auto colour = [&](int e, vec3 carbon) -> vec3 {
        return e == 6    ? carbon
               : e == 7  ? vec3(.10f, .2f, .85f)
               : e == 8  ? vec3(.8f, .06f, .05f)
               : e == 16 ? vec3(.9f, .72f, .06f)
               : e == 26 ? vec3(.85f, .30f, .05f)
                         : vec3(.5f, .4f, .6f);
    };
    std::vector<int> ball(m.atoms.size(), 0); // place of the amino acid in the chain, for the colour
    for (int i = 0; i < fold.size(); ++i)
        for (int k = 0; k < m.residues[fold.residue[i]].count; ++k)
            ball[m.residues[fold.residue[i]].first + k] = i;
    if (style != 3) {
        std::vector<uint8_t> shown(m.atoms.size(), 0);
        for (auto &q : m.residues) {
            const bool own = m.chains[q.chain].kind == BioProtein,
                       special = !own || &q - m.residues.data() == light;
            if (helpers && !special)
                continue; // the ribbon shows the chain. Only the ring with iron needs atoms
            if (!own && (q.count < 2 || m.chains[q.chain].name.find("FATE ION") != std::string::npos))
                continue; // salt from the water of the crystal
            for (uint32_t i = q.first; i < q.first + q.count; ++i) {
                if (std::isnan(at[i].x)) continue;
                shown[i] = 1;
                const int e = m.atoms[i].element;
                const vec3 carbon =
                    own ? glm::mix(vec3(.42f), rainbow(ball[i]), .75f) : vec3(.75f, .12f, .06f);
                const bool glows = &q - m.residues.data() == light;
                vec3 c = colour(e, carbon);
                if (glows) c = glm::mix(c, green, shine);
                r.spheres.push_back({v.rel(at[i]),
                                     style == 2 ? vdwRadius(e)
                                     : special  ? .075f
                                                : .045f,
                                     vec4(c, 1), glows ? 2.6f * shine : 0});
            }
        }
        if (style != 2)
            for (auto &b : bonds) {
                if (!shown[b.x] || !shown[b.y] || glm::distance(at[b.x], at[b.y]) > .4f) continue;
                const bool own = m.chains[0].count && ball[b.x] >= 0;
                (void)own;
                r.cylinders.push_back(
                    {v.rel(at[b.x]), .022f, v.rel(at[b.y]), 0,
                     vec4(colour(m.atoms[b.x].element, glm::mix(vec3(.42f), rainbow(ball[b.x]), .75f)), 1),
                     vec4(colour(m.atoms[b.y].element, glm::mix(vec3(.42f), rainbow(ball[b.y]), .75f)), 1)});
            }
    }
    if (shine > 0) { // the light around the barrel
        const auto &q = m.residues[light];
        const vec3 p = at[q.first + q.count / 2];
        const float px = v.pixels(2.6, glm::distance(v.eye, dvec3(p)));
        r.points.push_back({v.rel(p), px * 2, vec4(green * .10f * shine, 1)});
        r.points.push_back({v.rel(p), px * .7f, vec4(green * .22f * shine, 1)});
    }
    if (contacts)
        for (auto &c : fold.contacts) {
            if (c.j >= n) continue;
            const vec3 d = x[c.i] - x[c.j];
            if (glm::dot(d, d) > 1.44f * c.length2) continue;
            r.line(v.rel(x[c.i]), v.rel(x[c.j]), {1, .85f, .35f, .5f}, {1, .85f, .35f, .5f},
                   1.4f);
        }
    if (fold.chainGrows && n < fold.size()) {
        // The part of the chain that is still in the tunnel: about 30 amino acids
        const int hidden = std::min(fold.size() - n, 30);
        vec3 before = x[n - 1];
        for (int k = 0; k < hidden; ++k) {
            const float f = float(k + 1) / 30;
            const vec3 q = tunnel * f + vec3(0, std::sin(f * 21.f), std::cos(f * 21.f)) * .16f;
            r.spheres.push_back({v.rel(q), .19f, vec4(rainbow(n + k), 1), .25f});
            r.cylinders.push_back(
                {v.rel(before), .06f, v.rel(q), .2f, vec4(rainbow(n + k), 1), vec4(rainbow(n + k), 1)});
            before = q;
        }
    }
    if (engine.ov.labels && n > 1) {
        engine.label(v, x[0], "start of the chain", ink(150, 180, 255, 220));
        if (n == fold.size()) engine.label(v, x[n - 1], "end", ink(255, 150, 140, 220));
        // Names of amino acids near the camera
        if (cam.dist < 4)
            for (int i = 1; i + 1 < n; ++i)
                if (glm::distance(v.eye, dvec3(x[i])) < 3.2)
                    engine.label(v, x[i],
                                 std::string(aminoName(m.residues[fold.residue[i]].letter)) + " " +
                                     std::to_string(i + 1),
                                 ink(220, 230, 245, 190));
    }
}

void ProteinSpace::drawRibosome(const View &v) {
    std::vector<CrowdBody> b{{ribosomePos, uint32_t(kindOf[0]),
                              vec4(ribosomeTurn.x, ribosomeTurn.y, ribosomeTurn.z, ribosomeTurn.w)}};
    crowd->bodies(b);
    CrowdLook look;
    // The plane goes through the tunnel and faces the camera.
    if (open) {
        vec3 side = -v.fwd;
        side.x = 0;
        side = glm::length(side) > .05f ? glm::normalize(side) : vec3(0, 0, 1);
        look.slice = vec4(side, -.28f);
    }
    look.focus = {-9, 0, 0};
    look.reach = 15;
    look.fogStart = float(cam.dist + 4);
    look.fog = vec4(background(), .02f);
    crowd->draw(v, look, engine.r.framebuffer(), engine.r.w, engine.r.h);
    engine.label(v, dvec3(-9, 0, 9), "ribosome", ink(170, 200, 240, 220));
}

void ProteinSpace::drawKit(const View &v) {
    std::vector<CrowdBody> b(kit.s.part.size());
    // The same mean as for a chain: with "Steady shape" the parts stop trembling and the machine that
    // they build can be seen. Only the places are averaged, not the turns: a mean of turns means little.
    std::vector<vec3> at(kit.s.part.size());
    for (size_t i = 0; i < at.size(); ++i) at[i] = kit.s.part[i].pos;
    const std::vector<vec3> &pos = motion == MotionSteady ? still.of(at, steadyKeep()) : at;
    for (size_t i = 0; i < b.size(); ++i) {
        auto &p = kit.s.part[i];
        const int k = kit.equal ? int(i) % 5 : kit.kindOf[i];
        b[i] = {pos[i], uint32_t(kindOf[k]), vec4(p.turn.x, p.turn.y, p.turn.z, p.turn.w)};
    }
    crowd->bodies(b);
    CrowdLook look;
    look.focus = cam.target;
    look.reach = float(std::clamp(cam.dist * .5, 4., 60.));
    look.fogStart = float(cam.dist);
    look.fog = vec4(background() * 1.4f, float(.4 / cam.dist));
    look.elements = float(std::clamp((9 - cam.dist) / 5, 0., 1.)) * .8f;
    crowd->draw(v, look, engine.r.framebuffer(), engine.r.w, engine.r.h);
    // The RNA of the virus
    auto &rna = kit.s.rna;
    for (size_t i = 0; i < rna.size(); ++i) {
        const vec4 c(.72f, .40f, .10f, 1);
        engine.r.spheres.push_back({v.rel(rna[i]), .42f, c});
        if (i) engine.r.cylinders.push_back({v.rel(rna[i - 1]), .36f, v.rel(rna[i]), 0, c, c});
    }
    if (engine.ov.labels && !kit.equal)
        for (size_t i = 0; i < b.size(); ++i) {
            const auto &k = kit.kinds[kit.kindOf[i]];
            const float px = engine.onScreen(v, k.solid, glm::distance(v.eye, dvec3(b[i].pos)));
            if (px < 26) continue;
            std::string n = k.name.substr(0, k.name.find('('));
            engine.label(v, b[i].pos, n, ink(225, 235, 250, 190));
        }
}

void ProteinSpace::describe(Properties &p) {
    p.group("Conditions");
    p.number("temperature", "Temperature", celsius,
             {.unit = "\u00b0C",
              .least = 0,
              .most = 140,
              .help = "Above the melting point, the protein loses its shape",
              .wiki = "maths-go-model",
              .format = "%.1f"});
    if (!folding())
        p.number("bonds", "Strength of the bonds", glue,
                 {.least = 0,
                  .most = 2,
                  .help = "0: the machine falls apart",
                  .wiki = "maths-go-model",
                  .format = "%.2f"});
    describeMotion(p, "Heat. Water strikes it ten thousand billion times a second",
                   "At 37 \u00b0C a water molecule strikes this protein about ten thousand billion times in a second, and every strike moves it. The shaking is the heat itself, and it is also what folds the chain: it tries shape after shape until one holds. Slow runs at a twelfth of the speed. Steady shape draws the mean of the last moments, which is what every measured structure is. Stages stops at each step of the fold.");
    p.group("Picture");
    if (folding()) {
        p.choice("style", "Style", style, {"Ribbon", "Ribbon and atoms", "All atoms", "Amino acids"});
        p.toggle("contacts", "Pairs that touch", contacts);
        if (presets()[preset].grows) p.toggle("open", "Cut the ribosome open", open);
    }
    p.group("Measurements");
    if (folding()) {
        p.fact("protein", "Protein",
               [this] { return std::string(foldProteins()[presets()[preset].protein].name); });
        p.measure("length", "Amino acids", [this] { return double(fold.s.grown); }, {.format = "%.0f"});
        p.measure("folded", "Contacts that exist", [this] { return built * 100; },
                  {.unit = "%", .format = "%.0f"});
        p.measure("distance", "Distance from the real structure", [this] { return rmsd; },
                  {.unit = "nm", .format = "%.2f"});
        p.measure("size", "Radius of the chain", [this] { return fold.spread(); },
                  {.unit = "nm", .format = "%.2f"});
        p.measure("energy", "Energy", [this] { return fold.energy() * Folding::energyUnit; },
                  {.unit = "kJ/mol", .format = "%.0f"});
        p.measure("melting", "Melting temperature",
                  [this] { return foldProteins()[presets()[preset].protein].melt; },
                  {.unit = "\u00b0C", .format = "%.0f"});
        p.action("unfold", "Unfold the chain", [this] { unfold(); }, "Start again with a random chain");
        p.action("complete", "Show the real structure", [this] { complete(); });
    } else {
        p.fact("machine", "Machine", [this] { return std::string(kits()[presets()[preset].kit].name); });
        p.measure("parts", "Parts", [this] { return double(kit.s.part.size()); }, {.format = "%.0f"});
        p.measure("joined", "Parts in the largest group", [this] { return double(group); },
                  {.format = "%.0f"});
        p.measure("built", "Bonds that exist", [this] { return built * 100; },
                  {.unit = "%", .format = "%.0f"});
        p.action("scatter", "Take it apart", [this] { scatter(); }, "All parts go to random places");
        p.action("complete", "Show the complete machine", [this] { complete(); });
    }
}
} // namespace qc
