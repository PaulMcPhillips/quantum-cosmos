#include "minicell.h"
#include "../core/constants.h"
#include <algorithm>
#include <cmath>

namespace qc {
// ---------------------------------------------------------------- the life of the cell
// The chemistry of life is 2.2 times faster for each 10 degrees. Above 43 degrees, proteins lose their shape.
double CellLife::heat(double c) {
    auto damage = [](double t) { return 1 / (1 + std::exp((t - 43) / .8)); };
    return std::pow(2.2, (c - 37) / 10) * damage(c) / damage(37);
}

// The pumps in the membrane work at half of their speed at 0.02 mmol per litre (Michaelis and Menten).
double CellLife::feed(double g) { return g / (g + .02); }

// Calculates the balance of the cell in steps of 2 seconds.
void CellLife::solve(const CellSettings &s, double minutes, double from) {
    const double sphere0 = 4 / 3. * k::pi * std::pow(radius0, 3), area0 = 4 * k::pi * radius0 * radius0;
    const double hot = heat(s.temperature), food = feed(s.food);
    const double free_ = 1 / (1 + s.antibiotic / 2.); // half of the ribosomes stop at 2 micromol per litre
    CellMoment m;
    const double dt = 2; // s
    int first = 0;
    if (from <= 0 || line.empty()) {
        line.clear();
        divided.clear();
        m.protein = protein0;
        m.ribosomes = ribosomes0;
        m.area = m.bornArea = area0;
        m.volume = sphere0;
        m.skin = area0 / protein0;
    } else { // continue from the last sample before this time
        const size_t i = std::min(size_t(from * per), line.size() - 1);
        m = line[i];
        line.resize(i);
        std::erase_if(divided, [&](double t) { return t > m.time; });
        first = int(std::lround(m.time * 60 / dt));
    }
    double order = m.time;
    const int steps = int(minutes * 60 / dt);
    for (int i = first; i <= steps; ++i) {
        m.time = i * dt / 60;
        // Energy. The enzymes break glucose and load ATP. The ribosomes and all other work use ATP. The cell
        // has ATP for only 3 seconds. Thus the level is always in balance: find the level where both flows
        // are equal.
        double enzymes = m.protein / protein0;
        double need =
            4 * m.ribosomes * active * free_ * speed + 1.3e4 * enzymes; // ATP for each second at full speed
        double lo = 0, hi = 5;                                          // mmol per litre
        for (int k = 0; k < 40; ++k) {
            double e = (lo + hi) / 2, room = 1 - e / 5;
            double load = 3.6e4 * enzymes * food * room / (room + .12), use = need * e / (e + .5);
            (load > use ? lo : hi) = e;
        }
        m.energy = (lo + hi) / 2;
        double power = m.energy / (m.energy + .5) / .878; // 1 with much food (3.6 mmol per litre)
        // Ribosomes join amino acids. 14 % of the new proteins are parts of new ribosomes. This is the same
        // part as in the measured cell, thus the number of ribosomes for each protein stays equal.
        double made = m.ribosomes * active * free_ * speed * hot * power;
        m.made = made;
        const double share = ribosomes0 * perRibosome / (protein0 * 1e6);
        double before = m.protein;
        m.protein += made * dt / 1e6;
        m.ribosomes += share * made * dt / perRibosome;
        m.rate = made / (m.protein * 1e6) * 60;
        // The messages (mRNA) live for 3.4 minutes. Their number follows from the energy and the size.
        m.messages = 200 * enzymes * std::min(1., power);
        // The enzymes also make the fats of the membrane.
        m.area += (m.protein - before) * m.skin;
        // Radiation breaks the DNA. The repair needs 30 minutes for half of the breaks.
        m.breaks += (s.damage - m.breaks * std::log(2.) / 30 * hot * std::min(1., power)) * dt / 60;
        // The copy of the DNA starts when the cell has a certain volume for each start point (Donachie 1968).
        if (!m.twoCopies) {
            bool start = m.volume >= 1.105 * sphere0;
            if (start || m.copied > 0) {
                // Two copy machines start at the same place and go in opposite directions around the ring. A
                // break stops a machine until its repair.
                double letters = 2 * forkSpeed * hot * m.energy / (m.energy + 1.2) / (1 + m.breaks / 2);
                m.copied += letters * dt / 543379;
                if (m.copied >= 1) m.copied = 1, m.twoCopies = true;
            }
        }
        // The shape. First the cell is a sphere. When its volume is two times the volume at birth, it adds
        // only membrane: a neck forms, until there are two spheres.
        double ball = std::pow(m.area / (4 * k::pi), 1.5) * 4 / 3 * k::pi;
        double most = 2 * sphere0 * std::pow(m.bornArea / area0, 1.5);
        m.volume = std::min(ball, most);
        // Without a complete copy of the DNA, the neck cannot close. The cell becomes larger.
        double sphereArea = std::cbrt(36 * k::pi * m.volume * m.volume);
        if (!m.twoCopies && m.area > 1.12 * sphereArea)
            m.volume = std::pow(m.area / 1.12, 1.5) / std::sqrt(36 * k::pi);
        if (order <= m.time + 1e-9) {
            line.push_back(m);
            order += 1 / per;
        }
        // Division: the area is sufficient for two spheres. Chance gives each daughter slightly different
        // parts.
        sphereArea = std::cbrt(36 * k::pi * m.volume * m.volume);
        if (m.twoCopies && m.area >= 1.2599 * sphereArea) {
            divided.push_back(m.time);
            Rng g{hash64(s.seed * 1000 + m.divisions) | 1};
            double n = m.ribosomes, part = .5 + g.normal() * .5 / std::sqrt(n);
            m.ribosomes = n * std::clamp(part, .4, .6);
            m.protein *= .5 + g.normal() * .008; // about 3000 copies of a usual protein
            m.area /= 2;
            m.volume /= 2;
            m.bornArea = m.area;
            m.skin = m.area / m.protein;
            m.copied = 0;
            m.twoCopies = false;
            m.breaks /= 2;
            m.born = m.time;
            ++m.divisions;
        }
    }
}

CellMoment CellLife::at(double t) const {
    if (line.empty()) return {};
    size_t i = std::min(size_t(std::max(0., t) * per), line.size() - 1);
    CellMoment a = line[i];
    if (i + 1 < line.size() && line[i + 1].divisions == a.divisions) { // a straight line between two samples
        auto &b = line[i + 1];
        double f = std::clamp((t - a.time) / (b.time - a.time), 0., 1.);
        for (double CellMoment::*v :
             {&CellMoment::protein, &CellMoment::ribosomes, &CellMoment::messages, &CellMoment::energy,
              &CellMoment::copied, &CellMoment::breaks, &CellMoment::area, &CellMoment::volume,
              &CellMoment::rate, &CellMoment::made})
            a.*v += (b.*v - a.*v) * f;
    }
    a.time = t;
    return a;
}

double CellLife::doubling() const {
    return divided.size() < 2 ? 0 : divided.back() - divided[divided.size() - 2];
}

// ---------------------------------------------------------------- the shape
// Two spheres with radius 1 whose middles are 2 c apart. V and A are the values of the joined shape without
// the wall between them. c = 0 is one sphere, c = 1 is two complete spheres.
double CellShape::areaRatio(double c) {
    double v = 2 * k::pi * (2 / 3. + c - c * c * c / 3), a = 4 * k::pi * (1 + c);
    return a / std::cbrt(36 * k::pi * v * v);
}

void CellShape::make(double volume, double area) {
    double want = area / std::cbrt(36 * k::pi * volume * volume), lo = 0, hi = .985;
    for (int i = 0; i < 40; ++i) (areaRatio((lo + hi) / 2) < want ? lo : hi) = (lo + hi) / 2;
    double c = want < 1.0005 ? 0 : lo;
    ball = std::cbrt(volume / (2 * k::pi * (2 / 3. + c - c * c * c / 3)));
    half = c * ball;
    // Follow the outline from one pole to the other pole. For each direction from the origin, find the
    // distance of the membrane. Then sum the area of the narrow rings.
    const int n = 720;
    std::vector<dvec3> p(n + 1); // distance from the axis, y, area from the first pole
    for (int i = 0; i <= n; ++i) {
        double t = k::pi * i / n, s = std::sin(t), y = std::cos(t), a = 0, b = ball * 2.2;
        for (int q = 0; q < 30; ++q) {
            double m = (a + b) / 2;
            (outside(vec3(float(m * s), float(m * y), 0)) < 0 ? a : b) = m;
        }
        p[i] = {a * s, a * y, 0};
        if (i)
            p[i].z = p[i - 1].z +
                     k::pi * (p[i].x + p[i - 1].x) * std::hypot(p[i].x - p[i - 1].x, p[i].y - p[i - 1].y);
    }
    surface = p[n].z;
    ring.resize(257);
    for (int i = 0, j = 0; i <= 256; ++i) {
        double q = std::sin(k::pi / 2 * i / 256), a = q * q * surface;
        while (j < n - 1 && p[j + 1].z < a) ++j;
        double f = std::clamp((a - p[j].z) / std::max(1e-9, p[j + 1].z - p[j].z), 0., 1.);
        dvec3 v = p[j] + (p[j + 1] - p[j]) * f;
        vec3 m = normal(vec3(float(v.x), float(v.y), 0));
        ring[i] = vec4(float(v.x), float(v.y), m.x, m.y);
    }
    ring[0] = {0, ring[0].y, 0, 1};
    ring[256] = {0, ring[256].y, 0, -1};
}

// The distance to two spheres. A smooth minimum makes the neck round.
float CellShape::outside(vec3 p) const {
    float a = glm::length(p - vec3(0, float(half), 0)) - float(ball),
          b = glm::length(p + vec3(0, float(half), 0)) - float(ball);
    float k_ = .1f * float(half), h = std::max(k_ - std::abs(a - b), 0.f);
    return std::min(a, b) - (k_ > 0 ? h * h / (4 * k_) : 0);
}

vec3 CellShape::normal(vec3 p) const {
    const float e = .5f;
    vec3 g(outside(p + vec3(e, 0, 0)) - outside(p - vec3(e, 0, 0)),
           outside(p + vec3(0, e, 0)) - outside(p - vec3(0, e, 0)),
           outside(p + vec3(0, 0, e)) - outside(p - vec3(0, 0, e)));
    float l = glm::length(g);
    return l > 1e-6f ? g / l : vec3(0, 1, 0);
}

double CellShape::fatRadius(double u) const {
    double x = std::clamp(u, 0., 1.) * 256;
    int i = std::min(int(x), 255);
    return ring[i].x + (ring[i + 1].x - ring[i].x) * (x - i);
}

// ---------------------------------------------------------------- the molecules
// The measured cell has 77 000 proteins of 452 kinds. The structures of most of them are not known. Thus 20
// known molecules stand for all of them. The total numbers agree with the measured cell: 503 ribosomes, 187
// RNA polymerases, 5800 tRNA, 120 machines that remove RNA, and about 9000 proteins in the membrane.
const std::vector<CellPart> &CellCrowd::parts() {
    static const std::vector<CellPart> p = {
        {"ribosome", "Ribosome",
         "Reads a message (mRNA) and builds a protein. It has 3 RNA chains and 50 proteins.", 1, 503, 50,
         false, 0},
        {"rna_polymerase", "RNA polymerase", "Reads a gene in the DNA and writes a message (mRNA).", 0, 187,
         5, false, 0},
        {"synthetase", "tRNA synthetase", "Puts the correct amino acid on each tRNA.", 1, 1500, 2, false, 0},
        {"ef_tu", "Elongation factor Tu", "Brings a tRNA with its amino acid to a ribosome.", 1, 2100, 1,
         false, 0},
        {"trna", "tRNA", "Carries one amino acid. One end reads three letters of the message.", 1, 3700, 0,
         false, 0},
        {"rnase", "Ribonuclease J", "Cuts old messages. Thus the cell can use their parts again.", 0, 120, 4,
         false, 0},
        {"gapdh", "GAPDH", "Glucose to energy, step 6. It has 4 equal proteins.", 2, 200, 4, false, 0},
        {"ldh", "Lactate dehydrogenase", "Glucose to energy, the last step. It makes lactic acid.", 2, 200, 4,
         false, 0},
        {"pyruvate_kinase", "Pyruvate kinase", "Glucose to energy, step 10. It loads ATP.", 2, 150, 4, false,
         0},
        {"enolase", "Enolase", "Glucose to energy, step 9. It has 8 equal proteins.", 2, 100, 8, false, 0},
        {"pgk", "Phosphoglycerate kinase", "Glucose to energy, step 7. It loads ATP.", 2, 6500, 1, false, 0},
        {"tim", "Triosephosphate isomerase", "Glucose to energy, step 5. One of the fastest enzymes.", 2,
         9000, 2, false, 0},
        {"dnak", "Chaperone DnaK", "Holds new proteins until they have folded correctly.", 3, 1900, 1, false,
         0},
        {"hpr", "Phosphocarrier HPr", "Carries phosphate from the food to the sugar pump.", 2, 4200, 1, false,
         0},
        {"thioredoxin", "Thioredoxin", "Repairs proteins that oxygen damaged.", 3, 2600, 1, false, 0},
        {"atp_synthase", "ATP synthase", "A motor that turns. In this cell it uses ATP to push protons out.",
         4, 110, 22, true, -9.5f},
        {"abc", "ABC transporter", "A pump. It uses ATP to move molecules through the membrane.", 4, 900, 2,
         true, -3.4f},
        {"secy", "SecYEG channel", "A gate. New membrane proteins enter the membrane through it.", 4, 220, 3,
         true, -1.4f},
        {"pts", "Sugar pump (PTS)", "Brings glucose into the cell and puts a phosphate on it.", 4, 500, 2,
         true, 0},
        {"binding", "Binding protein", "Sits on the outer side and catches food for the pumps.", 4, 3100, 1,
         true, 5.5f},
    };
    return p;
}

// The speed of the heat movement (Stokes and Einstein): D = k T / (6 pi viscosity r). Small molecules and the
// flow around other proteins slow a protein in a cell. Thus the viscosity here is 13 times the value of pure
// water at 37 degrees (0.69 mPa s). With the collisions of the crowd, a protein of 27 kDa then has about 10
// square micrometres for each second. The measured value in bacteria is 8 (Elowitz et al. 1999).
double CellCrowd::diffusion(double r) {
    return k::kB * 310.15 / (6 * k::pi * 9e-3 * r * 1e-9) * 1e9; // m^2/s to nm^2/ns
}

// ---- the search grid
void CellCrowd::Grid::build(const std::vector<vec4> &p, float side_, vec3 lo, vec3 high) {
    side = side_;
    low = lo;
    dim = glm::max(glm::ivec3(1), glm::ivec3((high - low) / side) + 1);
    size_t n = p.size(), cells = size_t(dim.x) * dim.y * dim.z;
    cell.resize(n);
    parallelFor(
        int(n),
        [&](int a, int e) {
            for (int i = a; i < e; ++i) {
                glm::ivec3 q = glm::clamp(glm::ivec3((vec3(p[i]) - low) / side), glm::ivec3(0), dim - 1);
                cell[i] = uint32_t((q.z * dim.y + q.y) * dim.x + q.x);
            }
        },
        4096);
    // Counting sort: count the points of each cell, add the counts, then put each point at its place.
    start.assign(cells + 1, 0);
    for (size_t i = 0; i < n; ++i) ++start[cell[i] + 1];
    for (size_t i = 0; i < cells; ++i) start[i + 1] += start[i];
    point.resize(n);
    id.resize(n);
    std::vector<uint32_t> at(start.begin(), start.end() - 1);
    for (size_t i = 0; i < n; ++i) {
        uint32_t k = at[cell[i]]++;
        point[k] = p[i];
        id[k] = uint32_t(i);
    }
}

template <class F>
void CellCrowd::Grid::near(vec3 p, F f) const {
    glm::ivec3 q((p - low) / side), a = glm::clamp(q - 1, glm::ivec3(0), dim - 1),
                                    b = glm::clamp(q + 1, glm::ivec3(0), dim - 1);
    for (int z = a.z; z <= b.z; ++z)
        for (int y = a.y; y <= b.y; ++y) {
            size_t row = size_t(z * dim.y + y) * dim.x;
            for (uint32_t k = start[row + a.x], e = start[row + b.x + 1]; k < e; ++k) f(point[k], id[k]);
        }
}

// ---- places
// The part of the other half that a copy of the DNA can use. It becomes zero while the neck forms.
static double room(double ball, double half) {
    return half > 0 ? ball * std::max(0., 1 - 2.2 * half / ball) : ball;
}

// The radius of the cell at the height y.
static double width(double ball, double half, double y) {
    double d = std::abs(y) - half;
    return std::sqrt(std::max(ball * ball * .01, ball * ball - d * d));
}

// Keeps a point inside of the membrane. The membrane is 5 nm thick, thus its inner side is 2.5 nm from the
// middle. When the neck forms, each copy of the DNA must go to its own half.
void CellCrowd::walls(vec3 &p, float r, int copy) const {
    float o = shape.outside(p) + r + 2.7f;
    if (o > 0) p -= shape.normal(p) * std::min(o, 6.f);
    if (copy >= 0 && shape.half > 0) {
        float free_ = float(room(shape.ball, shape.half)), y = copy ? p.y : -p.y;
        if (y < -free_) p.y += (copy ? 1 : -1) * std::min(-free_ - y, .8f);
    }
}

// The shortest turn from the direction a to the direction b. Both have the length 1.
static glm::quat between(vec3 a, vec3 b) {
    float c = glm::dot(a, b);
    if (c < -.9999f) return glm::quat(0, 1, 0, 0); // opposite directions: half a turn around x
    return glm::normalize(glm::quat(1 + c, glm::cross(a, b)));
}

// Puts a body of the membrane at its place on the surface.
void CellCrowd::surface(Body &b) const {
    float x = std::clamp(b.u, 0.f, 1.f) * 256;
    int i = std::min(int(x), 255);
    vec4 q = shape.ring[i] + (shape.ring[i + 1] - shape.ring[i]) * (x - i);
    vec3 r(std::cos(b.angle), 0, std::sin(b.angle)), n = glm::normalize(r * q.z + vec3(0, q.w, 0));
    b.pos = r * q.x + vec3(0, q.y, 0);
    // First the spin of the body around its own axis, then its axis z goes to the normal of the membrane.
    b.turn = between(vec3(0, 0, 1), n) * glm::angleAxis(b.spin, vec3(0, 0, 1));
}

vec3 CellCrowd::centre(const Body &b) const { return b.pos + b.turn * vec3(0, 0, parts()[b.kind].inside); }

void CellCrowd::place(Body &b, uint16_t kind) {
    auto &part = parts()[kind];
    b.kind = kind;
    b.id = next++;
    // The radius for collisions. A ball with the volume of the protein would be too small, because a protein
    // is not round. This factor gives the size that other molecules feel.
    b.radius = kind == 0 ? 11.3f : biomolecule(part.molecule).solid * 1.12f;
    if (part.membrane) {
        // The area between the pole and the table position u is sin^2(pi u / 2). This gives equal density.
        b.u = float(std::asin(std::sqrt(rng.uniform())) * 2 / k::pi);
        b.angle = float(rng.uniform() * 2 * k::pi);
        b.spin = float(rng.uniform() * 2 * k::pi);
        surface(b);
        return;
    }
    b.turn = glm::normalize(
        glm::quat(float(rng.normal()), float(rng.normal()), float(rng.normal()), float(rng.normal())));
    vec3 lim(float(shape.ball), float(shape.ball + shape.half), float(shape.ball));
    for (int k = 0; k < 400; ++k) {
        b.pos = vec3(float(rng.range(-1, 1)), float(rng.range(-1, 1)), float(rng.range(-1, 1))) * lim;
        if (shape.outside(b.pos) > -b.radius - 2.7f) continue;
        bool ok = true;
        if (!big.point.empty())
            big.near(b.pos, [&](const vec4 &q, uint32_t) {
                float r = q.w + b.radius;
                vec3 d = vec3(q) - b.pos;
                if (glm::dot(d, d) < r * r) ok = false;
            });
        if (ok) return;
    }
}

// ---- the DNA
// A random path of DNA: a stiff thread that turns slowly. It avoids the ribosomes and the membrane, and it
// prefers places without DNA. At its end, it goes to the point "to".
void CellCrowd::walk(std::vector<vec3> &path, vec3 from, vec3 to, int count, int copy) {
    const float step = 10 * dnaRise, cube = 16;
    glm::ivec3 n(
        glm::ivec3(vec3(float(shape.ball), float(shape.ball + shape.half), float(shape.ball)) * 2.f / cube) +
        2);
    std::vector<float> used(size_t(n.x) * n.y * n.z, 0);
    vec3 mid = vec3(n) * cube * .5f;
    auto density = [&](vec3 p) -> float & {
        glm::ivec3 q = glm::clamp(glm::ivec3((p + mid) / cube), glm::ivec3(0), n - 1);
        return used[size_t(q.z * n.y + q.y) * n.x + q.x];
    };
    vec3 p = from, d(rng.direction());
    path.clear();
    for (int i = 0; i < count; ++i) {
        path.push_back(p);
        density(p) += 1;
        float left = float(count - i), way = glm::distance(p, to);
        vec3 best = d;
        float least = 1e9f;
        for (int k = 0; k < 7; ++k) {
            vec3 e = glm::normalize(
                d + .26f * vec3(float(rng.normal()), float(rng.normal()), float(rng.normal())));
            // Near the end, turn to the target. The thread needs some length to arrive there.
            if (way > left * step * .55f) e = glm::normalize(e + (to - p) / std::max(way, 1.f) * .35f);
            vec3 q = p + e * step, far_ = p + e * 14.f;
            float bad = density(far_) * .5f + density(p + e * 26.f) * .25f;
            bad += std::max(0.f, shape.outside(far_) + 9) * 3;
            if (copy >= 0 && shape.half > 0)
                bad += std::max(0.f, (copy ? -1 : 1) * far_.y - float(room(shape.ball, shape.half)));
            big.near(far_, [&](const vec4 &b, uint32_t) {
                bad += std::max(0.f, 14.5f - glm::distance(vec3(b), far_)) * 4;
            });
            big.near(q, [&](const vec4 &b, uint32_t) {
                bad += std::max(0.f, 12.8f - glm::distance(vec3(b), q)) * 9;
            });
            if (bad < least) least = bad, best = e;
        }
        d = best;
        p += d * step;
        walls(p, 1.5f, copy);
    }
    // The last step does not end exactly at the target. The last 600 nodes share the difference.
    vec3 gap = to - p;
    int m = std::min(600, count - 1);
    for (int k = 1; k <= m; ++k) {
        float f = float(k) / m;
        path[count - 1 - (m - k)] += gap * f * f * (3 - 2 * f);
    }
}

// The DNA is a thread of stiff pieces. This function moves the nodes, until each piece has its correct length
// and the thread does not bend too much. The method is "position based dynamics": it corrects positions, not
// forces.
void CellCrowd::chain(int copy) {
    auto &p = dna[copy];
    int n = int(p.size());
    if (n < 4) return;
    const float step = 10 * dnaRise;
    auto link = [&](int i, int j, float want, bool longer, float part) {
        if (copy && (!has[i] || !has[j])) return;
        vec3 d = p[j] - p[i];
        float l = std::max(glm::length(d), .01f);
        if (longer && l > want) return;
        d *= (l - want) / l * part;
        p[i] += d;
        p[j] -= d;
    };
    // Two pieces that touch cannot move at the same time. Thus first all even pieces move, then all odd
    // pieces.
    for (int round = 0; round < 2; ++round) {
        for (int odd = 0; odd < 2; ++odd)
            parallelFor(
                n / 2,
                [&](int a, int e) {
                    for (int k = a; k < e; ++k) link(2 * k + odd, (2 * k + odd + 1) % n, step, false, .48f);
                },
                2048);
        for (int part = 0; part < 4; ++part)
            parallelFor(
                n / 4,
                [&](int a, int e) {
                    for (int k = a; k < e; ++k)
                        link(4 * k + part, (4 * k + part + 2) % n, step * 1.9f, true, .3f);
                },
                2048);
    }
}

// The two ends of the copy stay at the copy machines. There, the old DNA divides into two.
void CellCrowd::forks() {
    int n = int(nodes()), side = 0;
    while (side < n / 2 && has[side]) ++side;
    if (!side || has[n / 2]) return; // no copy, or the copy is complete
    for (int i : {side - 1, n - side})
        if (has[i]) dna[1][i] += (dna[0][i] - dna[1][i]) * .4f;
}

// The copy starts at node 0 (the gene dnaA is there) and grows in both directions.
void CellCrowd::copyTo(double part) {
    int n = int(nodes()), side = int(std::ceil(part * n / 2));
    if (part <= 0) side = 0;
    dna[1].resize(n);
    has.resize(n, 0);
    for (int i = 0; i < n; ++i) {
        bool now = side && (i < side || n - i <= side || part >= 1);
        if (now && !has[i]) dna[1][i] = dna[0][i] + vec3(rng.direction()) * 2.6f;
        has[i] = now;
    }
}

// ---- start and changes
void CellCrowd::create(const CellMoment &m, uint64_t seed) {
    rng = {hash64(seed * 31 + 7)};
    body.clear();
    has.clear();
    dna[0].clear();
    dna[1].clear();
    clock = watch = moved = 0;
    marked.clear();
    shape.make(m.volume, m.area);
    vec3 edge(float(shape.ball) + 12, float(shape.ball + shape.half) + 12, float(shape.ball) + 12);
    big.build({}, 26, -edge, edge);
    double grow = m.protein / CellLife::protein0;
    // The ribosomes are the largest bodies. They need their places first. Test each new one against all
    // others.
    std::vector<vec4> have;
    for (int i = 0; i < int(m.ribosomes + .5); ++i) {
        Body b;
        place(b, 0);
        have.push_back(vec4(b.pos, b.radius));
        big.build(have, 26, -edge, edge);
        body.push_back(b);
    }
    const int n = 543379 / 10;
    vec3 home(rng.direction());
    walk(dna[0], home * 30.f, home * 30.f, n, m.copied > 0 ? 0 : -1);
    copyTo(m.copied);
    if (m.copied > 0) { // the copy has its own path from one copy machine to the other one
        std::vector<int> order;
        int side = int(std::ceil(m.copied * n / 2));
        for (int i = std::max(n - side, side); i < n; ++i) order.push_back(i);
        for (int i = 0; i < std::min(side, n); ++i) order.push_back(i);
        std::vector<vec3> path;
        bool ring = m.copied >= 1;
        vec3 a = ring ? -home * 30.f : dna[0][order.front()], b = ring ? a : dna[0][order.back()];
        walk(path, a, b, int(order.size()), 1);
        for (size_t i = 0; i < order.size(); ++i) dna[1][order[i]] = path[i];
    }
    for (size_t kind = 1; kind < parts().size(); ++kind)
        for (int i = 0; i < int(parts()[kind].count * grow + .5); ++i) {
            Body b;
            place(b, uint16_t(kind));
            body.push_back(b);
        }
    for (int i = 0; i < 24; ++i) step(1, false); // push overlapping bodies away from each other
    clock = 0;
}

void CellCrowd::follow(const CellMoment &m) {
    double oldBall = shape.ball, oldHalf = shape.half;
    shape.make(m.volume, m.area);
    // All positions follow the shape: each half of the cell moves and grows with its own sphere.
    float f = float(shape.ball / oldBall);
    auto map = [&](vec3 &p) {
        float s = p.y < 0 ? -1.f : 1.f;
        vec3 c(0, s * float(oldHalf), 0);
        p = vec3(0, s * float(shape.half), 0) + (p - c) * f;
        if (p.y * s < 0) p.y = 0;
    };
    for (auto &b : body)
        if (!parts()[b.kind].membrane) map(b.pos);
    // The DNA has a different rule while the neck forms: each copy goes to its own half. At first, a copy can
    // use the complete cell. At the end, it can use only one half. The map changes its space slowly from the
    // first to the last.
    bool two = !dna[1].empty();
    double oldFree = room(oldBall, oldHalf), newFree = room(shape.ball, shape.half);
    for (int copy = 0; copy < (two ? 2 : 1); ++copy)
        parallelFor(
            int(dna[copy].size()),
            [&](int a, int e) {
                for (int i = a; i < e; ++i) {
                    vec3 &p = dna[copy][i];
                    if (!two) {
                        map(p);
                        continue;
                    }
                    double s = copy ? 1 : -1, q = std::clamp(p.y * s, -oldFree, oldBall + oldHalf);
                    double y = -newFree + (q + oldFree) * (shape.ball + shape.half + newFree) /
                                              (oldBall + oldHalf + oldFree);
                    float wide = float(
                        std::clamp(width(shape.ball, shape.half, y) / width(oldBall, oldHalf, q), .5, 1.2));
                    p = vec3(p.x * wide, float(s * y), p.z * wide);
                }
            },
            4096);
    copyTo(m.copied);
    // New molecules, or fewer molecules when the time goes back.
    std::vector<int> have(parts().size(), 0);
    for (auto &b : body) ++have[b.kind];
    double grow = m.protein / CellLife::protein0;
    for (size_t kind = 0; kind < parts().size(); ++kind) {
        int want = int((kind ? parts()[kind].count * grow : m.ribosomes) + .5);
        for (; have[kind] < want; ++have[kind]) {
            Body b;
            place(b, uint16_t(kind));
            body.push_back(b);
        }
        for (size_t i = body.size(); i-- > 0 && have[kind] > want;)
            if (body[i].kind == kind) {
                body[i] = body.back();
                body.pop_back();
                --have[kind];
            }
    }
}

void CellCrowd::divide(bool keepSecond) {
    float s = keepSecond ? 1.f : -1.f;
    vec3 c(0, s * float(shape.half), 0);
    std::vector<Body> mine;
    for (auto b : body)
        if ((b.pos.y >= 0) == keepSecond) {
            b.pos -= c;
            if (parts()[b.kind].membrane) { // the surface of the daughter is a complete sphere
                vec3 d = glm::normalize(b.pos);
                b.u = float(std::acos(std::clamp(d.y, -1.f, 1.f)) / k::pi);
                b.angle = std::atan2(d.z, d.x);
            }
            mine.push_back(b);
        }
    body.swap(mine);
    if (keepSecond && !dna[1].empty()) dna[0] = dna[1];
    for (auto &p : dna[0]) p -= c;
    dna[1].clear();
    has.clear();
}

// Moves all molecules. "heat" false: only the overlaps disappear.
void CellCrowd::step(double ns, bool heat) {
    size_t n = body.size(), m = dna[0].size(), c = dna[1].empty() ? 0 : m;
    vec3 edge(float(shape.ball) + 12, float(shape.ball + shape.half) + 12, float(shape.ball) + 12);
    points.resize(n + m + c);
    std::vector<vec4> large;
    for (size_t i = 0; i < n; ++i) {
        points[i] = vec4(centre(body[i]), body[i].kind ? body[i].radius : 0);
        if (!body[i].kind) large.push_back(vec4(body[i].pos, body[i].radius));
    }
    for (size_t i = 0; i < m; ++i) points[n + i] = vec4(dna[0][i], 1.2f);
    for (size_t i = 0; i < c; ++i) points[n + m + i] = has[i] ? vec4(dna[1][i], 1.2f) : vec4(0, 0, 0, 0);
    all.build(points, 10.5f, -edge, edge);
    big.build(large, 26, -edge, edge);
    shift.assign(n + m + c, vec3(0));
    ++steps;
    parallelFor(
        int(n + m + c),
        [&](int a, int e) {
            for (int i = a; i < e; ++i) {
                vec3 p(points[i]), push(0);
                bool thread = i >= int(n), ribosome = !thread && !body[i].kind;
                float r = ribosome ? 11.3f : points[i].w;
                if (r == 0) continue;
                // Ribosomes push all other molecules away. Two ribosomes share the way.
                big.near(p, [&](const vec4 &q, uint32_t) {
                    vec3 d = p - vec3(q);
                    float l2 = glm::dot(d, d), s = r + q.w;
                    if (l2 >= s * s || l2 < 1e-6f) return;
                    float l = std::sqrt(l2);
                    push += d * ((s - l) / l * (ribosome ? .5f : 1.f));
                });
                if (!ribosome)
                    all.near(p, [&](const vec4 &q, uint32_t j) {
                        if (q.w == 0) return;
                        vec3 d = p - vec3(q);
                        float l2 = glm::dot(d, d), s = r + q.w;
                        if (l2 >= s * s || l2 < 1e-6f) return;
                        bool other = int(j) >= int(n);
                        if (thread && !other) return; // the thread does not move for a small protein
                        if (thread && std::abs(int(j) - i) < 3) return;
                        float l = std::sqrt(l2),
                              w = other ? .5f : q.w * q.w * q.w / (r * r * r + q.w * q.w * q.w);
                        if (other && !thread) w = .8f;
                        push += d * ((s - l) / l * w);
                    });
                float l = glm::length(push);
                if (l > 3)
                    push *= 3 / l; // a large push in one step would throw the body through its neighbours
                shift[i] = push * .7f;
            }
        },
        512);
    parallelFor(
        int(n + m + c),
        [&](int a, int e) {
            for (int i = a; i < e; ++i) {
                Rng g{hash64(steps * 0x9E3779B1ull + i)};
                if (i >= int(n)) {
                    int copy = i >= int(n + m), k = i - int(n) - (copy ? int(m) : 0);
                    if (copy && !has[k]) continue;
                    vec3 &p = dna[copy][k];
                    float s = heat ? float(std::sqrt(2 * diffusion(3) * ns)) * .5f : 0;
                    p += shift[i] + vec3(float(g.normal()), float(g.normal()), float(g.normal())) * s;
                    walls(p, 1.5f, c ? copy : -1);
                    continue;
                }
                Body &b = body[i];
                float s = heat ? float(std::sqrt(2 * diffusion(b.radius) * ns)) : 0;
                // Turn of the body: D = k T / (8 pi viscosity r^3) = 3 / (4 r^2) of the diffusion of the
                // place.
                float w = s * .866f / b.radius;
                if (parts()[b.kind].membrane) {
                    // The membrane is as thick as oil: about 30 times slower. The body slides only along the
                    // surface.
                    s *= .18f;
                    float r = std::max(1.f, float(shape.fatRadius(b.u))),
                          way = float(shape.ball + shape.half) * float(k::pi);
                    vec3 n_ = b.turn * vec3(0, 0, 1),
                         round = glm::normalize(vec3(-std::sin(b.angle), 0, std::cos(b.angle))),
                         along = glm::cross(round, n_); // from the first pole to the second one
                    if (along.y > 0) along = -along;
                    b.angle += (glm::dot(shift[i], round) + s * float(g.normal())) / r;
                    b.u = std::clamp(b.u + (glm::dot(shift[i], along) + s * float(g.normal())) / way, .001f,
                                     .999f);
                    b.spin += w * .18f * float(g.normal());
                    surface(b);
                    continue;
                }
                b.pos += shift[i] + vec3(float(g.normal()), float(g.normal()), float(g.normal())) * s;
                walls(b.pos, b.radius, -1);
                if (heat)
                    b.turn = glm::normalize(
                        glm::quat(1,
                                  w * .5f * vec3(float(g.normal()), float(g.normal()), float(g.normal()))) *
                        b.turn);
            }
        },
        512);
    chain(0);
    if (c) chain(1), forks();
    if (!heat) return;
    clock += ns / 1000;
    // Measure the diffusion of the small proteins: the mean square way in 100 ns is 6 D t.
    size_t sample = std::min<size_t>(n, body.size());
    if (marked.size() != sample || watch >= 100) {
        double sum = 0;
        int count = 0;
        if (marked.size() == sample && watch > 0)
            for (size_t i = 0; i < sample; ++i)
                if (parts()[body[i].kind].group == 2 && body[i].radius < 3) {
                    vec3 d = body[i].pos - marked[i];
                    sum += glm::dot(d, d);
                    ++count;
                }
        if (count)
            speed = sum / count / (6 * watch) * 1000, free = diffusion(2.6) * 1000; // nm^2/ns to um^2/s
        marked.resize(sample);
        for (size_t i = 0; i < sample; ++i) marked[i] = body[i].pos;
        watch = 0;
        double v = nodes() * k::pi * 10 * dnaRise * (c ? 2 : 1);
        for (auto &b : body)
            if (!parts()[b.kind].membrane) v += biomolecule(parts()[b.kind].molecule).atoms.size() * .0172;
        crowding = v / (4 / 3. * k::pi * std::pow(shape.ball - 2.5, 3) *
                        (shape.half > 0 ? 1 + shape.half / shape.ball : 1));
    }
    watch += ns;
}
} // namespace qc
