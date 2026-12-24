#include "life.h"
#include "constants.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <mutex>

namespace qc {
// Returns the short name of preset i, for the menu.
const char *Membrane::presetName(int i) {
    static const char *n[] = {"Random lipids (self-assembly)", "Flat membrane", "Vesicle (protocell)",
                              "Two vesicles"};
    return n[i];
}

// Returns the explanation of preset i.
const char *Membrane::presetInfo(int i) {
    static const char *n[] = {
        "The lipids start at random positions. They make small groups, then discs, then a closed membrane.",
        "A double layer of lipids. It is a fluid: the lipids move, but they stay in the layer.",
        "A closed bubble of membrane. All cells have this wall. It holds the contents of the cell.",
        "Two bubbles near each other. They can touch, stick and sometimes join."};
    return n[i];
}

// Builds preset p with n lipids. seed selects the random start state.
// It ends with a short run at a small time step.
void Membrane::reset(int p, int n, uint64_t seed) {
    preset = p;
    s = {};
    dirty = true;
    Rng g{seed * 77 + 1};
    // Adds one lipid: a head bead at head and two tail beads along dir, 0.95 sigma apart.
    // The start velocities are thermal (mass 1).
    auto lipid = [&](vec3 head, vec3 dir) {
        for (int b = 0; b < 3; ++b) {
            s.r.push_back(head + dir * (0.95f * b));
            s.v.push_back(vec3(g.normal(), g.normal(), g.normal()) * std::sqrt(kT));
        }
    };
    // Adds a vesicle with centre c: two layers of lipids with the tails toward each other.
    auto sphere = [&](vec3 c, int count) { // Fibonacci points on the outer and the inner layer
        // area per lipid = 1.2 sigma^2; the head of the outer layer is at R + 2.4 and the inner head at R
        // - 2.4
        float R = std::sqrt(std::max(0.f, count * 1.2f / (8 * float(k::pi)) - 5.76f * 0.25f));
        R = std::max(R, 3.2f);
        float ro = R + 2.4f, ri = R - 2.4f;
        // no is the number of lipids in the outer layer. It gets more, because its area is larger.
        int no = int(count * (R + 1) * (R + 1) / ((R + 1) * (R + 1) + (R - 1) * (R - 1)));
        // Each layer is a Fibonacci spiral (2.399963 rad is the golden angle), which spreads the
        // points evenly on a sphere.
        for (int i = 0; i < count; ++i) {
            bool out = i < no;
            int k2 = out ? i : i - no, m = out ? no : count - no;
            float z = 1 - 2 * (k2 + .5f) / m, a = k2 * 2.399963f, q = std::sqrt(1 - z * z);
            vec3 d(q * std::cos(a), q * std::sin(a), z);
            lipid(c + d * (out ? ro : ri), out ? -d : d);
        }
    };
    // Random lipids: the box size gives 0.022 lipids per sigma^3.
    if (p == 0) {
        box = std::cbrt(n / 0.022f);
        for (int i = 0; i < n; ++i)
            lipid(vec3(g.range(-.5, .5), g.range(-.5, .5), g.range(-.5, .5)) * box, vec3(g.direction()));
    } else if (p == 1) {
        // Flat membrane: two square layers in the xy plane, with a spacing of 1.095 sigma.
        int side = int(std::sqrt(n / 2.0));
        float a = 1.095f;
        box = std::max(side * a, 18.f);
        for (int l = 0; l < 2; ++l)
            for (int i = 0; i < side * side; ++i)
                lipid(
                    vec3((i % side - side / 2 + .5f) * a, (i / side - side / 2 + .5f) * a, l ? 2.5f : -2.5f),
                    vec3(0, 0, l ? -1 : 1));
    } else if (p == 2) {
        // Vesicle: the box has space around the bubble.
        sphere(vec3(0), n);
        float m = 0;
        for (auto &r : s.r) m = std::max(m, glm::length(r));
        box = 2 * m + 10;
    } else {
        // Two vesicles: build one as a test to get its radius R. Then put two side by side. Each one gets n
        // lipids. With 450 lipids or less, there is no space inside, and the bubble loses its shape.
        Membrane t;
        t.reset(2, n, seed);
        float R = (t.box - 10) / 2;
        box = 4 * R + 10;
        sphere(vec3(-R - .6f, 0, 0), n);
        sphere(vec3(R + .6f, 0, 0), n);
    }
    f.clear();
    // Run 400 steps with a very small time step.
    float keep = dt;
    dt = 0.001f;
    step(400);
    dt = keep;
    s.time = 0; // a soft start removes bad contacts
}

// Builds the neighbour list (Verlet list with a cell grid). nb[i] holds the beads j > i that
// are near bead i. A full search over all pairs is too slow.
void Membrane::cells() {
    int n = int(s.r.size());
    // rl = tail interaction range (2^(1/6) + wc) plus a skin of 0.5.
    const float rl = 1.1225f + wc + 0.5f;
    // Keep the old list while no bead moved more than 0.25, which is half of the skin.
    if (!dirty && at.size() == s.r.size()) {
        float m = 0;
        for (int i = 0; i < n; ++i) {
            vec3 d = s.r[i] - at[i];
            m = std::max(m, glm::dot(d, d));
        }
        if (m < 0.0625f) return;
    }
    dirty = false;
    at = s.r;
    nb.resize(n);
    // c is the number of cells on each side. A cell is not smaller than rl.
    int c = std::max(1, int(box / rl));
    std::vector<std::vector<int>> grid(c * c * c);
    std::vector<glm::ivec3> id(n);
    for (int i = 0; i < n; ++i) {
        // u is the position as a fraction of the box, moved into 0..1.
        vec3 u = s.r[i] / box + .5f;
        u -= glm::floor(u);
        id[i] = glm::min(glm::ivec3(u * float(c)), c - 1);
        grid[(id[i].z * c + id[i].y) * c + id[i].x].push_back(i);
    }
    parallelFor(
        n,
        [&](int b, int e) {
            for (int i = b; i < e; ++i) {
                // Search the cell of the bead and the 26 cells around it.
                nb[i].clear();
                for (int z = -1; z < 2; ++z)
                    for (int y = -1; y < 2; ++y)
                        for (int x = -1; x < 2; ++x) {
                            // With fewer than 3 cells, do not visit the same cell two times.
                            if (c < 3 && (x + 1 >= c || y + 1 >= c || z + 1 >= c)) continue;
                            glm::ivec3 w = (id[i] + glm::ivec3(x, y, z) + c) % c;
                            for (int j : grid[(w.z * c + w.y) * c + w.x]) {
                                if (j <= i) continue;
                                // Bead 0 of each lipid is the head. tt is true for two tail beads,
                                // which have a longer range.
                                bool tt = i % 3 && j % 3;
                                float R = tt ? rl : 1.65f;
                                vec3 d = wrap(s.r[j] - s.r[i]);
                                if (glm::dot(d, d) < R * R) nb[i].push_back(j);
                            }
                        }
            }
        },
        128);
}

// Calculates the force on each bead: pair forces, then in each lipid two bonds and one spring
// that keeps it straight.
void Membrane::forces() {
    cells();
    int n = int(s.r.size());
    f.assign(n, vec3(0));
    std::mutex m;
    // cr = 2^(1/6): the distance where the Lennard-Jones force is zero.
    const float cr = 1.122462f;
    parallelFor(
        n,
        [&](int b, int e) {
            // Each part adds into its own array g, because one pair changes two beads. A lock then adds
            // g to f.
            std::vector<vec3> g(n, vec3(0));
            for (int i = b; i < e; ++i) {
                for (int j : nb[i]) {
                    vec3 d = wrap(s.r[j] - s.r[i]);
                    float r2 = std::max(glm::dot(d, d), 0.25f);
                    bool tt = i % 3 && j % 3;
                    // Pairs with a head bead are 0.95 sigma in size. Head pairs only repel.
                    float sg = tt ? 1.f : .95f, rc = cr * sg;
                    if (r2 > (rc + wc) * (rc + wc) || (!tt && r2 > rc * rc)) continue;
                    float r = std::sqrt(r2), dE = 0;
                    // WCA potential (Lennard-Jones cut at its minimum): dE is dV/dr.
                    // Between rc and rc + wc, tails have the potential -cos^2(pi (r - rc) / (2 wc)).
                    if (r < rc) {
                        float u = sg * sg / r2, u6 = u * u * u;
                        dE = 4 * (-12 * u6 * u6 + 6 * u6) / r;
                    } // hard core (WCA)
                    else if (tt) {
                        float a = float(k::pi) * (r - rc) / (2 * wc);
                        dE = std::sin(2 * a) * float(k::pi) / (2 * wc);
                    } // tail attraction: -cos^2
                    vec3 F = d * (dE / r);
                    g[i] += F;
                    g[j] -= F;
                }
                // FENE bond between neighbour beads: stiffness 30, maximum length 1.5 sigma.
                if (i % 3 != 2) {
                    vec3 d = wrap(s.r[i + 1] - s.r[i]);
                    float r2 = std::min(glm::dot(d, d), 2.2f);
                    vec3 F = d * (30 / (1 - r2 / 2.25f));
                    g[i] += F;
                    g[i + 1] -= F;
                } // FENE bond
                // A spring of length 4 sigma between the head and the last tail bead.
                if (i % 3 == 0) {
                    vec3 d = wrap(s.r[i + 2] - s.r[i]);
                    float r = std::max(glm::length(d), 0.1f);
                    vec3 F = d * (10 * (r - 4) / r);
                    g[i] += F;
                    g[i + 2] -= F;
                } // makes the lipid straight
            }
            std::lock_guard l(m);
            for (int i = 0; i < n; ++i) f[i] += g[i];
        },
        256);
}

// Moves the membrane forward by count steps. It uses the BAOAB method for Langevin dynamics:
// half kick, half drift, friction and noise, half drift, half kick.
void Membrane::step(int count) {
    int n = int(s.r.size());
    if (f.size() != s.r.size()) forces();
    for (int c = 0; c < count; ++c) {
        // Friction rate 1: c1 is the part of the velocity that stays. c2 is the noise that keeps the
        // temperature at kT.
        float c1 = std::exp(-dt), c2 = std::sqrt(kT * (1 - c1 * c1));
        parallelFor(
            n,
            [&](int b, int e) {
                for (int i = b; i < e; ++i) {
                    Rng g{hash64(s.steps * 1000003ull + i)};
                    vec3 v = s.v[i] + 0.5f * dt * f[i];
                    s.r[i] += .5f * dt * v;
                    v = c1 * v + c2 * vec3(g.normal(), g.normal(), g.normal());
                    // A speed limit keeps the run stable.
                    float q = glm::length(v);
                    if (q > 12) v *= 12 / q;
                    s.r[i] += .5f * dt * v;
                    s.v[i] = v;
                }
            },
            256);
        forces();
        for (int i = 0; i < n; ++i) s.v[i] += .5f * dt * f[i];
        s.time += dt;
        ++s.steps;
        // Move each lipid that left the box to the other side. All 3 beads move together.
        // The jump makes the neighbour list invalid.
        if (s.steps % 500 == 0) {
            for (int i = 0; i < n; i += 3) {
                vec3 o = -box * glm::floor(s.r[i] / box + .5f);
                if (o != vec3(0))
                    for (int q = 0; q < 3; ++q) s.r[i + q] += o;
            }
            dirty = true;
        }
    }
}

// Counts the groups of lipids with the union-find method. Two lipids are in one group if two of
// their tail beads are nearer than 1.5 sigma. big gets the size of the largest group.
int Membrane::clusters(int *big) const {
    int n = int(s.r.size()) / 3;
    std::vector<int> root(n);
    for (int i = 0; i < n; ++i) root[i] = i;
    // Returns the root of x, and makes the path shorter for the next search (path halving).
    auto find = [&](int x) {
        while (root[x] != x) x = root[x] = root[root[x]];
        return x;
    };
    for (int i = 0; i < int(nb.size()) && i < int(s.r.size()); ++i)
        if (i % 3)
            for (int j : nb[i])
                if (j % 3) {
                    vec3 d = wrap(s.r[j] - s.r[i]);
                    if (glm::dot(d, d) < 2.25f) root[find(i / 3)] = find(j / 3);
                }
    std::vector<int> size(n, 0);
    for (int i = 0; i < n; ++i) ++size[find(i)];
    int c = 0, m = 0;
    for (int x : size)
        if (x) ++c, m = std::max(m, x);
    if (big) *big = m;
    return c;
}

// Returns the mean of P2(cos) = 1.5 cos^2 - 0.5 for the axes of near lipids.
// 1 = parallel axes, 0 = random directions.
float Membrane::order() const {
    double a = 0;
    int c = 0;
    for (int i = 0; i + 2 < int(s.r.size()) && i / 3 * 3 < int(nb.size()); i += 3) {
        // The axis of a lipid goes from the head to the last tail bead.
        vec3 u = glm::normalize(wrap(s.r[i + 2] - s.r[i]));
        for (int j : nb[i + 2]) {
            int b = j / 3 * 3;
            if (b == i) continue;
            vec3 w = glm::normalize(wrap(s.r[b + 2] - s.r[b]));
            double q = glm::dot(u, w);
            a += 1.5 * q * q - .5;
            ++c;
        }
    }
    return c ? float(a / c) : 0;
}

// Kinetic temperature kT = <v^2> / 3 for mass 1.
double Membrane::temperature() const {
    double e = 0;
    for (auto &v : s.v) e += glm::dot(v, v);
    return e / (3.0 * std::max<size_t>(1, s.v.size()));
}

// Makes a population of pop random sequences and a random master sequence (target).
void Evolution::reset(int pop, uint64_t seed) {
    s = {};
    s.rng = seed * 991 + 5;
    Rng g{s.rng};
    target = hash64(seed + 42);
    s.genome.resize(pop);
    for (auto &x : s.genome) x = hash64(g.s++ * 7 + 11);
    s.rng = g.s;
}

// Counts the letters of g that are the same as in the master sequence.
int Evolution::matches(uint64_t g) const {
    uint64_t d = g ^ target;
    // After XOR, a letter is different if one of its 2 bits is 1. Collect this in the low bit.
    d = (d | d >> 1) & 0x5555555555555555ull;
    return L - std::popcount(d);
} // 2 bits for each letter

// Copy rate of a sequence: exp(selection (matches - L) / 4). The master sequence has 1.
double Evolution::fitness(uint64_t g) const { return std::exp(selection * (matches(g) - L) / 4.0); }

// Returns the error threshold, as a mutation probability for each letter and each copy.
double Evolution::errorThreshold() const {
    return selection / 4.0;
} // u_c = ln(advantage of one letter) for this landscape

// Turns a genome into a string of RNA letters. Each letter uses 2 bits.
std::string Evolution::text(uint64_t g) {
    std::string t;
    for (int i = 0; i < L; ++i) t += "AUGC"[g >> (2 * i) & 3];
    return t;
}

// Makes the next generation from the current population, then records the statistics.
void Evolution::step() { // Wright-Fisher: each child selects a parent with a probability proportional to its
                         // fitness
    int n = int(s.genome.size());
    if (!n) return;
    // cum holds the running sum of fitness.
    std::vector<double> cum(n);
    double t = 0;
    for (int i = 0; i < n; ++i) cum[i] = t += fitness(s.genome[i]);
    Rng g{hash64(s.rng++)};
    std::vector<uint64_t> next(n);
    double m = 0, b = 0;
    for (auto &x : next) {
        // A random point in the total fitness selects the parent. A binary search finds it
        // (roulette wheel selection).
        x = s.genome[std::min<size_t>(n - 1, std::lower_bound(cum.begin(), cum.end(), g.uniform() * t) -
                                                 cum.begin())];
        // Point mutations: XOR with 1, 2 or 3 always gives a different letter.
        for (int i = 0; i < L; ++i)
            if (g.uniform() < mutation) x ^= uint64_t(1 + int(g.uniform() * 3)) << (2 * i);
        // The statistics use the fraction of correct letters.
        double q = matches(x) / double(L);
        m += q;
        b = std::max(b, q);
    }
    s.genome.swap(next);
    // Diversity: the fraction of different sequences in the population.
    auto sorted = s.genome;
    std::sort(sorted.begin(), sorted.end());
    auto d = std::unique(sorted.begin(), sorted.end()) - sorted.begin();
    s.meanFit.push_back(float(m / n));
    s.bestFit.push_back(float(b));
    s.diversity.push_back(float(d) / n);
    s.generation += 1;
}

// G times one solar mass in au^3 / year^2, and the mass of the Earth in solar masses.
static constexpr double GM = 4 * k::pi * k::pi, ME = k::Mearth / k::Msun;

// Returns the radius of a body in au, from its mass m (solar masses) and ice fraction.
// The density mixes rock (3300 kg/m^3) and ice (1300 kg/m^3).
static float bodyRadius(double m, float ice) {
    double rho = 3300 * (1 - ice) + 1300 * ice;
    // Heavier bodies compress more. The increase stops at one Earth mass.
    rho *= 1 + 0.67 * std::min(1.0, m / ME);
    return float(std::cbrt(3 * m * k::Msun / (4 * k::pi * rho)) / (k::au_km * 1000));
}

// Makes a disc of n small bodies on almost circular orbits between inner and outer (au).
// The total mass is discMass Earth masses.
void Accretion::reset(int n, uint64_t seed) {
    s = {};
    Rng g{seed * 13 + 3};
    std::vector<double> w;
    double total = 0;
    for (int i = 0; i < n; ++i) { // surface density ~ r^-1.5 (minimum-mass solar nebula), four times more
                                  // solids beyond the snow line
        // A uniform value of sqrt(r) gives the r^-1.5 profile. snow is the distance of the snow line.
        // e is the size of the random part of position and velocity.
        double r = std::pow(std::sqrt(inner) + g.uniform() * (std::sqrt(outer) - std::sqrt(inner)), 2),
               snow = 2.7 * starMass, a = g.range(0, 2 * k::pi), e = 0.01;
        bool icy = r > snow;
        // Speed of a circular orbit: v = sqrt(GM / r).
        double v = std::sqrt(GM * starMass / r);
        P p;
        p.r = {r * cos(a), r * sin(a), r * e * g.normal() * .5};
        p.v = dvec3(-sin(a), cos(a), 0) * v + v * e * dvec3(g.normal(), g.normal(), g.normal() * .5);
        p.ice = icy ? 0.75f : 0.f;
        // Relative masses. The loop below scales them to the disc mass.
        p.m = icy ? 4 : 1;
        p.count = 1;
        total += p.m;
        s.p.push_back(p);
    }
    for (auto &p : s.p) {
        p.m *= discMass * ME / total;
        p.radius = bodyRadius(p.m, p.ice);
    }
    acc.clear();
}

// Calculates the acceleration of each body from the star and all other bodies (au / year^2).
// If hit is not null, it also collects the pairs that touch. The star stays at the origin.
void Accretion::accel(std::vector<dvec3> &a, std::vector<std::pair<int, int>> *hit) const {
    int n = int(s.p.size());
    a.assign(n, dvec3(0));
    std::mutex m;
    double F = sizeFactor;
    parallelFor(
        n,
        [&](int b, int e) {
            std::vector<std::pair<int, int>> h;
            for (int i = b; i < e; ++i) {
                dvec3 q = s.p[i].r, u(0);
                double r2 = glm::dot(q, q) + 1e-6;
                u = -q * (GM * starMass / (r2 * std::sqrt(r2)));
                for (int j = 0; j < n; ++j) {
                    if (j == i) continue;
                    dvec3 d = s.p[j].r - q;
                    // R is the collision distance. sizeFactor makes the bodies larger,
                    // thus collisions occur in a short run.
                    double R = (s.p[i].radius + s.p[j].radius) * F, x = glm::dot(d, d);
                    if (hit && j > i && x < R * R) h.push_back({i, j});
                    // Softening: this prevents a very large force in a close pass.
                    x += R * R * 0.25;
                    u += d * (GM * s.p[j].m / (x * std::sqrt(x)));
                }
                a[i] = u;
            }
            if (!h.empty()) {
                // The lock protects the shared list of pairs.
                std::lock_guard l(m);
                hit->insert(hit->end(), h.begin(), h.end());
            }
        },
        32);
}

// Moves the disc forward by count steps of dt (years). It uses the leapfrog method
// (kick, drift, kick), then merges the bodies that touch.
void Accretion::step(int count) {
    if (acc.size() != s.p.size()) accel(acc, nullptr);
    std::vector<std::pair<int, int>> hit;
    for (int c = 0; c < count; ++c) { // leapfrog: symplectic, thus the energy does not drift
        for (size_t i = 0; i < s.p.size(); ++i) {
            s.p[i].v += .5 * dt * acc[i];
            s.p[i].r += dt * s.p[i].v;
        }
        hit.clear();
        accel(acc, &hit);
        for (size_t i = 0; i < s.p.size(); ++i) {
            s.p[i].v += .5 * dt * acc[i];
            // Gas drag: pull the velocity toward a circular orbit in the disc plane. The effect is less
            // at a large distance.
            if (gasDrag > 0) {
                auto &p = s.p[i];
                double r = std::hypot(p.r.x, p.r.y);
                dvec3 vk = dvec3(-p.r.y, p.r.x, 0) / r * std::sqrt(GM * starMass / r);
                p.v += (vk - p.v) * std::min(.1, gasDrag * dt / std::pow(r, 1.5));
            }
        }
        s.time += dt;
        // A body that left the disc must go also when there is no collision in this step.
        bool gone = false;
        for (auto &p : s.p) {
            double r = glm::length(p.r);
            gone |= r > 200 || r < 0.02;
        }
        if (hit.empty() && !gone) continue;
        // The threads add pairs in random order. The sort makes the result the same in each run.
        std::sort(hit.begin(), hit.end());
        std::vector<char> dead(s.p.size(), 0);
        for (auto [i, j] : hit) {
            if (dead[i] || dead[j]) continue;
            auto &a = s.p[i], &b = s.p[j];
            double M = a.m + b.m;
            // Perfect merge: the new body is at the centre of mass and keeps the total momentum.
            a.r = (a.r * a.m + b.r * b.m) / M;
            a.v = (a.v * a.m + b.v * b.m) / M;
            a.ice = float((a.ice * a.m + b.ice * b.m) / M);
            a.m = M;
            a.count += b.count;
            a.radius = bodyRadius(M, a.ice);
            dead[j] = 1;
        }
        // Compact the list. Remove merged bodies, and bodies beyond 200 au or inside 0.02 au.
        size_t w = 0;
        for (size_t i = 0; i < s.p.size(); ++i) {
            double r = glm::length(s.p[i].r);
            if (dead[i] || r > 200 || r < 0.02) continue;
            s.p[w++] = s.p[i];
        }
        s.p.resize(w);
        // The bodies changed, thus calculate the accelerations again.
        accel(acc, nullptr);
    }
}

// Total energy: kinetic, plus potential with the star and between each pair of bodies.
double Accretion::energy() const {
    double e = 0;
    for (size_t i = 0; i < s.p.size(); ++i) {
        auto &p = s.p[i];
        e += p.m * (.5 * glm::dot(p.v, p.v) - GM * starMass / glm::length(p.r));
        for (size_t j = i + 1; j < s.p.size(); ++j) e -= GM * p.m * s.p[j].m / glm::distance(p.r, s.p[j].r);
    }
    return e;
}

// Total momentum of the bodies (without the star).
dvec3 Accretion::momentum() const {
    dvec3 m(0);
    for (auto &p : s.p) m += p.m * p.v;
    return m;
}

// Counts the bodies with more than 0.05 Earth masses. A body that is still in its start state is not a
// planet, also if it is heavy.
int Accretion::planets() const {
    int n = 0;
    for (auto &p : s.p)
        if (p.m > 0.05 * ME && p.count > 2) ++n;
    return n;
}
} // namespace qc
