#include "folding.h"
#include "../core/constants.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace qc {
using glm::ivec2;
using glm::vec2;

// ---------------------------------------------------------------- folding
const std::vector<FoldProtein> &foldProteins() {
    static const std::vector<FoldProtein> p{
        {"protein_g", "Protein G",
         "56 amino acids. One helix lies on a sheet of four strands. Bacteria use it to hold "
         "antibodies.",
         87, .98},
        {"ubiquitin", "Ubiquitin",
         "76 amino acids. All animals, plants and fungi have it. It marks proteins that the "
         "cell must break down.",
         95, 1.02},
        {"myoglobin", "Myoglobin",
         "151 amino acids in eight helices. It stores oxygen in muscles. It was the first "
         "protein with a known structure (Kendrew 1958).",
         80, .905},
        {"gfp", "Green fluorescent protein",
         "225 amino acids. Eleven strands make a barrel. When it is folded, it "
         "makes green light.",
         78, 1.02}};
    return p;
}

double Folding::heat() const { return info->model * (celsius + 273.15) / (info->melt + 273.15); }

// The axes at ball i: x follows the chain, y points to the outer side of the bend.
glm::mat3 Folding::frame(const std::vector<vec3> &x, int i, int n) const {
    i = std::clamp(i, 1, std::max(1, n - 2));
    if (n < 3) return glm::mat3(1);
    const vec3 a = x[i] - x[i - 1], b = x[i + 1] - x[i];
    vec3 t = a + b, s = a - b;
    float lt = glm::length(t), l = 0;
    t = lt > 1e-6f ? t / lt : vec3(1, 0, 0);
    s -= t * glm::dot(s, t);
    l = glm::length(s);
    // A straight piece has no outer side. Take any direction that is not parallel to the chain.
    s = l > 1e-5f ? s / l
                  : glm::normalize(glm::cross(t, std::abs(t.x) < .8f ? vec3(1, 0, 0) : vec3(0, 1, 0)));
    return glm::mat3(t, s, glm::cross(t, s));
}

void Folding::make(int protein) {
    info = &foldProteins()[protein];
    mol = &biomolecule(info->molecule);
    home.clear();
    residue.clear();
    contacts.clear();
    const auto &chain = mol->chains[0];
    std::vector<vec3> oxygen; // the O atom of each link shows the plane of the chain
    for (uint32_t i = chain.first; i < chain.first + chain.count; ++i) {
        auto &r = mol->residues[i];
        for (int k = 0; k < r.count; ++k)
            if (mol->atoms[r.first + k].role == 1) {
                home.push_back(mol->atoms[r.first + k].pos);
                residue.push_back(int(i));
                break;
            }
    }
    const int n = size();
    // Two amino acids touch if two of their atoms are nearer than 0.45 nm. Neighbours in the chain do not
    // count: the angles already hold them.
    touch.assign(size_t(n) * n, 0);
    for (int i = 0; i < n; ++i)
        for (int j = i; j < n; ++j) {
            bool near_ = j - i <= 3;
            if (!near_ && glm::distance(home[i], home[j]) < 2.2f) {
                auto &a = mol->residues[residue[i]], &b = mol->residues[residue[j]];
                for (int p = 0; p < a.count && !near_; ++p)
                    for (int q = 0; q < b.count && !near_; ++q) {
                        const vec3 d = mol->atoms[a.first + p].pos - mol->atoms[b.first + q].pos;
                        near_ = glm::dot(d, d) < .45f * .45f;
                    }
                if (near_) {
                    const vec3 d = home[i] - home[j];
                    contacts.push_back({i, j, glm::dot(d, d)});
                }
            }
            if (near_) touch[size_t(i) * n + j] = touch[size_t(j) * n + i] = 1;
        }
    bond.assign(n, 0);
    bend.assign(n, 0);
    twist.assign(n, vec2(1, 0));
    for (int i = 0; i + 1 < n; ++i) bond[i] = glm::distance(home[i], home[i + 1]);
    for (int i = 0; i + 2 < n; ++i) {
        const vec3 a = glm::normalize(home[i] - home[i + 1]), b = glm::normalize(home[i + 2] - home[i + 1]);
        bend[i] = std::acos(std::clamp(glm::dot(a, b), -1.f, 1.f));
    }
    for (int i = 0; i + 3 < n; ++i) {
        const vec3 ij = home[i] - home[i + 1], kj = home[i + 2] - home[i + 1], kl = home[i + 2] - home[i + 3];
        const vec3 a = glm::cross(ij, kj), b = glm::cross(kj, kl);
        const float l = glm::length(a) * glm::length(b);
        twist[i] = vec2(glm::dot(a, b), glm::length(kj) * glm::dot(ij, b)) / l;
    }
    // The atoms, in the frame of their amino acid. Atoms without a ball (for example the red heme of
    // myoglobin) follow the nearest ball.
    atomIn.resize(mol->atoms.size());
    atomBall.assign(mol->atoms.size(), -1);
    for (int i = 0; i < n; ++i) {
        auto &r = mol->residues[residue[i]];
        for (int k = 0; k < r.count; ++k) atomBall[r.first + k] = i;
    }
    for (auto &r : mol->residues) {
        if (atomBall[r.first] >= 0) continue;
        vec3 mid(0);
        for (int k = 0; k < r.count; ++k) mid += mol->atoms[r.first + k].pos / float(r.count);
        int best = 0;
        for (int i = 1; i < n; ++i)
            if (glm::distance(home[i], mid) < glm::distance(home[best], mid)) best = i;
        for (int k = 0; k < r.count; ++k) atomBall[r.first + k] = best;
    }
    for (size_t i = 0; i < atomIn.size(); ++i)
        atomIn[i] = glm::transpose(frame(home, atomBall[i], n)) * (mol->atoms[i].pos - home[atomBall[i]]);
    sideIn.assign(n, vec3(0, 1, 0));
    for (int i = 0; i < n; ++i) {
        auto &r = mol->residues[residue[i]];
        // The order of the atoms in the data is N, CA, C, O. The direction from C to O is in the plane of the
        // next link.
        if (r.count > 3) {
            const vec3 d = mol->atoms[r.first + 3].pos - mol->atoms[r.first + 2].pos;
            if (glm::length(d) > .05f) sideIn[i] = glm::transpose(frame(home, i, n)) * glm::normalize(d);
        }
    }
    chainGrows = false;
    native();
}

void Folding::native() {
    s = {};
    s.x = home;
    s.v.assign(home.size(), vec3(0));
    s.grown = size();
    pairs.clear();
    listed.clear();
    forces();
}

void Folding::unfold(uint64_t seed) {
    native();
    Rng g{hash64(seed * 77 + 5)};
    const int n = size();
    // Build the chain ball by ball with the correct lengths and angles, but with random turns. A place that
    // is too near to an older ball is not allowed.
    s.x[0] = vec3(0);
    if (n > 1) s.x[1] = vec3(bond[0], 0, 0);
    for (int i = 2; i < n; ++i) {
        vec3 best(0);
        float most = -1;
        const vec3 d = glm::normalize(s.x[i - 1] - s.x[i - 2]);
        for (int k = 0; k < 40; ++k) {
            vec3 side(g.direction());
            side -= d * glm::dot(side, d);
            if (glm::length(side) < .05f) continue;
            const float a = std::clamp(bend[i - 2], 1.75f, 2.5f);
            const vec3 p = s.x[i - 1] + (d * -std::cos(a) + glm::normalize(side) * std::sin(a)) * bond[i - 1];
            float free_ = 9;
            for (int j = 0; j + 2 < i; ++j) free_ = std::min(free_, glm::distance(p, s.x[j]));
            // Stay near the middle, thus the chain does not become too long for the picture.
            const float score = std::min(free_, .75f) - .02f * glm::length(p - s.x[i / 2]);
            if (score > most) most = score, best = p;
        }
        s.x[i] = best;
    }
    vec3 mid(0);
    for (auto &p : s.x) mid += p / float(n);
    const float warm = float(std::sqrt(heat()));
    for (int i = 0; i < n; ++i) {
        s.x[i] -= mid;
        s.v[i] = vec3(float(g.normal()), float(g.normal()), float(g.normal())) * warm;
    }
    s.steps = hash64(seed) >> 20; // a different heat movement for each start
    listed.clear();
    forces();
}

void Folding::grow(uint64_t seed) {
    native();
    chainGrows = true;
    s.grown = 1;
    std::fill(s.x.begin(), s.x.end(), vec3(0));
    s.steps = hash64(seed) >> 20;
    listed.clear();
    forces();
}

// Pairs that are near. The list is valid until a ball has moved 0.15 nm.
void Folding::neighbours() {
    const int n = s.grown, all = size();
    bool old = int(listed.size()) != n;
    for (int i = 0; i < n && !old; ++i) {
        const vec3 d = s.x[i] - listed[i];
        old = glm::dot(d, d) > .15f * .15f;
    }
    if (!old) return;
    pairs.clear();
    for (int i = 0; i < n; ++i)
        for (int j = i + 4; j < n; ++j) {
            const vec3 d = s.x[i] - s.x[j];
            if (glm::dot(d, d) < 1.05f * 1.05f && !touch[size_t(i) * all + j]) pairs.push_back({i, j});
        }
    listed.assign(s.x.begin(), s.x.begin() + n);
}

// The forces of the model. All energies are in units of the energy of one contact.
void Folding::forces() {
    const int n = s.grown;
    force.assign(size(), vec3(0));
    double e = 0;
    auto *x = s.x.data();
    auto *f = force.data();
    for (int i = 0; i + 1 < n; ++i) { // links: E = 100 (r - r0)^2, r in 0.1 nm
        const vec3 d = x[i + 1] - x[i];
        const float r = std::max(glm::length(d), 1e-6f), u = r - bond[i];
        const vec3 q = d * (2 * 1e4f * u / r);
        f[i] += q;
        f[i + 1] -= q;
        e += 1e4 * u * u;
    }
    for (int i = 0; i + 2 < n; ++i) { // angles: E = 20 (a - a0)^2
        const vec3 a = x[i] - x[i + 1], b = x[i + 2] - x[i + 1];
        const float la = std::max(glm::length(a), 1e-6f), lb = std::max(glm::length(b), 1e-6f),
                    // In a straight piece, the force would be infinite. The limit is 8 degrees.
            c = std::clamp(glm::dot(a, b) / (la * lb), -.99f, .99f);
        const float u = std::acos(c) - bend[i], w = 2 * 20 * u / std::sqrt(1 - c * c);
        const vec3 fa = (b / lb - a / la * c) * (w / la), fb = (a / la - b / lb * c) * (w / lb);
        f[i] += fa;
        f[i + 2] += fb;
        f[i + 1] -= fa + fb;
        e += 20 * u * u;
    }
    for (int i = 0; i + 3 < n;
         ++i) { // turns: E = (1 - cos t) + 0.5 (1 - cos 3t), t = difference to the native turn
        const vec3 ij = x[i] - x[i + 1], kj = x[i + 2] - x[i + 1], kl = x[i + 2] - x[i + 3];
        const vec3 a = glm::cross(ij, kj), b = glm::cross(kj, kl);
        const float aa = glm::dot(a, a), bb = glm::dot(b, b), kk = glm::dot(kj, kj);
        if (aa < 1.5e-4f || bb < 1.5e-4f) continue; // a straight piece has no turn
        const float lk = std::sqrt(kk), l = 1 / std::sqrt(aa * bb), c = glm::dot(a, b) * l,
                    si = lk * glm::dot(ij, b) * l;
        const float sd = si * twist[i].x - c * twist[i].y,
                    cd = c * twist[i].x + si * twist[i].y; // sin t, cos t
        const float dv = sd + 1.5f * (3 * sd - 4 * sd * sd * sd);
        e += 1 - cd + .5f * (1 - (4 * cd * cd * cd - 3 * cd));
        const vec3 fi = a * (-dv * lk / aa), fl = b * (dv * lk / bb);
        const vec3 sv = fi * (glm::dot(ij, kj) / kk) - fl * (glm::dot(kl, kj) / kk);
        f[i] += fi;
        f[i + 1] -= fi - sv;
        f[i + 2] -= fl + sv;
        f[i + 3] += fl;
    }
    for (auto &c :
         contacts) { // E = 5 (r0/r)^12 - 6 (r0/r)^10: a well with the depth 1 at the native distance
        if (c.j >= n) continue;
        const vec3 d = x[c.i] - x[c.j];
        const float q = 1 / glm::dot(d, d), t = std::min(c.length2 * q, 4.f), t2 = t * t, t5 = t2 * t2 * t;
        const vec3 p = d * (60 * t5 * (t - 1) * q);
        f[c.i] += p;
        f[c.j] -= p;
        e += t5 * (5 * t - 6);
    }
    neighbours();
    for (auto &p : pairs) { // all other pairs: E = (0.4 nm / r)^12
        const vec3 d = x[p.x] - x[p.y];
        const float r2 = glm::dot(d, d);
        if (r2 > .64f) continue;
        const float q = 1 / r2, t = std::min(.16f * q, 4.f), t3 = t * t * t, t6 = t3 * t3;
        const vec3 g = d * (12 * t6 * q);
        f[p.x] += g;
        f[p.y] -= g;
        e += t6;
    }
    if (chainGrows) {
        // The ribosome holds the end of the chain. It moves the last amino acid to the exit (the origin)
        // until the next one arrives.
        const bool held = n < size();
        if (held) {
            const float phase = std::clamp(float((s.time - (n - 1) * pace) / pace), 0.f, 1.f);
            f[n - 1] -= (x[n - 1] + vec3(.38f * (1 - phase), 0, 0)) * 4000.f;
        }
        for (int i = 0; i < n - int(held); ++i)
            if (x[i].x < 0) f[i].x -= x[i].x * 400; // the ribosome is a wall
    }
    potential = e;
}

// Random numbers with a normal distribution. The table makes them 10 times faster than the logarithm method.
static const std::vector<float> &normalTable() {
    static const std::vector<float> t = [] {
        std::vector<float> v(65536);
        Rng g{4711};
        for (auto &q : v) q = float(g.normal());
        // Correct the mean and the width: the table must not add heat.
        double m = 0, w = 0;
        for (float q : v) m += q / 65536.;
        for (float q : v) w += (q - m) * (q - m) / 65536.;
        for (float &q : v) q = float((q - m) / std::sqrt(w));
        return v;
    }();
    return t;
}

// Moves the chain ("Langevin dynamics"): the forces, the friction of the water, and random pushes of the
// water molecules. The order of the parts of a step (BAOAB, Leimkuhler and Matthews 2013) keeps the
// temperature exact.
void Folding::step(int count) {
    auto &table = normalTable();
    const float h = float(dt), friction = .25f, c1 = std::exp(-friction * h),
                c2 = std::sqrt((1 - c1 * c1) * float(heat()));
    for (int k = 0; k < count; ++k) {
        const int n = s.grown;
        for (int i = 0; i < n; ++i) {
            const uint64_t r = hash64(s.steps * 0x9E3779B97F4A7C15ull + i);
            const vec3 push(table[r & 65535], table[r >> 16 & 65535], table[r >> 32 & 65535]);
            vec3 &v = s.v[i];
            v += force[i] * (h * .5f);
            s.x[i] += v * (h * .5f);
            v = v * c1 + push * c2;
            s.x[i] += v * (h * .5f);
        }
        forces();
        for (int i = 0; i < n; ++i) s.v[i] += force[i] * (h * .5f);
        ++s.steps;
        s.time += dt;
        if (!chainGrows &&
            s.steps % 64 == 0) { // the picture follows the chain: its middle stays at the origin
            vec3 mid(0);
            for (int i = 0; i < n; ++i) mid += s.x[i] / float(n);
            for (int i = 0; i < n; ++i) s.x[i] -= mid, listed[i] -= mid;
        }
        // The ribosome adds the next amino acid.
        if (chainGrows && n < size() && s.time >= n * pace) {
            s.x[n] = s.x[n - 1] - vec3(bond[n - 1], 0, 0);
            s.v[n] = vec3(0);
            ++s.grown;
            forces();
        }
    }
}

double Folding::formed() const {
    int good = 0;
    for (auto &c : contacts) {
        if (c.j >= s.grown) continue;
        const vec3 d = s.x[c.i] - s.x[c.j];
        good += glm::dot(d, d) < 1.44f * c.length2; // 1.2 times the native distance
    }
    return contacts.empty() ? 0 : double(good) / contacts.size();
}

double Folding::spread() const {
    const int n = s.grown;
    vec3 mid(0);
    for (int i = 0; i < n; ++i) mid += s.x[i] / float(n);
    double sum = 0;
    for (int i = 0; i < n; ++i) sum += glm::dot(s.x[i] - mid, s.x[i] - mid);
    return std::sqrt(sum / std::max(1, n));
}

// The best turn of one set of points to a different set (Horn 1987): it is the largest eigenvector of a 4 x 4
// matrix. The method here multiplies a start vector with the matrix many times.
double Folding::distance() const {
    const int n = s.grown;
    if (n < 3) return 0;
    dvec3 a(0), b(0);
    for (int i = 0; i < n; ++i) a += dvec3(s.x[i]) / double(n), b += dvec3(home[i]) / double(n);
    double m[3][3]{}, sum = 0;
    for (int i = 0; i < n; ++i) {
        const dvec3 p = dvec3(s.x[i]) - a, q = dvec3(home[i]) - b;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) m[r][c] += p[r] * q[c];
        sum += glm::dot(p, p) + glm::dot(q, q);
    }
    const double k[4][4] = {
        {m[0][0] + m[1][1] + m[2][2], m[1][2] - m[2][1], m[2][0] - m[0][2], m[0][1] - m[1][0]},
        {m[1][2] - m[2][1], m[0][0] - m[1][1] - m[2][2], m[0][1] + m[1][0], m[2][0] + m[0][2]},
        {m[2][0] - m[0][2], m[0][1] + m[1][0], m[1][1] - m[0][0] - m[2][2], m[1][2] + m[2][1]},
        {m[0][1] - m[1][0], m[2][0] + m[0][2], m[1][2] + m[2][1], m[2][2] - m[0][0] - m[1][1]}};
    double v[4] = {1, .3, .2, .1}, value = 0;
    const double shift = sum; // makes all eigenvalues positive, thus the largest one wins
    for (int it = 0; it < 200; ++it) {
        double w[4]{}, l = 0;
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) w[r] += k[r][c] * v[c];
            w[r] += shift * v[r];
            l += w[r] * w[r];
        }
        l = std::sqrt(l);
        for (int r = 0; r < 4; ++r) v[r] = w[r] / l;
        value = l - shift;
    }
    return std::sqrt(std::max(0., (sum - 2 * value) / n));
}

// Finds helices and strands from the distances of the balls: in a helix the chain rises 0.15 nm for each
// amino acid, in a strand 0.33 nm.
std::vector<Folding::Shape> Folding::shapes() const {
    const int n = s.grown;
    std::vector<Shape> out(size(), Coil);
    auto d = [&](int i, int k) { return glm::distance(s.x[i], s.x[i + k]); };
    // One turn of the chain is not a helix. Thus two pieces of five amino acids, one after the other, must
    // have the correct lengths.
    auto coil = [&](int i) { return std::abs(d(i, 3) - .52f) < .08f && std::abs(d(i, 4) - .62f) < .09f; };
    for (int i = 0; i + 5 < n; ++i)
        if (coil(i) && coil(i + 1))
            for (int k = 0; k <= 5; ++k) out[i + k] = Helix;
    // A strand needs a second strand next to it.
    std::vector<uint8_t> partner(size(), 0);
    for (auto &c : contacts) {
        if (c.j >= n) continue;
        const vec3 q = s.x[c.i] - s.x[c.j];
        if (glm::dot(q, q) < .34f && c.length2 < .34f) partner[c.i] = partner[c.j] = 1;
    }
    for (int i = 0; i + 3 < n; ++i)
        if (d(i, 2) > .58f && d(i, 3) > .88f) {
            bool beside = false;
            for (int k = 0; k <= 3; ++k) beside = beside || partner[i + k];
            for (int k = 0; k <= 3 && beside; ++k)
                if (out[i + k] == Coil) out[i + k] = Strand;
        }
    return out;
}

void Folding::atoms(std::vector<vec3> &out) const {
    out.resize(atomIn.size());
    const int n = s.grown;
    std::vector<glm::mat3> f(n);
    for (int i = 0; i < n; ++i) f[i] = frame(s.x, i, n);
    for (size_t i = 0; i < out.size(); ++i) {
        const int b = atomBall[i];
        out[i] = b < n ? s.x[b] + f[b] * atomIn[i] : vec3(NAN); // this amino acid does not exist yet
    }
}

void Folding::sides(std::vector<vec3> &out) const {
    const int n = s.grown;
    out.resize(n);
    for (int i = 0; i < n; ++i) out[i] = frame(s.x, i, n) * sideIn[i];
}

// ---------------------------------------------------------------- self-assembly
const std::vector<KitInfo> &kits() {
    static const std::vector<KitInfo> k{
        {"haemoglobin", "Haemoglobin",
         "Four proteins join. The result carries oxygen in the blood. Each one holds a "
         "ring with one iron atom.",
         1},
        {"nucleosome", "Nucleosome",
         "Eight proteins (histones) and 147 letter pairs of DNA. The DNA of humans is 2 m "
         "long in each cell. It fits into the cell because it winds around 30 million "
         "of these.",
         1},
        {"atp_synthase", "ATP synthase",
         "A motor with 22 proteins. Protons flow through the ring and turn it. Each "
         "turn makes three ATP molecules.",
         1},
        {"ribosome", "Ribosome",
         "The machine that makes all proteins: three RNA chains, 50 proteins, a message and a "
         "tRNA. It has 142 000 atoms without hydrogen.",
         1},
        {"virus", "Virus shell",
         "60 equal proteins make a closed shell around the RNA: the satellite tobacco mosaic "
         "virus. It is one of the smallest viruses (17 nm).",
         60}};
    return k;
}

void Assembly::make(int number) {
    kit = number;
    const auto &info = kits()[number];
    const Biomolecule &m = biomolecule(info.molecule);
    kinds.clear();
    kindOf.clear();
    home.clear();
    bonds.clear();
    size.clear();
    equal = info.copies > 1;
    // ---- Cut the molecule into parts. The two strands of DNA are one part. Small molecules, for example a
    // heme, belong to the chain that has the nearest atom.
    std::vector<int> partOf(m.chains.size(), -1);
    int parts = 0, dna = -1;
    for (size_t c = 0; c < m.chains.size(); ++c) {
        auto &q = m.chains[c];
        if (q.kind == BioSmall) continue;
        if (equal)
            partOf[c] = 0, parts = 1; // the protein of the virus and its piece of RNA
        else if (q.kind == BioDna)
            partOf[c] = dna >= 0 ? dna : (dna = parts++);
        else
            partOf[c] = parts++;
    }
    auto atomsOf = [&](size_t c) { // first and last atom of a chain
        auto &q = m.chains[c];
        auto &a = m.residues[q.first], &b = m.residues[q.first + q.count - 1];
        return ivec2(int(a.first), int(b.first + b.count));
    };
    for (size_t c = 0; c < m.chains.size(); ++c) {
        if (partOf[c] >= 0) continue;
        const vec3 p = m.atoms[atomsOf(c).x].pos;
        float best = 1e9f;
        for (size_t o = 0; o < m.chains.size(); ++o) {
            if (m.chains[o].kind == BioSmall) continue;
            const ivec2 r = atomsOf(o);
            for (int i = r.x; i < r.y; i += 3) {
                const float d = glm::distance(p, m.atoms[i].pos);
                if (d < best) best = d, partOf[c] = partOf[o];
            }
        }
    }
    kinds.resize(parts);
    std::vector<vec3> mid(parts, vec3(0));
    std::vector<int> count(parts, 0);
    std::vector<std::vector<vec3>> cloud(parts); // some atoms of each part, to find the parts that touch
    for (size_t c = 0; c < m.chains.size(); ++c) {
        const ivec2 r = atomsOf(c);
        for (int i = r.x; i < r.y; ++i) mid[partOf[c]] += m.atoms[i].pos, ++count[partOf[c]];
    }
    for (int p = 0; p < parts; ++p) mid[p] /= float(std::max(1, count[p]));
    for (size_t c = 0; c < m.chains.size(); ++c) {
        const int p = partOf[c];
        auto &k = kinds[p];
        auto &q = m.chains[c];
        if (k.name.empty()) k.name = q.name;
        BioChain mine = q;
        mine.first = uint32_t(k.residues.size());
        k.chains.push_back(mine);
        for (uint32_t i = q.first; i < q.first + q.count; ++i) {
            BioResidue r = m.residues[i];
            const uint32_t from = r.first;
            r.first = uint32_t(k.atoms.size());
            r.chain = uint16_t(k.chains.size() - 1);
            k.residues.push_back(r);
            for (int a = 0; a < r.count; ++a) {
                BioAtom t = m.atoms[from + a];
                cloud[p].push_back(t.pos);
                t.pos -= mid[p];
                k.atoms.push_back(t);
            }
        }
    }
    parallelFor(
        parts,
        [&](int a, int e) {
            for (int i = a; i < e; ++i) kinds[i].prepare();
        },
        1);
    // ---- The complete machine, and the pairs that touch
    auto touching = [](const std::vector<vec3> &a, const std::vector<vec3> &b, const glm::mat3 &turn) {
        int n = 0; // atoms of b that are near an atom of a. A coarse test is sufficient
        for (size_t j = 0; j < b.size(); j += 3) {
            const vec3 q = turn * b[j];
            for (size_t i = 0; i < a.size(); i += 2) {
                const vec3 d = a[i] - q;
                if (glm::dot(d, d) < .55f * .55f) {
                    ++n;
                    break;
                }
            }
        }
        return n * 3;
    };
    // A larger contact area is stronger. The parts of a machine are all different, thus a wrong place is not
    // possible, and the bonds can be strong. The proteins of a virus are equal. Their bonds must be weaker: a
    // protein at a wrong place must be able to leave it again.
    auto strength = [&](int atoms) {
        return equal ? std::clamp(4.f + atoms * .13f, 5.f, 18.f) : std::clamp(18.f + atoms * .2f, 20.f, 40.f);
    };
    if (equal) {
        // The 60 turns of the shell are a table in data/virus.csv.
        std::vector<glm::mat3> turns;
        for (auto &r : readCsv(findPath("data/virus.csv"))) {
            if (r.size() < 9) continue;
            glm::mat3 t;
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) t[j][i] = float(toNumber(r[i * 3 + j])); // GLM stores columns
            turns.push_back(t);
        }
        for (auto &t : turns) {
            home.push_back({t * mid[0], glm::normalize(glm::quat_cast(t))});
            kindOf.push_back(0);
        }
        std::vector<int> n(turns.size(), 0);
        parallelFor(
            int(turns.size()),
            [&](int a, int e) {
                for (int i = std::max(1, a); i < e; ++i)
                    if (glm::distance(turns[i] * mid[0], mid[0]) < 9)
                        n[i] = touching(cloud[0], cloud[0], turns[i]);
            },
            4);
        shell = glm::length(mid[0]);
        outward = mid[0] / shell;
        for (size_t i = 1; i < turns.size(); ++i)
            if (n[i] >= 12)
                bonds.push_back({0, int(i), home[i].pos - mid[0], home[i].turn, strength(n[i]), 0});
        // Some spare proteins. The last hole of the shell closes slowly if there is only one protein left for
        // it.
        Rng g{77};
        for (int i = 0; i < 14; ++i) {
            home.push_back({vec3(g.direction()) * (shell + 6.5f), glm::quat(vec3(g.direction()) * 2.f)});
            kindOf.push_back(0);
        }
        // The same bond, seen from the other partner
        back.clear();
        for (auto &a : bonds) {
            int best = 0;
            for (size_t b = 0; b < bonds.size(); ++b)
                if (std::abs(glm::dot(bonds[b].turn, glm::conjugate(a.turn))) >
                    std::abs(glm::dot(bonds[best].turn, glm::conjugate(a.turn))))
                    best = int(b);
            back.push_back(best);
        }
    } else {
        for (int p = 0; p < parts; ++p) home.push_back({mid[p], glm::quat(1, 0, 0, 0)}), kindOf.push_back(p);
        std::vector<ivec2> pair;
        for (int a = 0; a < parts; ++a)
            for (int b = a + 1; b < parts; ++b)
                if (glm::distance(mid[a], mid[b]) < kinds[a].radius + kinds[b].radius) pair.push_back({a, b});
        std::vector<int> n(pair.size(), 0);
        parallelFor(
            int(pair.size()),
            [&](int a, int e) {
                for (int i = a; i < e; ++i) {
                    auto &x = cloud[pair[i].x], &y = cloud[pair[i].y];
                    n[i] = x.size() > y.size() ? touching(x, y, glm::mat3(1)) : touching(y, x, glm::mat3(1));
                }
            },
            1);
        for (size_t i = 0; i < pair.size(); ++i)
            if (n[i] >= 9)
                bonds.push_back({pair[i].x, pair[i].y, mid[pair[i].y] - mid[pair[i].x], glm::quat(1, 0, 0, 0),
                                 strength(n[i]), 0});
    }
    for (int k : kindOf) size.push_back(std::max(1.f, kinds[k].solid));
    // The drop of water around the machine. A long machine gets a long drop.
    room = vec3(0);
    for (size_t i = 0; i < home.size() && !(equal && i >= 60); ++i)
        room = glm::max(room, glm::abs(home[i].pos) + vec3(size[i] + 2.f));
    room = equal ? vec3(glm::max(room.x, glm::max(room.y, room.z)) * 1.55f) : room * 1.4f + 2.f;
    longest = 0;
    nearest = 1e9f;
    if (!equal) shell = 0;
    for (auto &b : bonds) {
        longest = std::max(longest, glm::length(b.place));
        nearest = std::min(nearest, glm::length(b.place));
    }
    complete();
}

void Assembly::complete() {
    s = {};
    s.part = home;
    coil(1);
}

// The RNA of the virus has 1058 letters. It starts as a random coil in the middle of the drop.
void Assembly::coil(uint64_t seed) {
    s.rna.clear();
    if (!equal) return;
    Rng g{hash64(seed * 91 + 3)};
    vec3 p(0);
    for (int i = 0; i < 264; ++i) {
        vec3 q = p + vec3(g.direction()) * 1.1f;
        while (glm::length(q) > shell - 2.2f) q = p + vec3(g.direction()) * 1.1f - p * .2f;
        s.rna.push_back(p = q);
    }
}

void Assembly::scatter(uint64_t seed) {
    s = {};
    s.part = home;
    Rng g{hash64(seed * 13 + 1)};
    std::vector<int> order(home.size());
    std::iota(order.begin(), order.end(), 0);
    // The largest part stays in the middle. The others need a free place.
    std::sort(order.begin(), order.end(), [&](int a, int b) { return size[a] > size[b]; });
    std::vector<int> done;
    for (int i : order) {
        auto &p = s.part[i];
        if (done.empty() && !equal) {
            p.pos = vec3(0);
            done.push_back(i);
            continue;
        }
        float best = -1e9f;
        vec3 at(0);
        for (int k = 0; k < 60; ++k) {
            const vec3 q = vec3(g.direction()) * float(std::cbrt(g.uniform())) * room;
            float free_ = 1e9f;
            for (int j : done) free_ = std::min(free_, glm::distance(q, s.part[j].pos) - size[i] - size[j]);
            if (free_ > best) best = free_, at = q;
            if (free_ > .5f) break;
        }
        p.pos = at;
        p.turn = glm::normalize(
            glm::quat(float(g.normal()), float(g.normal()), float(g.normal()), float(g.normal())));
        done.push_back(i);
    }
    coil(seed);
    s.steps = hash64(seed) >> 20;
}

// How well part b sits on part a. d: the way that b must go. w: the turn that b must do.
float Assembly::fit(const Part &a, const Part &b, const Bond &k, vec3 &d, vec3 &w) const {
    d = a.pos + a.turn * k.place - b.pos;
    const float reach = equal ? 1.3f : 1.8f, angle = equal ? .75f : 1.f;
    const float r = glm::dot(d, d) / (2 * reach * reach);
    if (r > 6) return 0;
    glm::quat q = a.turn * k.turn * glm::conjugate(b.turn);
    if (q.w < 0) q = -q;
    w = vec3(q.x, q.y, q.z) * 2.f; // for small angles, this is the axis times the angle
    return std::exp(-r - glm::dot(w, w) / (2 * angle * angle));
}

// Brownian motion of the parts: a push of the bonds, a push of parts that overlap, and the heat of the water.
void Assembly::step(int count) {
    const int n = int(s.part.size());
    push.resize(n);
    spin.resize(n);
    const float warm = float((celsius + 273.15) / 310.15), h = float(dt);
    // The parts feel each other over this distance (nm) and this angle (rad).
    const float reach = equal ? 1.3f : 1.8f, angle = equal ? .75f : 1.f;
    for (int it = 0; it < count; ++it) {
        std::fill(push.begin(), push.end(), vec3(0));
        std::fill(spin.begin(), spin.end(), vec3(0));
        for (auto &k : bonds) k.now = equal ? k.now : 0;
        std::vector<uint8_t> joined;
        auto pull = [&](int i, int j, const Bond &k) { // the forces of one bond on the parts i and j
            vec3 d, w;
            const float f = fit(s.part[i], s.part[j], k, d, w), g = float(glue);
            vec3 q(0), t(0);
            if (!equal) {
                // Electric charges steer a part to its place over a longer distance: 4 kT, 6 nm.
                const float l2 = glm::dot(d, d);
                q = d * (4 * g / 36.f * std::exp(-l2 / 72.f));
            }
            if (f > 1e-3f) {
                const float e = k.strength * g * f;
                q += d * (e / (reach * reach));
                t = w * (e / (angle * angle));
            } else if (equal)
                return f;
            push[j] += q;
            push[i] -= q;
            spin[j] += t;
            // The force on part i does not go through its middle, thus it also turns the part.
            spin[i] -= t + glm::cross(s.part[i].turn * k.place, q);
            return f;
        };
        if (equal) {
            // Each type of bond is two times in the list: from a to b and from b to a. Thus one test for each
            // pair is sufficient.
            const int types = int(bonds.size());

            struct Held {
                float fit = 1e-3f;
                int by = -1;
            };

            std::vector<Held> held(size_t(n) * types);
            for (int i = 0; i < n; ++i) {
                // The inner side of the protein has a positive charge, and the RNA has a negative charge.
                // Thus the RNA pulls each protein to a ball around it, with the correct side to the outside.
                const vec3 p = s.part[i].pos, out = s.part[i].turn * outward;
                const float l = std::max(.1f, glm::length(p));
                const vec3 up = p / l, turn = glm::cross(out, up);
                const float d = shell - l, w = std::acos(std::clamp(glm::dot(out, up), -1.f, 1.f));
                const float e = 9 * float(glue) * std::exp(-d * d / 32 - w * w / 4);
                push[i] += up * (e * d / 16);
                spin[i] += turn * (e * .5f);
            }
            for (int i = 0; i < n; ++i)
                for (int j = i + 1; j < n; ++j) {
                    const vec3 r = s.part[j].pos - s.part[i].pos;
                    const float l2 = glm::dot(r, r), most = longest + 4;
                    if (l2 > most * most) continue;
                    const vec3 local = glm::conjugate(s.part[i].turn) * r; // place of j in the frame of i
                    for (int k = 0; k < types; ++k) {
                        const vec3 d = bonds[k].place - local; // a quick test: most bonds are too far away
                        if (glm::dot(d, d) > 14) continue;
                        vec3 w, q;
                        const float f = fit(s.part[i], s.part[j], bonds[k], q, w);
                        // Each side of a protein can hold only one partner: the one that fits best.
                        if (f > held[i * types + k].fit) held[i * types + k] = {f, j};
                        if (f > held[j * types + back[k]].fit) held[j * types + back[k]] = {f, i};
                    }
                    // Two proteins cannot be at the same place.
                    const float least = nearest * .92f;
                    if (l2 < least * least) {
                        const float l = std::max(.05f, std::sqrt(l2));
                        const vec3 q = r / l * (least - l) * 100.f;
                        push[i] -= q;
                        push[j] += q;
                    }
                }
            for (int i = 0; i < n; ++i)
                for (int k = 0; k < types; ++k) {
                    const int j = held[i * types + k].by;
                    if (j > i && held[j * types + back[k]].by == i) pull(i, j, bonds[k]);
                }
        } else {
            joined.assign(size_t(n) * n, 0);
            for (auto &k : bonds) {
                k.now = pull(k.a, k.b, k);
                joined[size_t(k.a) * n + k.b] = 1;
            }
            for (int i = 0; i < n; ++i)
                for (int j = i + 1; j < n; ++j) {
                    if (joined[size_t(i) * n + j]) continue;
                    const vec3 r = s.part[j].pos - s.part[i].pos;
                    const float least = std::min((size[i] + size[j]) * .8f,
                                                 glm::distance(home[i].pos, home[j].pos) * .95f),
                                l2 = glm::dot(r, r);
                    if (l2 >= least * least) continue;
                    const float l = std::max(.05f, std::sqrt(l2));
                    const vec3 q = r / l * (least - l) * 6.f;
                    push[i] -= q;
                    push[j] += q;
                }
        }
        auto &table = normalTable();
        for (int i = 0; i < n; ++i) {
            auto &p = s.part[i];
            const float r = size[i], D = .23f / r; // nm^2 per ns: Stokes and Einstein in water at 37 degrees
            const float Dr = D * .75f / (r * r);
            const uint64_t u = hash64(s.steps * 0x9E3779B97F4A7C15ull + i), v = hash64(u);
            const vec3 a(table[u & 65535], table[u >> 16 & 65535], table[u >> 32 & 65535]),
                b(table[v & 65535], table[v >> 16 & 65535], table[v >> 32 & 65535]);
            const vec3 q = p.pos / room; // the surface of the drop
            const float far_ = glm::length(q);
            if (far_ > 1) push[i] -= p.pos * ((1 - 1 / far_) * 4.f);
            vec3 dx = push[i] * (D * h), dw = spin[i] * (Dr * h);
            const float lx = glm::length(dx), lw = glm::length(dw);
            if (lx > .4f) dx *= .4f / lx;
            if (lw > .25f) dw *= .25f / lw;
            p.pos += dx + a * std::sqrt(2 * D * h * warm);
            dw += b * std::sqrt(2 * Dr * h * warm);
            p.turn = glm::normalize(glm::quat(1, dw * .5f) * p.turn);
        }
        // The thread of RNA: each point stays 1.1 nm from its neighbours and inside of the shell.
        for (int i = 0, m = int(s.rna.size()); i < m; ++i) {
            const uint64_t u = hash64(s.steps * 0xD1B54A32D192ED03ull + i);
            vec3 &p = s.rna[i];
            p += vec3(table[u & 65535], table[u >> 16 & 65535], table[u >> 32 & 65535]) *
                 (.05f * std::sqrt(warm));
            const float l = glm::length(p), most = shell - 2.f;
            if (l > most) p *= most / l;
            if (i) {
                const vec3 d = p - s.rna[i - 1];
                const float q = std::max(.05f, glm::length(d));
                const vec3 c = d / q * ((q - 1.1f) * .45f);
                p -= c;
                s.rna[i - 1] += c;
            }
        }
        // The picture follows the parts: their middle stays at the origin.
        if (!equal) {
            vec3 mid(0);
            for (auto &p : s.part) mid += p.pos / float(n);
            for (auto &p : s.part) p.pos -= mid * .002f;
        }
        ++s.steps;
        s.time += dt;
    }
}

double Assembly::built() const {
    if (bonds.empty()) return 0;
    const int n = int(s.part.size());
    double sum = 0;
    if (equal) {
        for (int i = 0; i < n; ++i)
            for (auto &k : bonds) {
                float best = 0;
                const vec3 want = s.part[i].pos + s.part[i].turn * k.place;
                for (int j = 0; j < n; ++j) {
                    vec3 d, w;
                    if (i != j && glm::distance(want, s.part[j].pos) < 2)
                        best = std::max(best, fit(s.part[i], s.part[j], k, d, w));
                }
                sum += best > .45f;
            }
        return std::min(1., sum / (60. * bonds.size())); // the shell has 60 places
    }
    for (auto &k : bonds) {
        vec3 d, w;
        sum += fit(s.part[k.a], s.part[k.b], k, d, w) > .45f;
    }
    return sum / bonds.size();
}

// The parts that hold together, as groups
std::vector<std::vector<int>> Assembly::group() const {
    const int n = int(s.part.size());
    std::vector<int> root(n);
    std::iota(root.begin(), root.end(), 0);
    std::function<int(int)> top = [&](int i) { return root[i] == i ? i : root[i] = top(root[i]); };
    vec3 d, w;
    if (equal) {
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
                for (auto &k : bonds)
                    if (i != j && glm::distance(s.part[i].pos, s.part[j].pos) < longest + 2 &&
                        fit(s.part[i], s.part[j], k, d, w) > .45f)
                        root[top(i)] = top(j);
    } else
        for (auto &k : bonds)
            if (fit(s.part[k.a], s.part[k.b], k, d, w) > .45f) root[top(k.a)] = top(k.b);
    std::vector<std::vector<int>> g(n);
    for (int i = 0; i < n; ++i) g[top(i)].push_back(i);
    std::erase_if(g, [](auto &q) { return q.empty(); });
    return g;
}

int Assembly::largest() const {
    size_t most = 0;
    for (auto &g : group()) most = std::max(most, g.size());
    return int(most);
}
} // namespace qc
