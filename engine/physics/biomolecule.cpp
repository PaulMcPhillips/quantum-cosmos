#include "biomolecule.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <stdexcept>

namespace qc {
// Van der Waals radii (Bondi 1964). The hydrogen atoms are not in the data. Thus the radii are 6 % larger.
float vdwRadius(int z) {
    switch (z) {
    case 1:
        return .120f;
    case 6:
        return .180f;
    case 7:
        return .164f;
    case 8:
        return .161f;
    case 15:
        return .191f;
    case 16:
        return .191f;
    default:
        return .170f;
    }
}

double atomMass(int z) { // carbon has 1.2 hydrogen atoms on average in a protein, nitrogen 1.3, oxygen 0.4
    switch (z) {
    case 1:
        return 1.008;
    case 6:
        return 12.011 + 1.2;
    case 7:
        return 14.007 + 1.3;
    case 8:
        return 15.999 + .4;
    case 15:
        return 30.974;
    case 16:
        return 32.06 + .5;
    case 25:
        return 54.94;
    case 26:
        return 55.85;
    case 30:
        return 65.4;
    default:
        return 2. * z;
    }
}

const char *aminoName(char c) {
    static const char *n[26] = {
        "Alanine",   "",           "Cysteine",  "Aspartate", "Glutamate", "Phenylalanine", "Glycine",
        "Histidine", "Isoleucine", "",          "Lysine",    "Leucine",   "Methionine",    "Asparagine",
        "",          "Proline",    "Glutamine", "Arginine",  "Serine",    "Threonine",     "",
        "Valine",    "Tryptophan", "",          "Tyrosine",  ""};
    if (c >= 'A' && c <= 'Z') return n[c - 'A'];
    return c == 'a'   ? "Adenine"
           : c == 'c' ? "Cytosine"
           : c == 'g' ? "Guanine"
           : c == 't' ? "Thymine"
           : c == 'u' ? "Uracil"
                      : "";
}

void Biomolecule::prepare() {
    radius = 0;
    mass = 0;
    for (auto &a : atoms) {
        radius = std::max(radius, glm::length(a.pos) + .17f);
        mass += atomMass(a.element) / 1000;
    }
    // One heavy atom with its hydrogen atoms fills 0.0172 nm^3. This is the measured density of proteins,
    // 1.35 g/cm^3.
    const float volume = .0172f;
    solid = std::cbrt(float(atoms.size()) * volume * .238732f); // 3 / (4 pi)

    // Each atom needs the number of its chain.
    std::vector<uint16_t> chainOf(atoms.size());
    for (auto &r : residues)
        for (int k = 0; k < r.count; ++k) chainOf[r.first + k] = r.chain;
    beads[0].clear();
    for (size_t i = 0; i < atoms.size(); ++i) {
        auto &a = atoms[i];
        beads[0].push_back({a.pos, vdwRadius(a.element), a.element, uint8_t(chainOf[i]),
                            uint8_t(chains[chainOf[i]].kind), uint8_t(hash64(i / 9) & 255)});
    }
    // Higher levels: all atoms in one small cube become one ball at their middle, with the same volume. The
    // cubes have their middle at the middle of the molecule. Thus a small protein becomes exactly one ball.
    vec3 mid(0);
    for (auto &a : atoms) mid += a.pos;
    mid /= float(std::max<size_t>(1, atoms.size()));
    for (int l = 1; l < levels; ++l) {
        struct Sum {
            vec3 pos{0};
            int n = 0;
            std::map<int, int> chain;
        };

        std::map<std::array<int, 3>, Sum> cube;
        for (size_t i = 0; i < atoms.size(); ++i) {
            vec3 q = glm::floor((atoms[i].pos - mid) / bioCube[l] + .5f);
            auto &s = cube[{int(q.x), int(q.y), int(q.z)}];
            s.pos += atoms[i].pos;
            ++s.n;
            ++s.chain[chainOf[i]];
        }
        beads[l].clear();
        // Cubes at the surface can have only a few atoms. Such a ball is small, and it adds nothing to the
        // picture. The atoms of these cubes go to the nearest ball that is large enough.
        std::vector<Sum> full, small;
        float typical = std::pow(bioCube[l], 3.f) / volume * .55f; // atoms in a cube that is filled normally
        for (auto &[k, s] : cube) (s.n >= typical * .22f ? full : small).push_back(s);
        if (full.empty()) {
            Sum all;
            for (auto &s : small) {
                all.pos += s.pos;
                all.n += s.n;
                for (auto &[c, n] : s.chain) all.chain[c] += n;
            }
            if (all.n) full.push_back(all);
            small.clear();
        }
        for (auto &s : small) {
            Sum *best = nullptr;
            float d = 1e9f;
            for (auto &f : full) {
                float e = glm::distance(f.pos / float(f.n), s.pos / float(s.n));
                if (e < d) d = e, best = &f;
            }
            best->pos += s.pos;
            best->n += s.n;
        }
        for (auto &s : full) {
            int chain = std::max_element(s.chain.begin(), s.chain.end(), [](auto &a, auto &b) {
                            return a.second < b.second;
                        })->first;
            // 1.16: balls leave gaps between them. Slightly larger balls close the gaps.
            beads[l].push_back({s.pos / float(s.n), 1.16f * std::cbrt(s.n * volume * .238732f), 0,
                                uint8_t(chain), uint8_t(chains[chain].kind),
                                uint8_t(hash64(beads[l].size() * 31 + l) & 255)});
        }
    }
}

// Reads the complete file one time.
static std::map<std::string, Biomolecule> load() {
    std::map<std::string, Biomolecule> all;
    std::ifstream f(findPath("data/molecules.bin"), std::ios::binary);
    std::vector<char> d((std::istreambuf_iterator<char>(f)), {});
    if (d.size() < 8 || std::memcmp(d.data(), "QCM1", 4))
        throw std::runtime_error("data/molecules.bin is missing (run tools/fetch_data.py molecules)");
    size_t at = 4;
    auto take = [&](void *to, size_t n) {
        if (at + n > d.size()) throw std::runtime_error("data/molecules.bin is not complete");
        std::memcpy(to, d.data() + at, n);
        at += n;
    };
    uint32_t count;
    take(&count, 4);
    std::vector<Biomolecule *> list;
    for (uint32_t m = 0; m < count; ++m) {
        char name[20], chain[48];
        uint32_t n[3];
        take(name, 20);
        take(n, 12);
        name[19] = 0;
        Biomolecule &b = all[name];
        list.push_back(&b);
        b.name = name;
        for (uint32_t i = 0; i < n[0]; ++i) {
            take(chain, 48);
            int kind = chain[47];
            chain[47] = 0;
            b.chains.push_back({chain, kind, 0, 0});
        }
        uint32_t first = 0;
        for (uint32_t i = 0; i < n[1]; ++i) {
            uint8_t r[4];
            take(r, 4);
            uint16_t c = uint16_t(r[0] | r[1] << 8);
            if (c >= n[0]) throw std::runtime_error("data/molecules.bin has a wrong chain number");
            if (!b.chains[c].count++) b.chains[c].first = i;
            b.residues.push_back({first, c, r[3], char(r[2])});
            first += r[3];
        }
        if (first != n[2]) throw std::runtime_error("data/molecules.bin has a wrong number of atoms");
        for (uint32_t i = 0; i < n[2]; ++i) {
            int16_t p[3];
            uint8_t e[2];
            take(p, 6);
            take(e, 2);
            b.atoms.push_back({vec3(p[0], p[1], p[2]) * .001f, e[0], e[1]});
        }
    }
    // The levels of detail need the most time. The molecules do not depend on each other.
    parallelFor(
        int(list.size()),
        [&](int a, int e) {
            for (int i = a; i < e; ++i) list[i]->prepare();
        },
        1);
    return all;
}

const Biomolecule &biomolecule(const std::string &name) {
    static const auto all = load();
    auto it = all.find(name);
    if (it == all.end()) throw std::runtime_error("unknown molecule: " + name);
    return it->second;
}

Biomolecule dnaPiece(const std::vector<int> &letters) {
    static const char *pair[4] = {"pair_at", "pair_cg", "pair_gc", "pair_ta"};
    Biomolecule m;
    m.name = "dna";
    m.chains = {{"First strand", BioDna, 0, 0}, {"Second strand", BioDna, 0, 0}};
    for (size_t i = 0; i < letters.size(); ++i) {
        const Biomolecule &p = biomolecule(pair[letters[i]]);
        float a = dnaTwist * i, c = std::cos(a), s = std::sin(a);
        for (auto &r : p.residues) {
            m.residues.push_back({uint32_t(m.atoms.size()), r.chain, r.count, r.letter});
            for (int k = 0; k < r.count; ++k) {
                BioAtom q = p.atoms[r.first + k];
                q.pos = {q.pos.x * c - q.pos.y * s, q.pos.x * s + q.pos.y * c, q.pos.z + dnaRise * i};
                m.atoms.push_back(q);
            }
        }
    }
    m.prepare();
    return m;
}

const Gene *Genome::at(int place) const {
    for (auto &g : genes)
        if (place >= g.first && place <= g.last) return &g;
    return nullptr;
}

const Genome &smallestGenome() {
    static const Genome all = [] {
        Genome g;
        std::ifstream f(findPath("data/genome.bin"), std::ios::binary);
        std::vector<char> d((std::istreambuf_iterator<char>(f)), {});
        uint32_t n = 0;
        if (d.size() > 4) std::memcpy(&n, d.data(), 4);
        if (!n || d.size() < 4 + (size_t(n) + 3) / 4)
            throw std::runtime_error("data/genome.bin is missing (run tools/fetch_data.py molecules)");
        g.letter.resize(n);
        for (uint32_t i = 0; i < n; ++i) g.letter[i] = uint8_t(d[4 + (i >> 2)]) >> (2 * (i & 3)) & 3;
        for (auto &r : readCsv(findPath("data/genes.csv")))
            if (r.size() >= 6)
                g.genes.push_back({int(toNumber(r[0])), int(toNumber(r[1])), r[2] == "+", r[3], r[4], r[5]});
        return g;
    }();
    return all;
}
} // namespace qc
