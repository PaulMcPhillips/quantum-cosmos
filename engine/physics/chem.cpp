#include "chem.h"
#include "../core/constants.h"
#include <algorithm>
#include <cmath>
#include <mutex>

namespace qc {
// Unit factors. accel changes eV/(A amu) into A/fs^2. kJ and kcal change kJ/mol and kcal/mol into eV.
// coulomb is e^2 / (4 pi eps0) in eV A.
static constexpr double accel = 0.00964853322, kJ = 0.0103642697, kcal = 0.0433641,
                        coulomb = 14.3996454; // eV/(A amu) to A/fs^2; to eV; eV A

// Returns the usual number of bonds (valence) of the element with atomic number z.
// Noble gases and elements that are not in this list return 0, thus they do not react.
int Chem::valence(int z) {
    switch (z) {
    case 1:
    case 9:
    case 17:
    case 35:
    case 53:
    case 3:
    case 11:
    case 19:
        return 1;
    case 8:
    case 12:
    case 20:
    case 30:
        return 2;
    case 5:
    case 7:
    case 13:
        return 3;
    case 6:
    case 14:
    case 32:
        return 4;
    case 15:
        return 5;
    case 16:
        return 6;
    case 26:
        return 3;
    case 29:
    case 28:
    case 27:
        return 2;
    default:
        return 0;
    }
}

// One entry of the bond table: energy e (kJ/mol) and length r (angstrom).
struct BondData {
    double e, r;
};

// Mean bond energies (kJ/mol) and lengths (angstrom). Key = smaller z * 1000 + larger z * 10 + order.
static const std::map<int, BondData> bondTable = {
    {1011, {436, .74}},  {1061, {413, 1.09}},  {1071, {391, 1.01}},  {1081, {463, .96}},
    {1091, {567, .92}},  {1141, {318, 1.48}},  {1151, {322, 1.44}},  {1161, {363, 1.34}},
    {1171, {431, 1.27}}, {6061, {347, 1.54}},  {6062, {614, 1.34}},  {6063, {839, 1.20}},
    {6071, {305, 1.47}}, {6072, {615, 1.29}},  {6073, {891, 1.16}},  {6081, {358, 1.43}},
    {6082, {770, 1.20}}, {6083, {1072, 1.13}}, {6091, {453, 1.35}},  {6141, {301, 1.85}},
    {6161, {259, 1.82}}, {6162, {573, 1.60}},  {6171, {339, 1.77}},  {7071, {160, 1.45}},
    {7072, {418, 1.25}}, {7073, {945, 1.10}},  {7081, {201, 1.40}},  {7082, {607, 1.21}},
    {8081, {146, 1.48}}, {8082, {498, 1.21}},  {8141, {452, 1.63}},  {8142, {640, 1.51}},
    {8151, {335, 1.63}}, {8152, {544, 1.50}},  {8161, {265, 1.57}},  {8162, {523, 1.43}},
    {9091, {159, 1.42}}, {14141, {226, 2.35}}, {16161, {266, 2.05}}, {17171, {243, 1.99}}};

// X-X bond energy of element z, for the estimate in bondEnergy. Other elements give 150 kJ/mol.
static double single(const AtomData &d, int z) { // energy of an X-X single bond (kJ/mol)
    static const std::map<int, double> e{{1, 436},  {6, 347}, {7, 160},  {8, 146},  {9, 159},
                                         {11, 73},  {12, 85}, {14, 226}, {15, 201}, {16, 266},
                                         {17, 243}, {19, 49}, {20, 105}, {26, 118}};
    auto i = e.find(z);
    return i == e.end() ? 150 : i->second;
}

// Covalent radius of element z in angstrom, for the estimate in bondLength. Other elements give 1.3.
static double covalent(int z) {
    static const std::map<int, double> r{
        {1, .37},   {5, .82},   {6, .77},   {7, .73},   {8, .73},  {9, .71},   {11, 1.54}, {12, 1.36},
        {13, 1.18}, {14, 1.11}, {15, 1.06}, {16, 1.02}, {17, .99}, {19, 1.96}, {20, 1.74}, {26, 1.25}};
    auto i = r.find(z);
    return i == r.end() ? 1.3 : i->second;
}

// Finds the measured bond of elements a and b with order o. Returns nullptr if the table has no entry.
// It sorts a and b first, because the table stores each pair only once.
static const BondData *lookup(int a, int b, int o) {
    if (a > b) std::swap(a, b);
    auto i = bondTable.find(a * 1000 + b * 10 + o);
    return i == bondTable.end() ? nullptr : &i->second;
}

// Energy that is necessary to break the bond, in eV. It uses the measured value if there is one.
// If not, it estimates the value: Pauling electronegativity equation and a factor for the bond order.
double Chem::bondEnergy(const AtomData &d, int a, int b, int o) {
    if (auto *t = lookup(a, b, o)) return t->e * kJ;
    // A double or triple bond with no entry: multiply the single bond (1.7 or 2.3 times).
    if (o > 1)
        if (auto *t = lookup(a, b, 1)) return t->e * kJ * (o == 2 ? 1.7 : 2.3);
    double x = d.elements[a - 1].chi - d.elements[b - 1].chi; // Pauling: polar bonds are stronger
    return ((single(d, a) + single(d, b)) / 2 + 96.5 * x * x) * kJ * (o == 1 ? 1 : o == 2 ? 1.7 : 2.3);
}

// Distance between the nuclei at the energy minimum, in angstrom. It uses the table if possible.
// If not: sum of covalent radii minus a polarity term. Higher bond orders make the bond shorter.
double Chem::bondLength(const AtomData &d, int a, int b, int o) {
    if (auto *t = lookup(a, b, o)) return t->r;
    double x = std::abs(d.elements[a - 1].chi - d.elements[b - 1].chi);
    return (covalent(a) + covalent(b) - 0.09 * x) * (o == 1   ? 1
                                                     : o == 2 ? 0.87
                                                              : 0.78); // Schomaker-Stevenson
}

// Lennard-Jones parameters of one atom for the non-bonded interaction.
struct Lj {
    double r, e;
}; // distance of the minimum (angstrom), depth (kcal/mol): Rappe et al., UFF, 1992

// Returns the UFF (Universal Force Field) parameters of element z. The ions Na+ and Cl- use other values.
// Elements that are not in the table get a general value.
static Lj uff(int z, int charge) {
    if (z == 11 && charge > 0) return {2.738, .0874};
    if (z == 17 && charge < 0) return {5.026, .0356}; // ions: Joung & Cheatham 2008
    static const std::map<int, Lj> t{
        {1, {2.886, .044}},  {2, {2.362, .056}},  {5, {4.083, .18}},   {6, {3.851, .105}},
        {7, {3.66, .069}},   {8, {3.5, .10}},     {9, {3.364, .05}},   {10, {3.243, .042}},
        {11, {2.983, .03}},  {12, {3.021, .111}}, {13, {4.499, .505}}, {14, {4.295, .402}},
        {15, {4.147, .305}}, {16, {4.035, .274}}, {17, {3.947, .227}}, {18, {3.868, .185}},
        {19, {3.812, .035}}, {20, {3.399, .238}}, {26, {2.912, .013}}, {29, {3.495, .005}}};
    auto i = t.find(z);
    return i == t.end() ? Lj{3.4, .1} : i->second;
}

// Removes all atoms, bonds and counters. b is the side of the new periodic cube in angstrom.
void Chem::clear(double b) {
    s = {};
    box = b;
    q.clear();
    log.clear();
    bondBase = 0;
    formed = broken = 0;
    dirty = listDirty = true;
}

// Adds one free atom or ion and returns its index. The atom goes into the periodic cube.
// Its velocity is random, from the Maxwell-Boltzmann distribution at the set temperature.
int Chem::add(int z, dvec3 r, int charge) {
    s.z.push_back(z);
    s.charge.push_back(charge);
    // Wrap the position into the range -box/2 to box/2.
    s.r.push_back(r - box * glm::floor(r / box + 0.5));
    // The seed depends on the atom index and the step, thus each run gives the same velocity.
    Rng g{hash64(s.z.size() * 7919 + s.stepCount)};
    // Standard deviation of each velocity component: sqrt(kB T / m), in A/fs.
    double sd =
        std::sqrt(k::kB_eV * temperature / data->elements[z - 1].weight * accel); // Maxwell-Boltzmann speed
    s.v.push_back(sd * dvec3(g.normal(), g.normal(), g.normal()));
    dirty = listDirty = true;
    return int(s.z.size()) - 1;
}

// Call this after a change of the bonds. The next step then builds the bond lists again.
void Chem::topologyChanged() { dirty = true; }

// Number of bonds that atom i can still make. Ions give 0.
// An atom with free valence is a radical in this model.
int Chem::freeValence(int i) const {
    if (s.charge[i]) return 0;
    int used = 0, tripleCO = 0;
    // Add the orders of all bonds of the atom.
    for (int b : adj[i]) {
        used += s.bonds[b].order;
        if (s.bonds[b].order == 3) tripleCO = 1;
    }
    if (s.z[i] == 8 && tripleCO) return 0; // carbon monoxide has a triple bond
    int v = valence(s.z[i]);
    if (s.z[i] == 16 && used <= 2) {
        v = 2;
        for (int b : adj[i])
            if (s.z[s.bonds[b].a + s.bonds[b].b - i] == 8) v = 6;
    } // S has 2 bonds, but up to 6 with oxygen
    // P uses 3 bonds first. With 3 or more bonds, it can have 5.
    if (s.z[i] == 15 && used < 3) v = 3;
    return std::max(0, v - used);
}

// Builds the lists that depend on the bonds: neighbours, charges, Morse terms and angles.
void Chem::neighbours() {
    int n = int(s.z.size());
    // Part 1: build the bond data again. It is necessary only after a change of the bonds.
    if (dirty) {
        dirty = false;
        // adj[i] holds the indices of the bonds of atom i.
        adj.assign(n, {});
        for (int b = 0; b < int(s.bonds.size()); ++b) {
            adj[s.bonds[b].a].push_back(b);
            adj[s.bonds[b].b].push_back(b);
        }
        q.assign(n, 0);
        free_.resize(n);
        near_.assign(n, {});
        terms.clear();
        angles.clear();
        polarH.assign(n, 0);
        for (int i = 0; i < n; ++i) {
            q[i] = s.charge[i];
            free_[i] = freeValence(i);
        }
        // One Morse term for each bond, and the partial charges that the bond makes.
        for (auto &b : s.bonds) {
            int za = s.z[b.a], zb = s.z[b.b];
            double D = bondEnergy(*data, za, zb, b.order),
                   dx = data->elements[zb - 1].chi - data->elements[za - 1].chi;
            // The more electronegative atom pulls the electrons. 0.336 e per unit gives the charge of water
            // (TIP3P).
            double dq = b.order == 3 && za + zb == 14
                            ? 0
                            : std::clamp(0.336 * dx * std::pow(b.order, 0.6), -0.9, 0.9);
            q[b.a] += dq;
            q[b.b] -= dq;
            // The last value is the Morse width (1/angstrom): 2.1 for bonds with H, 2.3 for other bonds.
            terms.push_back(
                {b.a, b.b, D, bondLength(*data, za, zb, b.order), za == 1 || zb == 1 ? 2.1 : 2.3});
            near_[b.a].push_back(b.b);
            near_[b.b].push_back(b.a);
            // Mark H atoms on N, O and other atoms with z >= 7. They get a small Lennard-Jones size.
            if (za == 1 && zb >= 7) polarH[b.a] = 1;
            if (zb == 1 && za >= 7) polarH[b.b] = 1;
        }
        // Keep a copy that holds only the direct bond partners. The loop adds more entries to near_.
        // Each pair of bonds at a centre atom c gives one angle term.
        auto first = near_;
        for (int c = 0; c < n; ++c) {
            auto &nn = first[c];
            int m = int(nn.size()), multi = 0;
            for (int b : adj[c]) multi += s.bonds[b].order - 1;
            for (int i = 0; i < m; ++i)
                for (int j = i + 1; j < m; ++j) {
                    double th = 109.5;
                    int z = s.z[c]; // shape from the number of electron groups (VSEPR)
                    if (m == 2)
                        th = z == 8               ? 104.5
                             : z == 16            ? (multi ? 119 : 92)
                             : z == 7             ? (multi ? 118 : 107)
                             : multi >= 2         ? 180
                             : multi == 1         ? 120
                             : z == 12 || z == 20 ? 180
                                                  : 109.5;
                    if (m == 3)
                        th = z == 7                       ? (multi ? 120 : 107)
                             : z == 15                    ? 98
                             : multi || z == 5 || z == 13 ? 120
                                                          : 109.5;
                    if (m > 4) th = 90;
                    // Store cos(theta0) and the stiffness k (eV). More than 4 partners: no angle force.
                    angles.push_back({nn[i], c, nn[j], std::cos(th * k::pi / 180), m > 4 ? 0.0 : 3.5});
                    near_[nn[i]].push_back(nn[j]);
                    near_[nn[j]].push_back(nn[i]);
                }
        }
        // near_ holds the 1-2 and 1-3 pairs. Sort it for the binary search that excludes these pairs.
        for (auto &v : near_) std::sort(v.begin(), v.end());
    }
    // Part 2: the neighbour list (Verlet list). cut is the interaction range, skin is the margin (angstrom).
    constexpr double cut = 9.0, skin = 1.2;
    if (!listDirty &&
        listPos.size() == size_t(n)) { // The list stays valid until an atom moves more than half of the skin.
        double mx = 0;
        for (int i = 0; i < n; ++i) {
            dvec3 d = wrap(s.r[i] - listPos[i]);
            mx = std::max(mx, glm::dot(d, d));
        }
        if (mx < skin * skin / 4) return;
    }
    listDirty = false;
    listPos = s.r;
    // nb[i] holds only the neighbours j > i, thus each pair occurs one time.
    nb.assign(n, {});
    int cells = std::max(1, int(box / (cut + skin)));
    double R2 = (cut + skin) * (cut + skin);
    // Small box: test all pairs. With less than 3 cells, the 27-cell search would find a cell twice.
    if (cells < 3) {
        parallelFor(
            n,
            [&](int b, int e) {
                for (int i = b; i < e; ++i)
                    for (int j = i + 1; j < n; ++j) {
                        dvec3 d = wrap(s.r[j] - s.r[i]);
                        if (glm::dot(d, d) < R2) nb[i].push_back(j);
                    }
            },
            32);
        return;
    }
    std::vector<std::vector<int>> grid(cells * cells * cells);
    std::vector<glm::ivec3> cell(n); // cell list: search only the 27 cells near the atom
    // Put each atom into its cell. u is the position in units of the box, from 0 to 1.
    for (int i = 0; i < n; ++i) {
        dvec3 u = s.r[i] / box;
        u -= glm::floor(u);
        cell[i] = glm::min(glm::ivec3(u * double(cells)), cells - 1);
        grid[(cell[i].z * cells + cell[i].y) * cells + cell[i].x].push_back(i);
    }
    parallelFor(
        n,
        [&](int b, int e) {
            for (int i = b; i < e; ++i)
                for (int z = -1; z < 2; ++z)
                    for (int y = -1; y < 2; ++y)
                        for (int x = -1; x < 2; ++x) {
                            glm::ivec3 c = (cell[i] + glm::ivec3(x, y, z) + cells) % cells;
                            for (int j : grid[(c.z * cells + c.y) * cells + c.x])
                                if (j > i) {
                                    dvec3 d = wrap(s.r[j] - s.r[i]);
                                    if (glm::dot(d, d) < R2) nb[i].push_back(j);
                                }
                        }
        },
        32);
}

// Morse potential of one bond at distance r: D ((1 - x)^2 - 1), x = exp(-a (r - r0)). Result in eV.
// The energy is -D at r0 and goes to 0 at a large distance.
double Chem::morse(int za, int zb, int o, double r) const {
    double D = bondEnergy(*data, za, zb, o),
           x = std::exp(-(za == 1 || zb == 1 ? 2.1 : 2.3) * (r - bondLength(*data, za, zb, o)));
    return D * ((1 - x) * (1 - x) - 1);
}

// Calculates the force on each atom (eV/angstrom) and the potential energy epot (eV).
// Terms: non-bonded (Lennard-Jones or radical attraction, and Coulomb), Morse bonds and angles.
void Chem::forces() {
    neighbours();
    int n = int(s.z.size());
    f.assign(n, dvec3(0));
    epot = 0;
    if (!n) return;
    constexpr double rc = 9.0;
    std::vector<Lj> lj(n);
    // Store sqrt(depth) for each atom. The product of two values is the geometric mean of the depths.
    for (int i = 0; i < n; ++i) {
        lj[i] = uff(s.z[i], s.charge[i]);
        if (polarH[i]) lj[i] = {1.2, .03};
        lj[i].e = std::sqrt(lj[i].e * kcal);
    }
    // Each worker writes into its own force array g. The mutex protects the final sum.
    std::mutex m;
    parallelFor(
        n,
        [&](int b, int e) {
            std::vector<dvec3> g(n, dvec3(0));
            double E = 0;
            for (int i = b; i < e; ++i)
                for (int j : nb[i]) {
                    dvec3 d = wrap(s.r[j] - s.r[i]);
                    double r2 = glm::dot(d, d);
                    // Skip pairs out of range, and 1-2 and 1-3 pairs. Bond and angle terms handle those.
                    if (r2 > rc * rc || std::binary_search(near_[i].begin(), near_[i].end(), j)) continue;
                    double r = std::max(std::sqrt(r2), 0.3),
                           dE = 0; // dE = derivative of the energy with respect to r
                    if (reactions && free_[i] && free_[j]) { // Two radicals attract each other: use the bond
                                                             // potential and not the repulsion.
                        double r0 = bondLength(*data, s.z[i], s.z[j], 1);
                        if (r < 3 * r0) {
                            double D = bondEnergy(*data, s.z[i], s.z[j], 1), x = std::exp(-2.1 * (r - r0));
                            E += D * ((1 - x) * (1 - x) - 1);
                            dE += 2 * D * 2.1 * (1 - x) * x;
                        }
                    } else {
                        double rm = 0.5 * (lj[i].r + lj[j].r), eps = lj[i].e * lj[j].e,
                               u = rm / std::max(r, 0.55 * rm), u6 = u * u * u * u * u * u;
                        // 12-6 Lennard-Jones: eps ((rm/r)^12 - 2 (rm/r)^6). The limit on r stops huge forces.
                        E += eps * u6 * (u6 - 2);
                        dE += -12 * eps * u6 * (u6 - 1) / r;
                    }
                    double qq = coulomb * q[i] * q[j];
                    if (qq != 0) {
                        double rs = std::max(r, 0.8);
                        E += qq * (1 / rs - 1 / rc + (rs - rc) / (rc * rc));
                        dE += qq * (-1 / (rs * rs) + 1 / (rc * rc));
                    } // shifted-force Coulomb
                    // d points from i to j, thus a positive dE pulls the two atoms together.
                    dvec3 F = d * (dE / r);
                    g[i] += F;
                    g[j] -= F;
                }
            std::lock_guard l(m);
            for (int i = 0; i < n; ++i) f[i] += g[i];
            epot += E;
        },
        48);
    for (auto &t : terms) { // Morse potential: harmonic near r0, and the bond breaks at a large distance
        dvec3 d = wrap(s.r[t.b] - s.r[t.a]);
        double r = std::max(glm::length(d), 0.1), x = std::exp(-t.al * (r - t.r0)),
               dE = 2 * t.D * t.al * (1 - x) * x;
        // Limit the repulsion of a compressed bond (eV/angstrom).
        dE = std::max(dE, -60.0);
        epot += t.D * ((1 - x) * (1 - x) - 1);
        f[t.a] += d * (dE / r);
        f[t.b] -= d * (dE / r);
    }
    for (auto &a : angles) { // E = k/2 (cos(theta) - cos(theta0))^2
        dvec3 u = wrap(s.r[a.a] - s.r[a.c]), v = wrap(s.r[a.b] - s.r[a.c]);
        double lu = glm::length(u), lv = glm::length(v);
        if (lu < .1 || lv < .1) continue;
        u /= lu;
        v /= lv;
        double c = glm::dot(u, v), dE = a.k * (c - a.c0);
        // A linear shape uses k (1 + cos theta), because its force stays non-zero near 180 degrees in theta.
        if (a.c0 < -0.999) {
            epot += a.k * (1 + c);
            dE = a.k;
        } else
            epot += 0.5 * a.k * (c - a.c0) * (c - a.c0);
        // Forces on the two end atoms from the gradient of cos(theta). The centre atom gets the opposite sum.
        dvec3 fa = -dE / lu * (v - c * u), fb = -dE / lv * (u - c * v);
        f[a.a] += fa;
        f[a.b] += fb;
        f[a.c] -= fa + fb;
    }
}

// Adds one line of text to the event log, with the time in ps. It keeps the log short.
void Chem::event(const std::string &t) {
    char b[32];
    snprintf(b, 32, "%.2f ps  ", s.time / 1000);
    log.push_back(b + t);
    if (log.size() > 300) log.erase(log.begin(), log.begin() + 100);
}

// Lennard-Jones energy of one pair. rm is the distance of the minimum, eps is the depth.
static double lennard(double rm, double eps, double r) {
    double u = rm / std::max(r, 0.55 * rm), u6 = u * u * u * u * u * u;
    return eps * u6 * (u6 - 2);
}

// Bond and contact energy of a few atoms. The electrostatic part is small here, thus it is not included.
double Chem::localEnergy(const std::vector<int> &atoms) const {
    double E = 0;
    int n = int(s.z.size());
    // True if atom a is in the list of atoms.
    auto in = [&](int a) { return std::find(atoms.begin(), atoms.end(), a) != atoms.end(); };
    std::set<std::pair<int, int>> linked;
    std::map<int, std::vector<int>> partner;
    // The atoms of the list and their direct partners. Two atoms with a common partner have no Lennard-Jones
    // energy, thus the bonds of the partners are also necessary.
    std::set<int> close(atoms.begin(), atoms.end());
    for (auto &b : s.bonds)
        if (b.order > 0 && (in(b.a) || in(b.b))) {
            close.insert(b.a);
            close.insert(b.b);
        }
    for (auto &b : s.bonds)
        if (b.order > 0 && (close.count(b.a) || close.count(b.b))) {
            if (in(b.a) || in(b.b))
                E += morse(s.z[b.a], s.z[b.b], b.order, glm::length(wrap(s.r[b.b] - s.r[b.a])));
            partner[b.a].push_back(b.b);
            partner[b.b].push_back(b.a);
        }
    // Collect the pairs that get no Lennard-Jones energy.
    for (auto &[c, v] : partner)
        for (int x : v) {
            linked.insert({c, x});
            for (int y : v) linked.insert({x, y});
        } // bonded pairs and pairs with a common partner
    // Add the Lennard-Jones energy between each listed atom and all atoms within 6 angstrom.
    for (int a : atoms)
        for (int j = 0; j < n; ++j) {
            if (j == a || (in(j) && j < a) || linked.count({a, j})) continue;
            double r = glm::length(wrap(s.r[j] - s.r[a]));
            if (r > 6) continue;
            Lj p = polarH[a] ? Lj{1.2, .03} : uff(s.z[a], s.charge[a]),
               q2 = polarH[j] ? Lj{1.2, .03} : uff(s.z[j], s.charge[j]);
            E += lennard(.5 * (p.r + q2.r), std::sqrt(p.e * q2.e) * kcal, r);
        }
    return E;
}

// Adds an amount of kinetic energy (eV) to the relative motion of two atoms. The momentum is constant.
void Chem::kick(int a, int b, double energy) {
    dvec3 d = wrap(s.r[b] - s.r[a]);
    // mu = reduced mass of the pair.
    double r = std::max(glm::length(d), 1e-6), ma = data->elements[s.z[a] - 1].weight,
           mb = data->elements[s.z[b] - 1].weight, mu = ma * mb / (ma + mb);
    d /= r;
    // w is the relative speed along the line of the atoms. Solve mu w'^2 / 2 = mu w^2 / 2 + energy.
    // J is the impulse that changes w into w'. If the energy is not sufficient, w' is 0.
    double w = glm::dot(s.v[b] - s.v[a], d), q2 = w * w + 2 * energy * accel / mu,
           J = mu * ((q2 > 0 ? std::sqrt(q2) : 0) - w);
    s.v[a] -= d * (J / ma);
    s.v[b] += d * (J / mb);
}

// Sum of all bond energies minus the sum for the molecules that were added. Unit: eV.
double Chem::heatReleased() const {
    double e = 0;
    for (auto &b : s.bonds) e += bondEnergy(*data, s.z[b.a], s.z[b.b], b.order);
    return e - bondBase;
}

// One reaction pass: bond break, higher bond order, new bond, exchange and UV photolysis.
// Each atom takes part in one reaction at most in each pass (array "used").
void Chem::react() {

    int n = int(s.z.size());
    std::vector<char> used(n, 0);
    std::vector<int> remove;
    std::vector<Bond> made;
    // 1. A bond breaks when heat stretches it to 2.4 times its length.
    for (int b = 0; b < int(s.bonds.size()); ++b) {
        auto &t = terms[b];
        double r = glm::length(wrap(s.r[t.b] - s.r[t.a]));
        if (r < 2.4 * t.r0) continue;
        if (used[t.a] || used[t.b]) continue;
        used[t.a] = used[t.b] = 1;
        remove.push_back(b);
        ++broken;
    }
    // 2. Atoms with free valence make a bond, or a bond gets a higher order.
    for (int b = 0; b < int(s.bonds.size()); ++b) {
        auto &o = s.bonds[b];
        if (used[o.a] || used[o.b]) continue;
        int za = s.z[o.a], zb = s.z[o.b], fa = free_[o.a], fb = free_[o.b];
        bool co = o.order == 2 && za + zb == 14 && (za == 6 || zb == 6) &&
                  adj[za == 6 ? o.a : o.b].size() == 1 &&
                  adj[za == 6 ? o.b : o.a].size() == 1; // C=O without other bonds becomes CO
        if ((fa && fb && o.order < 3) || co) {
            // g is the energy that the higher order releases. The Morse energy change goes into motion.
            double g = bondEnergy(*data, za, zb, o.order + 1) - bondEnergy(*data, za, zb, o.order);
            if (g <= 0) continue;
            double r = glm::length(wrap(s.r[o.b] - s.r[o.a])), before = morse(za, zb, o.order, r);
            ++o.order;
            kick(o.a, o.b, before - morse(za, zb, o.order, r));
            used[o.a] = used[o.b] = 1;
            dirty = true;
        }
    }
    // Examine each near pair that is not already a 1-2 or 1-3 pair. Ions do not react.
    for (int i = 0; i < n; ++i)
        for (int j : nb[i]) {
            if (used[i] || used[j] || s.charge[i] || s.charge[j] ||
                std::binary_search(near_[i].begin(), near_[i].end(), j))
                continue;
            dvec3 d = wrap(s.r[j] - s.r[i]);
            double r = glm::length(d), r0 = bondLength(*data, s.z[i], s.z[j], 1);
            bool ri = free_[i] > 0, rj = free_[j] > 0;
            if (!valence(s.z[i]) || !valence(s.z[j])) continue;
            // Two radicals combine without a barrier. They already feel the Morse potential.
            if (ri && rj) {
                if (r < 1.5 * r0) {
                    made.push_back({i, j, 1});
                    used[i] = used[j] = 1;
                    ++formed;
                }
                continue;
            }
            // 3. Exchange: i and j make a bond, and each full atom loses its weakest bond.
            // The atoms must be in contact and must approach each other.
            double reach =
                0.37 * ((polarH[i] ? 1.6 : uff(s.z[i], 0).r) + (polarH[j] ? 1.6 : uff(s.z[j], 0).r));
            if (r > reach) continue;
            double vr = glm::dot(s.v[j] - s.v[i], d) / r;
            if (vr >= 0) continue; // they move apart
            // Ec is the collision energy along the line of centres: mu vr^2 / 2, in eV.
            double mi = data->elements[s.z[i] - 1].weight, mj = data->elements[s.z[j] - 1].weight,
                   Ec = 0.5 * mi * mj / (mi + mj) * vr * vr / accel, cost = 0;
            int bi = -1, bj = -1;
            bool ok = true;
            // Finds the bond of atom a that costs the least to weaken by one order.
            // It adds that energy to cost and stores the bond index in best.
            auto weakest = [&](int a, int other, int &best) { // the energy to free one valence of atom a
                double w = 1e9;
                for (int b : adj[a]) {
                    auto &o = s.bonds[b];
                    int p = o.a + o.b - a;
                    if (p == other || used[p]) continue;
                    double D = bondEnergy(*data, s.z[o.a], s.z[o.b], o.order) -
                               (o.order > 1 ? bondEnergy(*data, s.z[o.a], s.z[o.b], o.order - 1) : 0);
                    if (D < w) {
                        w = D;
                        best = b;
                    }
                }
                if (best < 0)
                    ok = false;
                else
                    cost += w;
            };
            if (!ri) weakest(i, j, bi);
            if (!rj) weakest(j, i, bj);
            if (!ok || bi == bj) continue;
            double dH = cost - bondEnergy(*data, s.z[i], s.z[j], 1); // reaction energy, negative = exothermic
            double Ea = std::max({0.0, dH, ((ri || rj) ? 0.35 : 1.6) + 0.35 * dH}) *
                        barrierScale; // Bell-Evans-Polanyi relation
            if (Ec < Ea) continue;
            // Do the reaction on trial: move the atoms to the new geometry and calculate the change of the
            // potential energy. The kinetic energy must pay for it. If it cannot, cancel the reaction.
            // part: all atoms here. leave: atoms that lose a bond. host: the atom that each one leaves.
            std::vector<int> part{i, j}, leave, host;
            std::vector<std::pair<int, int>> orders;
            for (int b : {bi, bj})
                if (b >= 0) {
                    auto &o = s.bonds[b];
                    int own = b == bi ? i : j, p = o.a + o.b - own;
                    part.push_back(p);
                    if (o.order == 1) {
                        leave.push_back(p);
                        host.push_back(own);
                    }
                }
            std::vector<dvec3> oldR;
            for (int a : part) oldR.push_back(s.r[a]);
            double before = localEnergy(part);
            auto oldBonds = s.bonds;
            std::vector<int> gone;
            for (int b : {bi, bj})
                if (b >= 0) {
                    if (s.bonds[b].order > 1)
                        --s.bonds[b].order;
                    else
                        s.bonds[b].order = 0, gone.push_back(b);
                } // order 0 = no bond
            // Move i and j to 1.1 r0. The mass weights keep the centre of mass in place.
            double shift = r - 1.1 * r0;
            dvec3 u = d / r;
            s.r[i] += u * (shift * mj / (mi + mj));
            s.r[j] -= u * (shift * mi / (mi + mj));
            // Push each leaving atom away from its old partner.
            for (size_t q2 = 0; q2 < leave.size(); ++q2) {
                dvec3 w = wrap(s.r[leave[q2]] - s.r[host[q2]]);
                double l = glm::length(w), want = 0.33 * (uff(s.z[leave[q2]], 0).r + uff(s.z[host[q2]], 0).r);
                if (l < want) s.r[leave[q2]] += w / std::max(l, .1) * (want - l);
            }
            // Add the new bond only for the energy calculation. "left" is the energy that remains.
            s.bonds.push_back({i, j, 1});
            double left = Ec - (localEnergy(part) - before);
            s.bonds.pop_back();
            if (left < 0) {
                s.bonds = oldBonds;
                for (size_t a = 0; a < part.size(); ++a) s.r[part[a]] = oldR[a];
                continue;
            }
            // Set the order back to 1, so that the entry is a normal bond until "remove" deletes it.
            for (int b : gone) {
                s.bonds[b].order = 1;
                remove.push_back(b);
                ++broken;
            }
            dirty = true; // the list "remove" deletes these bonds below
            // This impulse removes the approach speed of i and j.
            dvec3 J = u * (vr * mi * mj / (mi + mj));
            s.v[i] += J / mi;
            s.v[j] -= J / mj; // use the collision energy ...
            if (leave.empty())
                kick(i, j, left);
            else
                for (size_t a = 0; a < leave.size(); ++a)
                    kick(host[a], leave[a],
                         left / leave.size()); // ... and give the remaining energy to the products
            for (int a : part) used[a] = 1;
            made.push_back({i, j, 1});
            ++formed;
        }
    // 4. Ultraviolet light: a photon breaks a bond when its energy is more than the bond energy.
    if (uv && !s.bonds.empty()) {
        // Photon energy E = hc / wavelength, in eV.
        Rng g{hash64(s.stepCount * 31 + 5)};
        double E = k::hc_eVnm / uvWavelength;
        // Probability of a photon in this pass. A pass occurs each 10 steps. uvRate is per ps, dt is in fs.
        if (g.uniform() < uvRate * dt * 10 / 1000) {
            int b = int(g.uniform() * s.bonds.size());
            auto o = s.bonds[b];
            double D = bondEnergy(*data, s.z[o.a], s.z[o.b], o.order);
            if (E > D && !used[o.a] && !used[o.b] &&
                std::find(remove.begin(), remove.end(), b) == remove.end()) {
                remove.push_back(b);
                ++broken;
                // The energy above the bond energy (E - D) becomes relative motion of the two parts.
                dvec3 d = glm::normalize(wrap(s.r[o.b] - s.r[o.a]));
                double mi = data->elements[s.z[o.a] - 1].weight, mj = data->elements[s.z[o.b] - 1].weight,
                       mu = mi * mj / (mi + mj), v = std::sqrt(2 * (E - D) * accel / mu);
                s.r[o.b] += d * 1.2;
                s.v[o.a] -= d * v * mu / mi;
                s.v[o.b] += d * v * mu / mj;
                char t[96];
                snprintf(t, 96, "UV photon (%.1f eV) breaks a %s-%s bond", E,
                         data->elements[s.z[o.a] - 1].symbol.c_str(),
                         data->elements[s.z[o.b] - 1].symbol.c_str());
                event(t);
            }
        }
    }
    // Apply the changes to the bond list.
    if (remove.empty() && made.empty()) return;
    std::set<std::string> before;
    std::vector<int> touched;
    for (int b : remove) touched.push_back(s.bonds[b].a), touched.push_back(s.bonds[b].b);
    for (auto &b : made) touched.push_back(b.a), touched.push_back(b.b);
    std::sort(remove.begin(), remove.end());
    remove.erase(std::unique(remove.begin(), remove.end()), remove.end());
    // Erase from the back, so that the other indices stay correct.
    for (int i = int(remove.size()) - 1; i >= 0; --i) s.bonds.erase(s.bonds.begin() + remove[i]);
    s.bonds.insert(s.bonds.end(), made.begin(), made.end());
    dirty = true;
    neighbours();
    // Write a log event for each new molecule that has no free valence.
    for (int a : touched) {
        if (free_[a]) continue;
        std::vector<int> all;
        std::string nm = moleculeAt(a, &all);
        bool closed = all.size() > 1;
        for (int x : all)
            if (free_[x]) closed = false;
        if (closed) before.insert(nm);
    }
    for (auto &t : before) event(t + " forms");
}

// Moves the system forward by count time steps of dt femtoseconds.
// Without the thermostat, the method is the velocity Verlet step.
void Chem::step(int count) {
    int n = int(s.z.size());
    if (!n) {
        s.time += count * dt;
        return;
    }
    if (f.size() != size_t(n) || dirty) forces();
    for (int c = 0; c < count; ++c) { // BAOAB Langevin integrator (Leimkuhler & Matthews)
        // c1 is the part of the old velocity that stays. c2 scales the random part (Langevin thermostat).
        double c1 = std::exp(-friction * dt), c2 = std::sqrt(1 - c1 * c1);
        for (int i = 0; i < n; ++i) { // limit the kick, because a new bond can start with a large force
            double w = data->elements[s.z[i] - 1].weight;
            dvec3 a = f[i] * (accel / w);
            s.v[i] += 0.5 * dt * a;
            double v = glm::length(s.v[i]);
            // Speed limit: 0.4 angstrom/fs.
            if (v > 0.4) s.v[i] *= 0.4 / v;
            s.r[i] += 0.5 * dt * s.v[i];
            if (thermostat) {
                Rng g{hash64(s.stepCount * 1000003ull + i)};
                s.v[i] = c1 * s.v[i] + c2 * std::sqrt(k::kB_eV * temperature / w * accel) *
                                           dvec3(g.normal(), g.normal(), g.normal());
            }
            s.r[i] += 0.5 * dt * s.v[i];
        }
        forces();
        // Second half kick with the new forces.
        for (int i = 0; i < n; ++i) s.v[i] += 0.5 * dt * f[i] * (accel / data->elements[s.z[i] - 1].weight);
        s.time += dt;
        ++s.stepCount;
        // Test for reactions each 10 steps.
        if (reactions && s.stepCount % 10 == 0) {
            react();
            if (dirty) forces();
        }
        // Each 200 steps, move all atoms back into the box and build the neighbour list again.
        if (s.stepCount % 200 == 0) {
            for (auto &r : s.r) r -= box * glm::floor(r / box + 0.5);
            listDirty = true;
        }
    }
}

// Steepest descent: moves the atoms along the forces, without velocities. count is the number of steps.
void Chem::relax(int count) {
    for (int c = 0; c < count; ++c) {
        forces();
        double mx = 1e-9;
        for (auto &a : f) mx = std::max(mx, glm::length(a));
        // Step size such that the atom with the largest force moves 0.08 angstrom at most.
        double st = std::min(0.01, 0.08 / mx);
        for (size_t i = 0; i < f.size(); ++i) s.r[i] += f[i] * st;
    }
    forces();
}

// Temperature from the kinetic energy: sum of m v^2 = 3 N kB T. Result in K.
double Chem::kineticTemperature() const {
    double e = 0;
    for (size_t i = 0; i < s.z.size(); ++i) e += data->elements[s.z[i] - 1].weight * glm::dot(s.v[i], s.v[i]);
    return s.z.empty() ? 0 : e / accel / (3 * s.z.size() * k::kB_eV);
}

// Calculates the forces again and returns the potential energy in eV.
double Chem::potentialEnergy() {
    forces();
    return epot;
}

// Hill order: C, then H, then the other symbols in alphabetical order.
// Without carbon, all symbols are in alphabetical order, H also.
std::string Chem::formulaOf(std::vector<int> z) {
    static const std::map<int, std::string> sym{
        {1, "H"},   {2, "He"},  {3, "Li"},  {5, "B"},   {6, "C"},   {7, "N"},   {8, "O"},
        {9, "F"},   {10, "Ne"}, {11, "Na"}, {12, "Mg"}, {13, "Al"}, {14, "Si"}, {15, "P"},
        {16, "S"},  {17, "Cl"}, {18, "Ar"}, {19, "K"},  {20, "Ca"}, {26, "Fe"}, {27, "Co"},
        {28, "Ni"}, {29, "Cu"}, {30, "Zn"}, {35, "Br"}, {53, "I"}};
    std::map<std::string, int> n;
    for (int a : z) {
        auto i = sym.find(a);
        ++n[i == sym.end() ? "X" : i->second];
    }
    std::string o;
    // Writes one element and its count, then removes it from the map.
    auto put = [&](const std::string &e) {
        auto i = n.find(e);
        if (i == n.end()) return;
        o += e;
        if (i->second > 1) o += std::to_string(i->second);
        n.erase(i);
    };
    if (n.count("C")) {
        put("C");
        put("H");
    }
    while (!n.empty()) put(n.begin()->first);
    return o;
}

// Returns the common name of a formula, or an empty text. Isomers share a formula, thus also a name.
std::string Chem::nameOf(const std::string &f) {
    static const std::map<std::string, std::string> t{{"H2", "hydrogen"},
                                                      {"O2", "oxygen"},
                                                      {"N2", "nitrogen"},
                                                      {"O3", "ozone"},
                                                      {"H2O", "water"},
                                                      {"H2O2", "hydrogen peroxide"},
                                                      {"CO2", "carbon dioxide"},
                                                      {"CO", "carbon monoxide"},
                                                      {"CH4", "methane"},
                                                      {"H3N", "ammonia"},
                                                      {"CHN", "hydrogen cyanide"},
                                                      {"CH2O", "formaldehyde"},
                                                      {"CH4O", "methanol"},
                                                      {"CH2O2", "formic acid"},
                                                      {"C2H6", "ethane"},
                                                      {"C2H4", "ethylene"},
                                                      {"C2H2", "acetylene"},
                                                      {"C2H6O", "ethanol"},
                                                      {"C2H4O2", "acetic acid"},
                                                      {"C2H4O", "acetaldehyde"},
                                                      {"CH3NO", "formamide"},
                                                      {"CH4N2O", "urea"},
                                                      {"CH5N", "methylamine"},
                                                      {"C2H5NO2", "glycine (amino acid)"},
                                                      {"C3H7NO2", "alanine (amino acid)"},
                                                      {"C6H6", "benzene"},
                                                      {"C6H12O6", "glucose (sugar)"},
                                                      {"C5H10O5", "ribose (sugar of RNA)"},
                                                      {"C5H5N5", "adenine (base of DNA)"},
                                                      {"C5H5N5O", "guanine (base of DNA)"},
                                                      {"C4H5N3O", "cytosine (base of DNA)"},
                                                      {"C5H6N2O2", "thymine (base of DNA)"},
                                                      {"C4H4N2O2", "uracil (base of RNA)"},
                                                      {"C3H7NO3", "serine (amino acid)"},
                                                      {"C3H8", "propane"},
                                                      {"C4H10", "butane"},
                                                      {"C8H10N4O2", "caffeine"},
                                                      {"HNO3", "nitric acid"},
                                                      {"HNO2", "nitrous acid"},
                                                      {"NO", "nitric oxide"},
                                                      {"NO2", "nitrogen dioxide"},
                                                      {"N2O", "nitrous oxide"},
                                                      {"H4N2", "hydrazine"},
                                                      {"H2S", "hydrogen sulfide"},
                                                      {"O2S", "sulfur dioxide"},
                                                      {"H2O4S", "sulfuric acid"},
                                                      {"ClH", "hydrogen chloride"},
                                                      {"Cl2", "chlorine"},
                                                      {"H4Si", "silane"},
                                                      {"O2Si", "silica"},
                                                      {"H4O4Si", "silicic acid"},
                                                      {"HO", "hydroxyl radical"},
                                                      {"CH3", "methyl radical"},
                                                      {"HO2", "hydroperoxyl radical"},
                                                      {"H3O4P", "phosphoric acid"},
                                                      {"C2N2", "cyanogen"},
                                                      {"C16H32O2", "palmitic acid (lipid)"}};
    auto i = t.find(f);
    return i == t.end() ? "" : i->second;
}

// Returns the formula and name of the molecule that contains the atom.
// A breadth-first search along the bonds finds the atoms. It writes them to out if out is not null.
std::string Chem::moleculeAt(int atom, std::vector<int> *out) const {
    std::vector<int> all{atom};
    std::vector<char> seen(s.z.size(), 0);
    seen[atom] = 1;
    for (size_t h = 0; h < all.size(); ++h)
        if (size_t(all[h]) < adj.size())
            for (int b : adj[all[h]]) {
                if (b >= int(s.bonds.size())) continue;
                int p = s.bonds[b].a + s.bonds[b].b - all[h];
                if (!seen[p]) {
                    seen[p] = 1;
                    all.push_back(p);
                }
            }
    std::vector<int> z;
    for (int a : all) z.push_back(s.z[a]);
    if (out) *out = all;
    std::string f = formulaOf(z), n = nameOf(f);
    if (all.size() == 1 && s.charge[atom]) return f + (s.charge[atom] > 0 ? "+ ion" : "- ion");
    return n.empty() ? f : f + " " + n;
}

// Counts the molecules of each type. Union-find joins the atoms that share a bond.
// The mass of a molecule is in atomic mass units.
std::vector<Molecule> Chem::census() const {
    std::map<std::string, Molecule> m;
    int n = int(s.z.size());
    std::vector<int> root(n);
    for (int i = 0; i < n; ++i) root[i] = i;
    // Returns the root of the group of x. It also makes the path shorter for later calls.
    std::function<int(int)> find = [&](int x) {
        while (root[x] != x) x = root[x] = root[root[x]];
        return x;
    };
    for (auto &b : s.bonds) root[find(b.a)] = find(b.b);
    std::map<int, std::vector<int>> g;
    for (int i = 0; i < n; ++i) g[find(i)].push_back(i);
    for (auto &[r, a] : g) {
        std::vector<int> z;
        double w = 0;
        for (int x : a) z.push_back(s.z[x]), w += data->elements[s.z[x] - 1].weight;
        auto f = formulaOf(z);
        bool ion = a.size() == 1 && s.charge[a[0]];
        std::string key = f + (ion ? s.charge[a[0]] > 0 ? "+" : "-" : "");
        auto &e = m[key];
        e.formula = key;
        e.name = ion ? "ion" : a.size() == 1 ? (valence(z[0]) ? "free atom" : "noble gas") : nameOf(f);
        e.count++;
        e.mass = w;
    }
    std::vector<Molecule> v;
    for (auto &[k2, e] : m) v.push_back(e);
    // The most frequent molecule comes first.
    std::sort(v.begin(), v.end(), [](auto &a, auto &b) { return a.count > b.count; });
    return v;
}

// Reads a SMILES text, for example "CC(=O)O" for acetic acid. It adds the missing hydrogen atoms.
bool Chem::parseSmiles(const std::string &t, Graph &g, const AtomData &d) {
    g = {};
    std::vector<int> stack;
    // stack: branch points. ring: open ring digits (atom, bond order).
    // fixed: atoms whose hydrogen count is already known.
    std::map<int, std::pair<int, int>> ring;
    std::vector<char> fixed;
    int prev = -1, order = 1;
    for (size_t p = 0; p < t.size(); ++p) {
        char c = t[p];
        // Brackets open and close a side branch.
        if (c == '(') {
            stack.push_back(prev);
            continue;
        }
        if (c == ')') {
            if (stack.empty()) return false;
            prev = stack.back();
            stack.pop_back();
            continue;
        }
        if (c == '-') {
            order = 1;
            continue;
        }
        if (c == '=') {
            order = 2;
            continue;
        }
        if (c == '#') {
            order = 3;
            continue;
        }
        // A dot separates two parts that have no bond.
        if (c == '.') {
            prev = -1;
            continue;
        }
        if (c == '/' || c == '\\') continue;
        // A ring digit: the first occurrence opens the ring, the second one closes it with a bond.
        if (isdigit((unsigned char)c)) {
            int id = c - '0';
            if (prev < 0) return false;
            auto i = ring.find(id);
            if (i == ring.end())
                ring[id] = {prev, order};
            else {
                // A ring needs two different atoms that have no bond yet. Thus "C11" and "C1C1" are errors.
                int first = i->second.first;
                if (first == prev) return false;
                for (auto &b : g.bonds)
                    if ((b.a == first && b.b == prev) || (b.a == prev && b.b == first)) return false;
                g.bonds.push_back({first, prev, std::max(order, i->second.second)});
                ring.erase(i);
            }
            order = 1;
            continue;
        }
        std::string sym;
        int hyd = -1, charge = 0;
        // A bracket atom gives its H count and its charge explicitly.
        if (c == '[') {
            size_t e = t.find(']', p);
            if (e == std::string::npos) return false;
            std::string in = t.substr(p + 1, e - p - 1);
            p = e;
            sym = in.substr(0, 1);
            size_t i = 1;
            if (i < in.size() && islower((unsigned char)in[i])) sym += in[i++];
            hyd = 0;
            for (; i < in.size(); ++i) {
                if (in[i] == 'H') {
                    hyd = i + 1 < in.size() && isdigit((unsigned char)in[i + 1]) ? in[++i] - '0' : 1;
                } else if (in[i] == '+' || in[i] == '-') {
                    int s = in[i] == '+' ? 1 : -1;
                    charge = i + 1 < in.size() && isdigit((unsigned char)in[i + 1]) ? s * (in[++i] - '0')
                                                                                    : charge + s;
                } else if (in[i] != '@')
                    return false;
            }
        } else {
            sym = c;
            if (p + 1 < t.size() && ((c == 'C' && t[p + 1] == 'l') || (c == 'B' && t[p + 1] == 'r')))
                sym += t[++p];
        }
        auto *el = d.bySymbol(sym);
        if (!el) return false;
        int id = int(g.z.size());
        g.z.push_back(el->z);
        g.charge.push_back(charge);
        fixed.push_back(hyd >= 0);
        if (prev >= 0) g.bonds.push_back({prev, id, order});
        prev = id;
        order = 1;
        // Add the H atoms that the bracket gives.
        for (int h = 0; h < hyd; ++h) {
            g.bonds.push_back({id, int(g.z.size()), 1});
            g.z.push_back(1);
            g.charge.push_back(0);
            fixed.push_back(1);
        }
    }
    if (!ring.empty() || !stack.empty() || g.z.empty()) return false;
    // Add the implicit H atoms until each atom without brackets has its full valence.
    int heavy = int(g.z.size());
    for (int i = 0; i < heavy; ++i) {
        if (fixed[i]) continue;
        int used = 0;
        for (auto &b : g.bonds)
            if (b.a == i || b.b == i) used += b.order;
        int v = valence(g.z[i]);
        // S and P can have more than one valence. Use the smallest one that is sufficient.
        if (g.z[i] == 16) v = used <= 2 ? 2 : used <= 4 ? 4 : 6;
        if (g.z[i] == 15) v = used <= 3 ? 3 : 5;
        if (used > v) return false;
        for (int h = used; h < v; ++h) {
            g.bonds.push_back({i, int(g.z.size()), 1});
            g.z.push_back(1);
            g.charge.push_back(0);
        }
    }
    return true;
}

// Builds a 3D shape for the graph and puts the molecule into a free place in the box.
// "at" is the preferred position. Returns false if no free place is found.
bool Chem::addMolecule(const Graph &g, Rng &rng, const dvec3 *at) {
    int n = int(g.z.size());
    std::vector<dvec3> p(n);
    if (n > 1) { // Make a 3D shape: start from random positions and minimise distance errors.
        // want[i][j]: target distance. Positive = bond, negative = 1-3 pair, 0 = no bond relation.
        std::vector<std::vector<double>> want(n, std::vector<double>(n, 0));
        for (auto &b : g.bonds)
            want[b.a][b.b] = want[b.b][b.a] = bondLength(*data, g.z[b.a], g.z[b.b], b.order);
        // For each centre atom c, the law of cosines gives the distance of its two partners.
        for (int c = 0; c < n; ++c) {
            int m = 0, multi = 0;
            for (auto &b : g.bonds)
                if (b.a == c || b.b == c) ++m, multi += b.order - 1;
            double th = m == 2 && multi >= 2 ? 180
                        : (multi && m <= 3)  ? 120
                        : g.z[c] == 8        ? 104.5
                                             : 109.5,
                   ct = std::cos(th * k::pi / 180);
            for (int i = 0; i < n; ++i)
                for (int j = i + 1; j < n; ++j) {
                    // True if the graph has a bond between a and b.
                    auto bonded = [&](int a, int b) {
                        for (auto &e : g.bonds)
                            if ((e.a == a && e.b == b) || (e.a == b && e.b == a)) return true;
                        return false;
                    };
                    if (i == c || j == c || want[i][j] != 0 || !bonded(i, c) || !bonded(j, c)) continue;
                    double a = want[i][c], b = want[c][j];
                    want[i][j] = want[j][i] = -std::sqrt(a * a + b * b - 2 * a * b * ct);
                }
        }
        double best = 1e30;
        std::vector<dvec3> keep;
        // Make 4 shapes and keep the one with the smallest error.
        for (int tries = 0; tries < 4; ++tries) {
            // Random start points in a sphere. Its radius grows with the cube root of the atom count.
            for (auto &x : p) x = rng.direction() * (std::cbrt(rng.uniform() * n) * 1.1);
            double err = 0;
            for (int it = 0; it < 1500; ++it) {
                err = 0;
                // Random noise that goes down to 0. It helps the shape to leave bad arrangements.
                double heat = it < 900 ? 0.08 * (1 - it / 900.0) : 0;
                for (int i = 0; i < n; ++i)
                    for (int j = i + 1; j < n; ++j) {
                        dvec3 d = p[j] - p[i];
                        double r = std::max(glm::length(d), 1e-3), w = std::abs(want[i][j]),
                               far = g.z[i] == 1 || g.z[j] == 1 ? 2.2 : 2.9;
                        if (w == 0) {
                            if (r > far) continue;
                            w = far;
                        }
                        // Move both atoms to correct the distance error. Bonds are the most stiff.
                        double e = r - w, st = want[i][j] > 0 ? 0.35 : want[i][j] < 0 ? 0.2 : 0.06;
                        err += e * e * (want[i][j] ? 1 : .05);
                        p[i] += d * (e / r * st);
                        p[j] -= d * (e / r * st);
                    }
                if (heat > 0)
                    for (auto &x : p) x += rng.direction() * heat;
            }
            if (err < best) {
                best = err;
                keep = p;
            }
        }
        p = keep;
    }
    // Move the centre of the shape to the origin.
    dvec3 c(0);
    for (auto &x : p) c += x / double(n);
    double R = 0;
    for (auto &x : p) {
        x -= c;
        R = std::max(R, glm::length(x));
    }
    for (int tries = 0; tries < 300; ++tries) { // find a position without overlap
        dvec3 o =
            at && !tries ? *at : dvec3(rng.range(-.5, .5), rng.range(-.5, .5), rng.range(-.5, .5)) * box;
        // Random orientation: ax, e1 and e2 are three unit vectors at right angles.
        dvec3 ax = rng.direction(), hlp = std::abs(ax.z) < .9 ? dvec3(0, 0, 1) : dvec3(1, 0, 0),
              e1 = glm::normalize(glm::cross(ax, hlp)), e2 = glm::cross(ax, e1);
        bool ok = true;
        // Changes a point of the shape into a position in the box.
        auto place = [&](dvec3 x) { return o + e1 * x.x + e2 * x.y + ax * x.z; };
        for (int i = 0; i < n && ok; ++i) {
            dvec3 w = place(p[i]);
            for (size_t j = 0; j < s.r.size(); ++j) {
                dvec3 d = wrap(s.r[j] - w);
                // Minimum distance to other atoms (angstrom).
                double lim = g.z[i] == 1 && s.z[j] == 1 ? 1.9 : 2.5;
                if (glm::dot(d, d) < lim * lim) {
                    ok = false;
                    break;
                }
            }
        }
        if (!ok) continue;
        int base = int(s.z.size());
        // All atoms get a common drift velocity (A/fs). Molecules also keep 70 % of the thermal velocity.
        dvec3 vm = rng.direction() * 0.002;
        for (int i = 0; i < n; ++i) {
            add(g.z[i], place(p[i]), g.charge[i]);
            if (n > 1) s.v.back() = s.v.back() * 0.7 + vm;
        }
        for (auto &b : g.bonds) {
            s.bonds.push_back({base + b.a, base + b.b, b.order});
            // These bonds are not reaction heat, thus add them to the base value.
            bondBase += bondEnergy(*data, g.z[b.a], g.z[b.b], b.order);
        }
        dirty = listDirty = true;
        return true;
    }
    return false;
}

// Reads a SMILES text and adds count copies of the molecule.
// Returns true if it adds one copy or more.
bool Chem::addSmiles(const std::string &t, Rng &rng, int count) {
    Graph g;
    if (!parseSmiles(t, g, *data)) return false;
    for (int i = 0; i < count; ++i)
        if (!addMolecule(g, rng)) return i > 0;
    return true;
}

// Name of preset i (0 to presetCount - 1) for the menu.
const char *Chem::presetName(int i) {
    static const char *n[] = {"Water",
                              "Burn hydrogen",
                              "Burn methane",
                              "Primordial soup (Miller-Urey)",
                              "Salt crystal (NaCl)",
                              "Salt in water",
                              "Free atoms",
                              "Molecules of life",
                              "Quartz dust + water (minerals)"};
    return n[i];
}

// Short description of preset i for the screen.
const char *Chem::presetInfo(int i) {
    static const char *n[] = {
        "Liquid water at 300 K. Hydrogen bonds come from the partial charges.",
        "2 H2 + O2 > 2 H2O. A spark (free H atoms) starts a chain reaction of radicals.",
        "CH4 + 2 O2 > CO2 + 2 H2O.",
        "CH4, NH3, H2 and H2O with ultraviolet light. New organic molecules form.",
        "Na+ and Cl- ions hold each other in a cubic lattice.",
        "Water molecules pull ions away from the crystal.",
        "Free H, C, N and O atoms cool down and make molecules. This also occurs in interstellar clouds.",
        "Amino acids, DNA bases, sugar and water.",
        "Silicic acid units and water. Si-O-Si bonds are the frame of rocks."};
    return n[i];
}

// Builds start scene i: temperature (K), box side (angstrom) and molecules.
// The seed selects the random positions.
void Chem::preset(int i, uint64_t seed) {
    Rng g{seed * 1000 + 17};
    thermostat = true;
    reactions = true;
    uv = false;
    friction = 0.01;
    barrierScale = 1;
    // Adds c copies of one SMILES molecule.
    auto many = [&](const char *sm, int c) { addSmiles(sm, g, c); };
    switch (i) {
    case 0:
        temperature = 300;
        clear(22.0);
        many("O", 300);
        reactions = false;
        break;
    case 1:
        temperature = 2800;
        clear(34);
        many("[H][H]", 160);
        many("O=O", 80);
        many("[H]", 12);
        break; // the free H atoms are the spark
    case 2:
        temperature = 3000;
        clear(36);
        many("C", 60);
        many("O=O", 120);
        many("[H]", 12);
        break;
    case 3:
        temperature = 700;
        clear(32);
        many("C", 60);
        many("N", 50);
        many("O", 60);
        many("[H][H]", 40);
        uv = true;
        uvRate = 12;
        uvWavelength = 120;
        break;
    case 4:
    case 5:
        temperature = i == 4 ? 300 : 340;
        clear(i == 4 ? 40 : 34);
        reactions = false;
        {
            int m = i == 4 ? 4 : 2;
            // Rock salt lattice with 2.82 angstrom between neighbours. Na+ and Cl- alternate.
            for (int x = -m; x < m; ++x)
                for (int y = -m; y < m; ++y)
                    for (int z = -m; z < m; ++z) {
                        bool na = (x + y + z) & 1;
                        add(na ? 11 : 17, (dvec3(x, y, z) + .5) * 2.82, na ? 1 : -1);
                    }
            if (i == 5) many("O", 620);
        }
        break;
    case 6:
        temperature = 600;
        clear(38);
        {
            Rng p{seed + 3};
            // Atomic numbers to select from. The ratio of H : C : N : O is 5 : 1 : 1 : 2.
            int mix[] = {1, 1, 1, 1, 1, 6, 7, 8, 8};
            for (int a = 0; a < 420; ++a) {
                Graph gr;
                gr.z = {mix[int(p.uniform() * 9)]};
                gr.charge = {0};
                addMolecule(gr, g);
            }
        }
        break;
    case 7:
        temperature = 300;
        clear(34);
        reactions = false;
        many("NCC(=O)O", 6);
        many("CC(N)C(=O)O", 4);
        many("C1=NC2=NC=NC(=C2N1)N", 3);
        many("CC1=CNC(=O)NC1=O", 3);
        many("OCC1OC(O)C(O)C(O)C1O", 3);
        many("O", 260);
        break;
    default:
        temperature = 1500;
        clear(32);
        many("O[Si](O)(O)O", 40);
        many("O", 90);
        break;
    }
    // Remove bad contacts before the simulation starts.
    relax(150);
}
} // namespace qc
