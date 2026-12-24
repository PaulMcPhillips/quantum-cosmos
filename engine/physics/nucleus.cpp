#include "nucleus.h"
#include "../core/constants.h"
#include <algorithm>
#include <cmath>

namespace qc {
// Mean mass of a nucleon, and e^2 / (4 pi eps0).
static constexpr double mass = 938.92, e2 = 1.43996; // MeV/c^2; MeV fm

// Reid soft-core nuclear potential between two nucleons, in MeV. r is in fm.
// It is a sum of three Yukawa terms exp(-x)/x with x = 0.7 r. The core repels, the outer part attracts.
double Nucleus::potential(double r) {
    double x = 0.7 * std::max(r, 0.3);
    return (-10.463 * exp(-x) - 1650.6 * exp(-4 * x) + 6484.2 * exp(-7 * x)) / x;
}

// Two nucleons cannot be in the same quantum state (Pauli principle). Classical particles do not know this
// rule, and a nucleus would collapse to 1/3 of its size. A "Pauli potential" (Gaussian repulsion, as in
// quantum molecular dynamics) corrects this. Its two constants are fitted to the measured radii of C-12,
// Fe-56 and Pb-208, thus the radii are not predictions.
double Nucleus::effective(double r) { return potential(r) + 600 * exp(-(r * r) / (.91 * .91)); }

// Returns dV/dr of the effective potential (MeV/fm), by a central difference.
// r has a lower limit, thus the value stays finite.
static double slope(double r) {
    r = std::max(r, .45);
    double h = 1e-4;
    return (Nucleus::effective(r + h) - Nucleus::effective(r - h)) / (2 * h);
}

// Height of the Coulomb barrier, in MeV: e^2 z1 z2 / R.
// R is the distance where the two nuclei touch, in fm, from their mass numbers a1 and a2.
double Nucleus::coulombBarrier(int z1, int a1, int z2, int a2) {
    return e2 * z1 * z2 / (1.2 * (std::cbrt(a1) + std::cbrt(a2)) + 0.8);
}

// Probability that two nuclei tunnel through the Coulomb barrier at the energy E (MeV).
// Above the barrier the result is 1.
double Nucleus::tunnelProbability(int z1, int a1, int z2, int a2, double E) {
    double B = coulombBarrier(z1, a1, z2, a2);
    if (E >= B) return 1;
    // mu is the reduced mass. eta is the Sommerfeld parameter (197.327 MeV fm = hbar c).
    // The result is the Gamow factor in the WKB approximation.
    double mu = mass * a1 * a2 / (a1 + a2), x = E / B, eta = e2 / 197.327 * z1 * z2 * std::sqrt(mu / (2 * E));
    return exp(-2 * eta * 2 * (std::acos(std::sqrt(x)) - std::sqrt(x * (1 - x))));
} // WKB integral

// Counts the protons. Each entry of s.proton is 0 or 1.
int Nucleus::protons() const {
    int c = 0;
    for (char p : s.proton) c += p;
    return c;
}

// All nucleons that are not protons are neutrons.
int Nucleus::neutrons() const { return int(s.proton.size()) - protons(); }

// Returns the name of the current nucleus, for example "Carbon-12".
std::string Nucleus::label() const {
    int z = protons(), a = int(s.proton.size());
    if (!a) return "empty";
    if (!z) return a == 1 ? "neutron" : std::to_string(a) + " neutrons";
    return data->elements[std::min(z, 118) - 1].name + "-" + std::to_string(a);
}

// The name and the centre of one of the two nuclei that fly to each other.
std::string Nucleus::label(int group, dvec3 &at) const {
    int z = 0, n = 0;
    at = dvec3(0);
    for (size_t i = 0; i < s.r.size(); ++i) {
        if (s.group[i] != group) continue;
        at += s.r[i];
        ++(s.proton[i] ? z : n);
    }
    if (z + n > 0) at /= double(z + n);
    return z > 0 ? data->elements[z - 1].name + "-" + std::to_string(z + n) : "neutrons";
}

// Adds a line to the event log. The log keeps the last 100 lines.
void Nucleus::note(const std::string &t) {
    log.push_back(t);
    if (log.size() > 100) log.erase(log.begin());
}

// Adds z protons and n neutrons to the state, as a ball at c with velocity v.
// The radius is 1.15 A^(1/3) fm, with A the number of nucleons.
static void
ball(Nucleus::State &s, int z, int n, dvec3 c, dvec3 v, int group,
     uint64_t seed) { // mix the protons and the neutrons, then put them in a ball of the correct radius
    Rng g{seed};
    int A = z + n;
    std::vector<char> kind(A, 0);
    for (int i = 0; i < z; ++i) kind[i] = 1;
    // Fisher-Yates shuffle.
    for (int i = A - 1; i > 0; --i) std::swap(kind[i], kind[int(g.uniform() * (i + 1))]);
    double R = 1.15 * std::cbrt(A);
    for (int i = 0; i < A; ++i) {
        // Directions on a Fibonacci spiral (2.39996 rad is the golden angle) cover the sphere evenly.
        // The cube root of a random number gives an even density through the volume.
        double y = 1 - 2 * (i + .5) / A, a = i * 2.39996, q = std::sqrt(1 - y * y),
               r = A == 1 ? 0 : R * std::cbrt(g.uniform() * .9 + .05);
        s.r.push_back(c + r * dvec3(q * cos(a), q * sin(a), y));
        s.v.push_back(v);
        s.proton.push_back(kind[i]);
        s.group.push_back(group);
    }
}

// Builds a new nucleus with z protons and n neutrons.
// It then lets the nucleus settle with strong damping and no random kicks.
void Nucleus::set(int z, int n) {
    s = {};
    ball(s, z, n, {0, 0, 0}, {0, 0, 0}, 0, z * 1000 + n + 1);
    // Keep the user settings, and restore them after the relaxation.
    double j = jitter, d = damping, t = dt;
    jitter = 0;
    damping = .3;
    dt = .05;
    step(1500);
    jitter = j;
    damping = d;
    dt = t;
    s.time = 0;
    s.rays.clear();
}

// Sets up a head-on collision along the x axis. E is the energy in the centre-of-mass frame,
// in MeV, when the two nuclei are far apart.
void Nucleus::collide(int z1, int n1, int z2, int n2, double E) {
    State a, b;
    double A1 = z1 + n1, A2 = z2 + n2;
    set(z1, n1);
    a = s;
    set(z2, n2);
    b = s;
    s = {};
    // D is the start distance. The Coulomb repulsion has already used part of E at this distance.
    // v is the relative speed (units of c), from Ek = mu v^2 / 2.
    double mu = mass * A1 * A2 / (A1 + A2), D = 9 + 1.2 * (std::cbrt(A1) + std::cbrt(A2)),
           Ek = std::max(E - e2 * z1 * z2 / D, .01), v = std::sqrt(2 * Ek / mu);
    // Moves a relaxed nucleus to position x with speed vx, as group g.
    auto put = [&](State &o, double x, double vx, int g) {
        dvec3 c(0);
        for (auto &r : o.r) c += r / double(o.r.size());
        for (size_t i = 0; i < o.r.size(); ++i) {
            s.r.push_back(o.r[i] - c + dvec3(x, 0, 0));
            s.v.push_back({vx, 0, 0});
            s.proton.push_back(o.proton[i]);
            s.group.push_back(g);
        }
    };
    // Positions and speeds are in inverse proportion to mass. The total momentum is zero.
    put(a, -D * A2 / (A1 + A2), v * A2 / (A1 + A2), 0);
    put(b, D * A1 / (A1 + A2), -v * A1 / (A1 + A2), 1);
    s.flying = true;
    s.rare = z1 == 1 && z2 == 1 && n1 + n2 == 0;
    // An empty f makes step() calculate the forces again.
    f.clear();
    note("Collision at " + std::to_string(E).substr(0, 5) + " MeV");
}

// The fusion reactions of the collider, from the lightest to the heaviest nuclei. The energies are near to
// the Coulomb barrier.
const std::vector<Nucleus::Reaction> &Nucleus::reactions() {
    static const std::vector<Reaction> list{{"D + T > He-4 + n", 1, 1, 1, 2, .6, 2, 2},
                                            {"H + H (first step in the Sun)", 1, 0, 1, 0, .7, 1, 1},
                                            {"He-3 + He-3 > He-4 + 2 H", 2, 1, 2, 1, 1.9, 2, 2},
                                            {"He-4 + C-12 > O-16", 2, 2, 6, 6, 4, 8, 8},
                                            {"C-12 + C-12 > Mg-24", 6, 6, 6, 6, 9, 12, 12},
                                            {"Si-28 + Si-28 > Ni-56", 14, 14, 14, 14, 33, 28, 28}};
    return list;
}

// Fires one new proton or neutron at the nucleus from a random direction.
void Nucleus::add(bool p) {
    Rng g{hash64(s.steps + s.r.size() * 31)};
    dvec3 d = g.direction();
    double R = 1.2 * std::cbrt(s.r.size() + 1.) + 3;
    s.r.push_back(d * R);
    s.v.push_back(d * -.12);
    s.proton.push_back(p);
    s.group.push_back(0);
    f.clear();
}

// Removes the proton or neutron that is farthest from the origin.
// It flies away as a ray.
void Nucleus::remove(bool p) {
    int best = -1;
    double R = -1;
    for (int i = 0; i < int(s.r.size()); ++i)
        if (bool(s.proton[i]) == p && glm::length(s.r[i]) > R) {
            R = glm::length(s.r[i]);
            best = i;
        }
    if (best < 0) return;
    // The small offset prevents the normalisation of a zero vector.
    dvec3 d = glm::normalize(s.r[best] + dvec3(1e-6));
    s.rays.push_back({s.r[best], d * .3, p ? FreeProton : FreeNeutron});
    s.r.erase(s.r.begin() + best);
    s.v.erase(s.v.begin() + best);
    s.proton.erase(s.proton.begin() + best);
    s.group.erase(s.group.begin() + best);
    f.clear();
}

// Does one decay of the type that AtomData::decayMode gives.
// It emits the particles as rays and writes the event to the log.
void Nucleus::decay() {
    int z = protons(), n = neutrons();
    // Hydrogen-1 does not decay.
    if (z + n < 2 && z == 1) return;
    std::string mode = data->decayMode(z, n), before = label();
    Rng g{hash64(s.steps + 99)};
    dvec3 d = g.direction();
    // Changes the first nucleon of one type into the other type (beta decay).
    // Returns its position.
    auto flip = [&](bool from) {
        for (size_t i = 0; i < s.r.size(); ++i)
            if (bool(s.proton[i]) == from) {
                s.proton[i] = !from;
                return s.r[i];
            }
        return dvec3(0);
    };
    if (mode.starts_with("beta-")) {
        dvec3 at = flip(false);
        s.rays.push_back({at, d * .9, Electron});
        s.rays.push_back({at, g.direction(), Neutrino});
    } else if (mode.starts_with("beta+")) {
        dvec3 at = flip(true);
        s.rays.push_back({at, d * .9, Positron});
        s.rays.push_back({at, g.direction(), Neutrino});
    } else if (mode.starts_with("neutron"))
        remove(false);
    else if (mode.starts_with("proton"))
        remove(true);
    else if (mode.starts_with("two protons") || mode.starts_with("two neutrons"))
        for (int q = 0; q < 2; ++q) remove(mode.starts_with("two protons"));
    else if (mode.starts_with("alpha") || mode.starts_with("splits")) {
        // Remove 2 protons and 2 neutrons. Then delete the 4 free rays and add one alpha particle
        // in their place.
        for (int q = 0; q < 4; ++q) remove(q < 2);
        s.rays.resize(s.rays.size() - 4);
        s.rays.push_back({d * 1.2 * std::cbrt(z + n), d * .07, Alpha});
    } else if (mode == "not bound")
        remove(z > n); // too many particles of one type: one of them leaves immediately
    else
        return;
    // In this model, each decay that is not beta also emits a gamma ray.
    if (mode.find("beta") == std::string::npos) s.rays.push_back({dvec3(0), g.direction(), Gamma});
    note(before + ": " + mode + " > " + label());
}

// Calculates the force on each nucleon from all pairs, in MeV/fm.
// Newton's third law gives the force on both nucleons at the same time.
void Nucleus::forces() {
    int n = int(s.r.size());
    f.assign(n, dvec3(0));
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j) {
            dvec3 d = s.r[j] - s.r[i];
            // The nuclear force acts only below 6 fm. Pairs of the same type get 92% of the strength,
            // thus a proton and a neutron attract each other more.
            double r = std::max(glm::length(d), .2),
                   dE = r < 6 ? slope(r) * (s.proton[i] == s.proton[j] ? .92 : 1) : 0;
            // Coulomb repulsion of two protons. Below 1 fm it stays constant.
            if (s.proton[i] && s.proton[j]) dE -= e2 / std::max(r * r, 1.);
            // A limit on the force keeps the integration stable.
            dE = std::clamp(dE, -400., 120.);
            dvec3 F = d * (dE / r);
            f[i] += F;
            f[j] -= F;
        }
}

// Moves the nucleons forward by count steps of dt (fm/c).
// It uses the velocity Verlet method, then a Langevin thermostat.
void Nucleus::step(int count) {
    int n = int(s.r.size());
    if (f.size() != size_t(n)) forces();
    for (int c = 0; c < count; ++c) {
        for (int i = 0; i < n; ++i) {
            // First half kick, then the drift. The speed limit is 0.5 c.
            s.v[i] += .5 * dt * f[i] / mass;
            double q = glm::length(s.v[i]);
            if (q > .5) s.v[i] *= .5 / q;
            s.r[i] += dt * s.v[i];
        }
        forces();
        // During a collision, c0, v0 and c1, v1 collect the sums for the two nuclei.
        // a0 and a1 count their nucleons.
        bool two = s.flying;
        dvec3 c0(0), c1(0), v0(0), v1(0);
        int a0 = 0, a1 = 0;
        if (two)
            for (int i = 0; i < n; ++i)
                if (s.group[i])
                    c1 += s.r[i], v1 += s.v[i], ++a1;
                else
                    c0 += s.r[i], v0 += s.v[i], ++a0;
        // c_ is the part of the velocity that stays after damping. h is the size of the random kick.
        // jitter is the temperature of the heat bath, in MeV.
        double c_ = exp(-damping * dt),
               h = std::sqrt((1 - c_ * c_) * jitter /
                             mass); // heat bath: it imitates the zero-point motion of the nucleons
        // The random kicks. A new seed for each step and nucleon gives the same result in each run.
        // k0 and k1 are the sums of the kicks for each nucleus.
        kick.resize(n);
        dvec3 k0(0), k1(0);
        for (int i = 0; i < n; ++i) {
            Rng g{hash64(s.steps * 4099 + i)};
            kick[i] = h * dvec3(g.normal(), g.normal(), g.normal());
            (two && s.group[i] ? k1 : k0) += kick[i];
        }
        for (int i = 0; i < n; ++i) {
            s.v[i] += .5 * dt * f[i] / mass;
            // The thermostat acts on the velocity relative to the mean of the nucleus. It does not slow down
            // or push the flight of a whole nucleus. Thus the mean of all kicks must be zero.
            const bool second = two && s.group[i];
            const dvec3 mean = two ? (second ? v1 / double(a1) : v0 / double(a0)) : dvec3(0);
            const dvec3 push = second ? k1 / double(a1) : k0 / double(two ? a0 : n);
            s.v[i] = mean + (s.v[i] - mean) * c_ + kick[i] - push;
        }
        if (two) {
            double D = glm::distance(c0 / double(a0), c1 / double(a1)),
                   touch = 1.15 * (std::cbrt(a0) + std::cbrt(a1)) + .9;
            // The nuclei touch and become one. Remove the motion of the whole, and keep 30% of each
            // velocity. This imitates the loss of energy inside the nucleus.
            if (D < touch) {
                s.flying = false;
                s.touch = s.time;
                for (auto &g : s.group) g = 0;
                dvec3 vm(0), cm(0);
                for (int i = 0; i < n; ++i) vm += s.v[i] / double(n), cm += s.r[i] / double(n);
                for (auto &v : s.v) v = (v - vm) * .3;
                for (auto &r : s.r) r -= cm;
                note("The nuclei join: " + label());
            }
        } else if (s.steps % 50 == 0 && n) {
            // At intervals, move the centre of mass back to the origin and stop its drift.
            dvec3 cm(0), vm(0);
            for (int i = 0; i < n; ++i) cm += s.r[i] / double(n), vm += s.v[i] / double(n);
            for (int i = 0; i < n; ++i) {
                s.r[i] -= cm;
                s.v[i] -= vm;
            }
        }
        for (auto &r : s.rays) r.r += r.v * dt;
        // Delete rays that are more than 120 fm away.
        std::erase_if(s.rays, [](const Ray &r) { return glm::length(r.r) > 120; });
        s.time += dt;
        ++s.steps;
        // 60 fm/c after a join, test the new nucleus. It emits particles one at a time until it is
        // stable or can only do alpha or beta decay. The value touch = -1 stops the tests.
        if (autoDecay && s.touch >= 0 && s.time - s.touch > 60 && s.rare) {
            // The first reaction in the Sun: two protons meet, and one of them becomes a neutron at the same
            // time. This is a beta+ decay. The two remaining nucleons are deuterium, which is stable.
            Rng g{hash64(s.steps + 7)};
            s.proton[0] = false;
            s.rays.push_back({s.r[0], g.direction() * .9, Positron});
            s.rays.push_back({s.r[0], g.direction(), Neutrino});
            s.touch = -1;
            s.rare = false;
            note("A proton becomes a neutron: Hydrogen-2 (deuterium)");
            note("In the Sun, a proton waits for this about 10 billion years");
        }
        if (autoDecay && s.touch >= 0 && s.time - s.touch > 60) {
            auto m = data->decayMode(protons(), neutrons());
            s.touch = m == "stable" || m.find("alpha decay") == 0 || m.find("beta") == 0 ? -1 : s.time;
            if (s.touch >= 0) {
                decay();
                n = int(s.r.size());
                forces();
            }
        }
    }
}
} // namespace qc
