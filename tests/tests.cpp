// Unit tests of the physics. Each test compares the simulation with measured data, JPL data or
// an exact solution. Usage: qc_tests <group>. CTest runs the groups in parallel.
#include "../src/core/nucleus.h"
#include "../src/core/chem.h"
#include "../src/core/constants.h"
#include "../src/core/cosmic.h"
#include "../src/core/life.h"
#include "../src/core/solar.h"
#include "../src/core/tdse.h"
#include "../src/core/tectonics.h"
#include <algorithm>
#include <thread>
#include <chrono>
#include <cstdio>
#include <cstring>
using namespace qc;
// Counters for the summary line.
static int failed = 0, total = 0;

// Passes when the relative error is not larger than the limit.
static void near(const char *what, double value, double expected, double relTol) {
    double err = std::abs(value - expected) / (expected != 0 ? std::abs(expected) : 1);
    bool ok = err <= relTol;
    ++total;
    failed += !ok;
    printf("%s  %-58s %.6g  (expected %.6g, error %.2g, limit %.2g)\n", ok ? "PASS" : "FAIL", what, value,
           expected, err, relTol);
}

// Passes when the condition is true. `info` is only for the text.
static void check(const char *what, bool ok, double info = 0) {
    ++total;
    failed += !ok;
    printf("%s  %-58s %.6g\n", ok ? "PASS" : "FAIL", what, info);
}

static std::string dataDir() { return findPath("data"); }

// Kepler orbits: exact identities and round trips.
static void orbits() {
    double worst = 0;
    for (double e : {0.0, 0.3, 0.9, 0.99})
        for (double M = -3; M <= 3; M += .1) {
            double E = solveKepler(M, e);
            worst = std::max(worst, std::abs(E - e * sin(E) - M));
        }
    check("Kepler equation residual", worst < 1e-12, worst);
    dvec3 r0(1, 0, 0), r, v;
    propagate(1, r0, {0, 1, 0}, k::pi, r, v);
    near("Circular orbit after half a period, x", r.x, -1, 1e-10);
    for (double vv : {1.2, std::sqrt(2.0), 1.9}) {
        propagate(1, r0, {0, vv, 0}, 7.3, r, v);
        dvec3 rb, vb;
        propagate(1, r, v, -7.3, rb, vb);
        check("Forward and back (ellipse, parabola, hyperbola)", glm::distance(rb, r0) < 1e-8,
              glm::distance(rb, r0));
    }
    Elements el{2.5, .3, .4, 1.1, 2.2, .7};
    stateFromElements(1.7, el, r, v);
    auto b = elementsFromState(1.7, r, v);
    near("Elements to state to elements: a", b.a, 2.5, 1e-10);
    near("  e", b.e, .3, 1e-9);
    near("  M", b.M, .7, 1e-9);
    int y, m, d, hh, mm, ss;
    near("Julian date of J2000", julianDate(2000, 1, 1.5), 2451545.0, 1e-15);
    calendarDate(2460676.5, y, m, d, hh, mm, ss);
    check("Calendar date 2025-01-01", y == 2025 && m == 1 && d == 1 && hh == 0);
}

static void relativity() { // Sun and Mercury only: the ellipse must turn by 42.98 arcseconds per century
    auto all = loadPlanets(dataDir());
    double turn[2];
    for (int rel = 0; rel < 2; ++rel) {
        NBody s;
        s.bodies = {all[0], all[1]};
        s.opt.relativity = rel;
        s.init();
        auto angle = [&] {
            dvec3 r = s.bodies[1].r - s.bodies[0].r, v = s.bodies[1].v - s.bodies[0].v;
            double mu = all[0].gm + all[1].gm;
            dvec3 h = glm::cross(r, v), e = glm::cross(v, h) / mu - r / glm::length(r),
                  x = glm::normalize(dvec3(-h.y, h.x, 0)), w = glm::cross(glm::normalize(h), x);
            return std::atan2(glm::dot(e, w), glm::dot(e, x));
        };
        double a = angle(), P = 2 * k::pi *
                                std::sqrt(std::pow(elementsFromState(all[0].gm + all[1].gm,
                                                                     all[1].r - all[0].r, all[1].v - all[0].v)
                                                       .a,
                                                   3) /
                                          (all[0].gm + all[1].gm));
        int orbits_ = 415;
        double t1 = P * orbits_;
        while (s.t + s.h < t1) s.step(1);
        s.maxStep = t1 - s.t;
        s.step(1);
        turn[rel] = (angle() - a) * 180 / k::pi * 3600 * (100 * k::year / s.t);
    }
    near("Mercury perihelion shift, arcsec per century", turn[1] - turn[0], 42.98, 0.01);
    check("Newton only: no shift", std::abs(turn[0]) < 0.01, turn[0]);
}

static void ephemeris() { // Compare with JPL DE441 at dates from 1950 to 2100
    auto bodies = loadPlanets(dataDir());
    check("Bodies loaded", bodies.size() == 14, double(bodies.size()));
    Ephemeris e;
    auto t0 = std::chrono::steady_clock::now();
    double lo = (2433282.0 - k::epoch) * k::day, hi = (2488070.0 - k::epoch) * k::day;
    e.start(bodies, 0, lo, hi, {});
    while (e.readyFrom() > lo || e.readyTo() < hi) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    check("Integrate 150 years, seconds", sec < 60, sec);
    std::map<std::string, double> worst;
    for (auto &r : readCsv(dataDir() + "/planets_check.csv")) {
        std::vector<dvec3> p, v;
        e.sample((std::stod(r[1]) - k::epoch) * k::day, p, v);
        dvec3 q(std::stod(r[2]), std::stod(r[3]), std::stod(r[4]));
        for (size_t i = 0; i < bodies.size(); ++i)
            if (bodies[i].name == r[0]) {
                double rel = r[0] == "Moon" ? glm::distance(p[i] - p[3], p[i] - p[3] + (q - p[i]))
                                            : glm::distance(p[i], q);
                worst[r[0]] = std::max(worst[r[0]], rel);
            }
    }
    for (auto &[n, d] : worst) {
        char b[96];
        snprintf(b, 96, "%s: largest error 1950-2100, km", n.c_str());
        double lim = n == "Moon" ? 60000 : n == "Pallas" || n == "Ceres" || n == "Vesta" ? 60000 : 5000;
        check(b, d < lim, d);
    }
}

// Moons, comets and the rotation of the Earth.
static void moons() {
    auto p = loadPlanets(dataDir());
    auto m = loadMoons(dataDir(), p);
    check("Moons loaded", m.size() == 20, double(m.size()));
    for (auto &x : m) {
        char b[96];
        snprintf(b, 96, "%s: fit residual after 25 years / orbit radius", x.name.c_str());
        double e = glm::distance(x.position(x.checkJd), x.check) / x.a;
        check(b, e < 0.04, e);
    }
    auto c = loadComets(dataDir());
    double jd = julianDate(1986, 2, 9.46);
    for (auto &s : c)
        if (s.name.starts_with("1P/"))
            near("Halley distance at the 1986 perihelion, au", glm::length(smallBodyPosition(s, jd)), 0.5871,
                 0.03);
    check("Asteroids loaded", loadAsteroids(dataDir()).size() > 15000);
    check("Stars loaded", loadStars(dataDir()).size() > 100000);
    // The subsolar longitude shows that the rotation of the Earth is correct: at 12:00 UTC the Sun is near
    // longitude 0.
    double j = julianDate(2025, 4, 15.5);
    Ephemeris e;
    e.start(p, 0, -1, 200 * k::day, {});
    while (e.readyTo() < 200 * k::day) std::this_thread::yield();
    std::vector<dvec3> r, v;
    e.sample((j - k::epoch) * k::day, r, v);
    dvec3 s = glm::transpose(bodyRotation(*infoFor("Earth"), j)) * glm::normalize(r[0] - r[3]);
    check("Earth rotation: Sun longitude at noon, degrees", std::abs(atan2(s.y, s.x)) < 0.02,
          atan2(s.y, s.x) * 57.2958);
    near("Sun declination on 15 April, degrees", asin(s.z) * 57.29578, 9.7, 0.03);
}

// Hydrogen: energies, orbital shapes and light.
static void quantum() {
    for (auto [n, l] : {std::pair{1, 0}, {2, 1}, {4, 2}, {6, 0}}) {
        double s = 0, d = 0.01;
        for (double r = d; r < 200; r += d) {
            double R = radialWave(n, l, 1, r);
            s += R * R * r * r * d;
        }
        char b[64];
        snprintf(b, 64, "Radial wave function n=%d l=%d: total probability", n, l);
        near(b, s, 1, 1e-3);
    }
    double s = 0;
    for (double r = .005; r < 80; r += .01)
        s += radialWave(3, 1, 1, r) * radialWave(2, 1, 1, r) * r * r * .01;
    check("Orbitals 3p and 2p are orthogonal", std::abs(s) < 1e-5, s);
    double y = 0;
    int M = 400;
    for (int i = 0; i < M; ++i) {
        double c = -1 + 2 * (i + .5) / M;
        y += std::pow(harmonicTheta(3, 2, c), 2) * 2 / M * 2 * k::pi;
    }
    near("Spherical harmonic Y32: total probability", y, 1, 1e-3);
    near("Wavelength of H-alpha, nm", k::hc_eVnm / (levelEnergy(1, 3) - levelEnergy(1, 2)), 656.11, 1e-3);
    near("Lifetime of the 2p state, ns", 1e9 / emissionRate(1, 2, 1, 1, 0), 1.596, 0.01);
    check("2s to 1s is forbidden", emissionRate(1, 2, 0, 1, 0) == 0);
    AtomData a;
    check("Element and nuclide tables", a.load(dataDir()));
    int bad = 0;
    for (auto &e : a.elements) {
        int c = 0;
        for (auto &q : e.shells) c += q.electrons;
        bad += c != e.z;
    }
    check("All 118 electron configurations have Z electrons", bad == 0, bad);
    double q = 0;
    for (double r = .0005; r < 30; r += .001)
        q += electronDensity(a.elements[25], r) * 4 * k::pi * r * r * .001;
    near("Electrons in an iron atom from its density", q, 26, 0.01);
}

// Wave function solver: the exact results are the norm, the energy and the motion of a free wave.
static void tdse() {
    Tdse t;
    t.absorb = false;
    t.reset(Tdse::Harmonic);
    double e0 = t.energy(), x0 = t.mean().x;
    int n = int(std::lround(2 * k::pi / 0.15 / t.dt));
    t.step(n);
    near("Harmonic trap: probability after one period", t.norm(), 1, 1e-3);
    near("  energy is constant", t.energy(), e0, 1e-3);
    near("  <x> returns to the start", t.mean().x, x0, 0.01);
    // The same trap with a magnetic field: the path becomes a rosette, but the energy must not change.
    Tdse m;
    m.absorb = false;
    m.magnetic = .3;
    m.reset(Tdse::Harmonic);
    double em = m.energy();
    m.step(400);
    near("Trap with a magnetic field: probability", m.norm(), 1, 1e-3);
    near("  energy is constant", m.energy(), em, 5e-3);
    t.reset(Tdse::Scatter);
    t.height = 0;
    t.rebuildPotential();
    double x = t.mean().x;
    t.step(200);
    near("Free particle: speed = momentum / mass", (t.mean().x - x) / (200 * t.dt), t.momentum, 0.01);
    Tdse b;
    b.reset(Tdse::Barrier);
    b.height = 4;
    b.rebuildPotential();
    b.step(500);
    double p = b.probabilityRight();
    check("Tunnel effect: a part goes through the barrier", p > 1e-4 && p < 0.9, p);
}

// Nuclear data and the energy of known reactions.
static void nuclear() {
    AtomData a;
    a.load(dataDir());
    near("Binding energy of He-4, MeV", a.binding(2, 2), 28.296, 1e-3);
    near("Weizsacker formula for Fe-56, MeV", weizsacker(26, 30), 492.26, 0.02);
    near("Energy of 4 H > He-4, MeV", a.qValue({{1, 0}, {1, 0}, {1, 0}, {1, 0}}, {{2, 2}}), 26.73, 1e-3);
    near("Energy of D + T > He-4 + n, MeV", a.qValue({{1, 1}, {1, 2}}, {{2, 2}, {0, 1}}), 17.59, 1e-3);
    check("C-14 decays by beta-", a.decayMode(6, 8).starts_with("beta-"));
    check("C-12 is stable", a.decayMode(6, 6) == "stable");
    check("U-238 decays by alpha", a.decayMode(92, 146) == "alpha decay");
    check("Na-22 decays by beta+", a.decayMode(11, 11).starts_with("beta+"));
    check("Fe-56 is stable", a.decayMode(26, 30) == "stable");
    Burn b;
    b.x[Burn::H] = .34;
    b.x[Burn::He] = .64;
    b.rates();
    near("Power in the centre of the Sun, W/kg", b.power[0] + b.power[1], 1.8e-3, 0.35);
    check("In the Sun, pp makes more power than CNO", b.power[0] > 4 * b.power[1], b.power[0] / b.power[1]);
    b.T = 3e7;
    b.rates();
    check("At 30 million K, CNO makes more power", b.power[1] > b.power[0]);
    Burn c;
    c.T = 2.5e7;
    c.rho = 1e5;
    c.advance(3e17);
    double s = 0;
    for (double x : c.x) s += x;
    near("Burning keeps the total mass", s, 1, 1e-9);
    check("Hydrogen becomes helium", c.x[Burn::He] > .9, c.x[Burn::He]);
    // Helium burning. The energy must follow from the binding energies: 7.0739 MeV per nucleon for He-4,
    // 7.6801 for C-12 and 7.9762 for O-16. 1 MeV per nucleon is 9.6485e13 J/kg.
    Burn h;
    h.x = {0, 1, 0, 0, 0, 0, 0, 0};
    h.T = 2e8;
    h.rho = 1e7;
    h.advance(1e13);
    check("Helium becomes carbon and oxygen", h.x[Burn::He] < .01 && h.x[Burn::O] > .05, h.x[Burn::O]);
    near("  released energy = difference of the binding energies, J/kg", h.released,
         (h.x[Burn::C] * .6062 + h.x[Burn::O] * .9023) * 9.6485e13, .01);
}

// The simulated nucleus: tunnel effect, sizes and fusion.
static void nucleus() {
    AtomData a;
    a.load(dataDir());
    double best = 0, at = 0;
    for (double r = .4; r < 4; r += .01)
        if (Nucleus::potential(r) < best) best = Nucleus::potential(r), at = r;
    check("Nuclear force: strongest attraction at 0.8 to 1.1 fm", at > .8 && at < 1.1, at);
    check("  it repels at 0.3 fm", Nucleus::potential(.3) > 0, Nucleus::potential(.3));
    check("  it is almost zero at 6 fm", std::abs(Nucleus::potential(6)) < .1, Nucleus::potential(6));
    near("Coulomb barrier of D + T, MeV", Nucleus::coulombBarrier(1, 2, 1, 3), .4, .35);
    check("The tunnel effect increases with energy",
          Nucleus::tunnelProbability(1, 2, 1, 3, .1) > 10 * Nucleus::tunnelProbability(1, 2, 1, 3, .01));
    check("At 10 keV, D + T tunnels more than C + C",
          Nucleus::tunnelProbability(1, 2, 1, 3, .01) > 1e6 * Nucleus::tunnelProbability(6, 12, 6, 12, .01));
    Nucleus n;
    n.data = &a;
    n.set(6, 6);
    n.step(3000);
    auto rms = [&] {
        double q = 0;
        for (auto &r : n.s.r) q += glm::dot(r, r);
        return std::sqrt(q / n.s.r.size() + .84 * .84);
    };
    near("Carbon-12: root mean square radius, fm", rms(), 2.47, .12);
    n.set(26, 30);
    n.step(1500);
    near("Iron-56: root mean square radius, fm", rms(), 3.74, .12);
    n.set(82, 126);
    n.step(300);
    near("Lead-208: root mean square radius, fm", rms(), 5.50, .12);
    n.set(6, 8);
    n.decay();
    check("Beta decay: carbon-14 becomes nitrogen-14", n.protons() == 7 && n.neutrons() == 7);
    n.set(92, 146);
    n.decay();
    check("Alpha decay: uranium-238 becomes thorium-234", n.protons() == 90 && n.neutrons() == 144);
    n.collide(1, 1, 1, 2, 1.2);
    int free = 0;
    bool alpha = false;
    for (int i = 0; i < 400 && !free; ++i) {
        n.step(20);
        for (auto &q : n.s.rays) free += q.type == Nucleus::FreeNeutron;
    }
    alpha = n.protons() == 2 && n.neutrons() == 2;
    check("D + T makes helium-4 and a neutron", alpha && free == 1, n.protons() * 10 + n.neutrons());
}

static void eclipse() { // The N-body result against the published values for the total eclipse of 2 August
                        // 2027 (F. Espenak, NASA)
    auto b = loadPlanets(dataDir());
    Ephemeris e;
    double t0 = (julianDate(2027, 8, 2) - k::epoch) * k::day;
    e.start(b, 0, -k::day, t0 + 2 * k::day, {});
    std::vector<dvec3> r, v;
    while (!e.sample(t0 + k::day, r, v)) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    double best = 1e9, at = 0;
    for (double s = 0; s < k::day; s += 20) {
        e.sample(t0 + s, r, v);
        dvec3 u = glm::normalize(r[4] - r[0]), d = r[3] - r[0];
        double miss = glm::length(d - u * glm::dot(d, u));
        if (miss < best) best = miss, at = s;
    }
    near("Eclipse 2027: distance of the shadow axis, Earth radii", best / 6378.14, .1421, .04);
    near("  time of greatest eclipse, hours UT", at / 3600 - 69. / 3600, 10.11, .01);
    auto c = loadComets(dataDir());
    for (auto &h : c)
        if (h.name == "1P/Halley") {
            double jd = julianDate(1986, 3, 5);
            dvec3 w, now = smallBodyPosition(h, jd), old = smallBodyPosition(h, jd - 20, &w), p, q;
            propagate(2.9591220828559093e-4 * .5, old, w, 20, p, q);
            check("The dust tail of Halley points away from the Sun, au",
                  glm::dot(p - now, glm::normalize(now)) > .01, glm::dot(p - now, glm::normalize(now)));
        }
}

// Planets, white dwarfs and neutron stars against measured or published values.
static void structure() {
    near("Radius of the Earth from its iron and rock, km",
         planetStructure(k::Mearth, {.325, .675, 0, 0}).radius / 1000, 6371, 0.04);
    near("  pressure in the centre, GPa", planetStructure(k::Mearth, {.325, .675, 0, 0}).centralP / 1e9, 364,
         0.2);
    near("Radius of Mars, km", planetStructure(6.417e23, {.24, .76, 0, 0}).radius / 1000, 3389, 0.05);
    near("Radius of Jupiter, km", planetStructure(k::Mjup, {.02, .04, .02, .92}).radius / 1000, 69911, 0.1);
    near("Chandrasekhar mass, solar masses", whiteDwarf(1e16).mass / k::Msun, 1.44, 0.03);
    near("White dwarf of 0.6 solar masses: radius, km", whiteDwarfRadius(.6 * k::Msun) / 1000, 8800, 0.06);
    double mx = 0;
    for (double r = 8e17; r < 4e18; r *= 1.05) mx = std::max(mx, neutronStar(r).mass);
    near("Largest neutron star (SLy), solar masses", mx / k::Msun, 2.05, 0.02);
    near("Neutron star of 1.4 solar masses: radius, km", neutronStarRadius(1.4 * k::Msun) / 1000, 11.74,
         0.03);
    near("Life of the Sun, million years", starLifetimeMyr(1), 11000, 0.1);
    near("Young Sun: luminosity", starLuminosity(1), 0.698, 0.01);
    near("Black hole of 1 solar mass: radius, km", schwarzschildRadius(k::Msun) / 1000, 2.953, 1e-3);
    auto kind = [](double m, std::vector<std::pair<std::string, double>> x, double age) {
        return composeObject(m, x, age).kind;
    };
    std::vector<std::pair<std::string, double>> gas{{"H", .72}, {"He", .27}, {"O", .01}},
        rock{{"Fe", .32}, {"O", .3}, {"Si", .16}, {"Mg", .15}};
    check("Earth mixture makes a rocky planet", kind(k::Mearth, rock, 1) == "Rocky planet");
    check("Jupiter mixture makes a gas giant", kind(k::Mjup, gas, 1) == "Gas giant");
    check("Solar mixture makes a star", kind(k::Msun, gas, 4600) == "Yellow dwarf star");
    check("An old Sun is a white dwarf", kind(k::Msun, gas, 14000) == "White dwarf");
    check("15 solar masses leave a neutron star", kind(15 * k::Msun, gas, 100) == "Neutron star");
    check("40 solar masses leave a black hole", kind(40 * k::Msun, gas, 100) == "Black hole");
    check("3 solar masses of iron collapse to a black hole", kind(3 * k::Msun, rock, 1) == "Black hole");
}

// The rotation curve of the Milky Way model.
static void galaxy() {
    GalaxyModel g;
    near("Orbit speed at the Sun, km/s", g.circularVelocity(8.178), 229, 1e-6);
    near("Galactic year, million years", 2 * k::pi / g.omega(8.178) * 1000, 220, 0.05);
    double r = g.kappa(8.178) / g.omega(8.178);
    near("Epicycle rate / orbit rate", r, 1.35, 0.06);
    check("The rotation curve is flat from 5 to 20 kpc",
          std::abs(g.circularVelocity(20) / g.circularVelocity(5) - 1) < .2,
          g.circularVelocity(20) / g.circularVelocity(5));
    near("Mass inside 8 kpc, solar masses", g.enclosedMass(8.178), 1.0e11, 0.1);
    near("Vertical period at the Sun, million years", 2 * k::pi / g.nu(8.178) * 1000, 80, 0.3);
}

// Shapes and energies of molecules.
static void chemistry() {
    AtomData a;
    a.load(dataDir());
    Graph g;
    check("SMILES of glucose",
          Chem::parseSmiles("OCC1OC(O)C(O)C(O)C1O", g, a) && Chem::formulaOf(g.z) == "C6H12O6");
    check("SMILES of adenine",
          Chem::parseSmiles("C1=NC2=NC=NC(=C2N1)N", g, a) && Chem::formulaOf(g.z) == "C5H5N5");
    check("SMILES of caffeine", Chem::parseSmiles("CN1C=NC2=C1C(=O)N(C)C(=O)N2C", g, a) &&
                                    Chem::nameOf(Chem::formulaOf(g.z)) == "caffeine");
    check("Bad SMILES gives an error", !Chem::parseSmiles("C1CC(", g, a) && !Chem::parseSmiles("Qq", g, a) &&
                                           !Chem::parseSmiles("C(C)(C)(C)(C)C", g, a));
    Rng r{5};
    Chem c;
    c.data = &a;
    c.clear(20);
    c.addSmiles("O", r);
    c.relax(500);
    auto &p = c.s.r;
    dvec3 u = c.wrap(p[1] - p[0]), v = c.wrap(p[2] - p[0]);
    near("Water: O-H length, angstrom", glm::length(u), .96, .02);
    near("Water: angle, degrees", acos(glm::dot(glm::normalize(u), glm::normalize(v))) * 57.29578, 104.5,
         .02);
    near("Water: charge of oxygen, e", c.q[0], -.834, .02);
    c.clear(30);
    c.temperature = 100;
    c.addSmiles("CO", r, 6);
    c.relax(300);
    c.thermostat = false;
    c.reactions = false;
    c.dt = .2;
    auto E = [&] { return c.potentialEnergy() + 1.5 * c.s.z.size() * k::kB_eV * c.kineticTemperature(); };
    double e0 = E();
    c.step(4000);
    near("Energy is constant without a heat bath, eV", E(), e0, 0.002);
    c.dt = .5;
    c.thermostat = c.reactions = true;
    c.preset(8);
    check("Mineral mixture preset has silicic acid",
          c.census()[1].name == "silicic acid" || c.census()[0].name == "silicic acid");
}

// Hydrogen and oxygen must burn to water, and the energy must stay constant.
static void reactions() {
    AtomData a;
    a.load(dataDir());
    auto count = [](Chem &c, const char *f) {
        for (auto &m : c.census())
            if (m.formula == f) return m.count;
        return 0;
    };
    Chem c;
    c.data = &a;
    c.preset(1);
    size_t atoms = c.s.z.size();
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 45 && count(c, "H2O") < 40; ++i) c.step(1000);
    double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    int w = count(c, "H2O");
    check("Hydrogen and oxygen make water", w >= 40, w);
    check("The reaction releases heat, eV", c.heatReleased() > 10, c.heatReleased());
    check("The number of atoms is constant", c.s.z.size() == atoms);
    for (auto &m : c.census()) printf("      %d %s", m.count, m.formula.c_str());
    printf("\n      %.1f ps, %.1f s, %d bonds made\n", c.s.time / 1000, s, c.formed);
    int over = 0;
    for (size_t i = 0; i < c.s.z.size(); ++i) {
        int u = 0;
        for (auto &b : c.s.bonds)
            if (b.a == int(i) || b.b == int(i)) u += b.order;
        over += u > Chem::valence(c.s.z[i]);
    }
    check("No atom has too many bonds", over == 0, over);
    Chem n;
    n.data = &a;
    n.preset(4);
    n.step(3000);
    double d = 0;
    for (size_t i = 1; i < n.s.r.size(); ++i) d = std::max(d, glm::length(n.s.r[i]));
    check("The salt crystal stays together at 300 K", d < 26, d);
}

// A mixture of simple gases makes larger molecules.
static void soup() {
    AtomData a;
    a.load(dataDir());
    Chem c;
    c.data = &a;
    c.preset(3);
    c.step(12000);
    int kinds = 0, organic = 0;
    for (auto &m : c.census()) {
        ++kinds;
        if (m.formula[0] == 'C' && m.formula != "CH4" && m.formula[1] != 'l') organic += m.count;
    }
    check("Ultraviolet light makes organic molecules", organic > 3, organic);
    check("  different species", kinds > 8, kinds);
}

// A flat membrane stays together, and selection improves the genomes. Too many mutations delete the
// information.
static void life() {
    Membrane m;
    m.reset(1, 512);
    m.step(4000);
    near("Membrane temperature, epsilon/k", m.temperature(), m.kT, .06);
    int big;
    m.clusters(&big);
    check("The flat membrane stays together", big > 480, big);
    check("The lipids stay parallel", m.order() > .5, m.order());
    Evolution e;
    e.mutation = .004;
    e.reset(1000, 3);
    double a = 0;
    for (int i = 0; i < 400; ++i) e.step();
    a = e.s.meanFit.back();
    check("Selection finds the target sequence", a > .85, a);
    e.mutation = .45;
    for (int i = 0; i < 200; ++i) e.step();
    check("Above the error threshold the information is lost", e.s.meanFit.back() < .5, e.s.meanFit.back());
}

// Lipids must join to a membrane without help.
static void lipids() {
    Membrane m;
    m.reset(0, 400);
    int c0 = m.clusters();
    m.step(20000);
    int big, c1 = m.clusters(&big);
    check("Random lipids join together: first count of groups", c0 > 100, c0);
    check("  last count of groups", c1 < c0 / 4, c1);
    check("  largest group", big > 40, big);
}

// Planet formation: energy, mass and angular momentum stay constant, and the bodies merge.
static void accretion() {
    Accretion a;
    a.reset(400, 1);
    a.sizeFactor = 1e-3;
    double e = a.energy();
    a.step(1000);
    near("Planet disc: energy without collisions", a.energy(), e, 1e-3);
    a.sizeFactor = 400;
    double m0 = 0, m1 = 0;
    for (auto &p : a.s.p) m0 += p.m;
    dvec3 L0(0), L1(0);
    for (auto &p : a.s.p) L0 += p.m * glm::cross(p.r, p.v);
    a.step(5000);
    for (auto &p : a.s.p) m1 += p.m, L1 += p.m * glm::cross(p.r, p.v);
    near("Collisions keep the total mass", m1, m0, .02);
    near("Collisions keep the angular momentum", L1.z, L0.z, .03);
    check("Bodies merge", a.s.p.size() < 360, double(a.s.p.size()));
}

// Plate tectonics, part 1: the measured plates of today and the published motion of the past.
static void plates() {
    CubeGrid g(48);
    double sum = 0, large = 0, small = 9;
    int own = 0, pairs = 0;
    for (int c = 0; c < g.cells; ++c) {
        sum += g.area[c];
        large = std::max(large, double(g.area[c]));
        small = std::min(small, double(g.area[c]));
        own += g.at(g.centre[c]) == c;
        for (int d : g.next[c]) pairs += std::count(g.next[d].begin(), g.next[d].end(), c) == 1;
    }
    near("Grid on the sphere: total area", sum, 4 * k::pi, 1e-5);
    check("  largest cell / smallest cell", large / small < 1.45, large / small);
    check("  each cell finds itself, and neighbours know each other", own == g.cells && pairs == 4 * g.cells);

    PlatesNow now;
    bool ok = now.load(dataDir());
    check("Load the plates of today", ok, double(now.plates.size()));
    // Each border step of the PB2002 file has a measured speed and direction.
    std::vector<double> error, angle;
    for (auto &s : now.steps) {
        int a = -1, b = -1;
        for (size_t i = 0; i < now.plates.size(); ++i) {
            if (now.plates[i].code == s.plates.substr(0, 2)) a = int(i);
            if (now.plates[i].code == s.plates.substr(3, 2)) b = int(i);
        }
        if (a < 0 || b < 0 || s.speed < 5) continue;
        dvec3 p = glm::normalize(dvec3(s.a) + dvec3(s.b)), v = now.velocity(a, p) - now.velocity(b, p);
        error.push_back(std::abs(glm::length(v) - s.speed));
        dvec3 east = glm::normalize(glm::cross(dvec3(0, 0, 1), p)), north = glm::cross(p, east);
        double turn =
            std::remainder(std::atan2(glm::dot(v, east), glm::dot(v, north)) * 180 / k::pi - s.azimuth, 360);
        angle.push_back(std::abs(turn));
    }
    std::sort(error.begin(), error.end());
    std::sort(angle.begin(), angle.end());
    check("Speed at the borders against PB2002: median error (mm/year)", error[error.size() / 2] < .2,
          error[error.size() / 2]);
    check("  error of 95 % of the borders (mm/year)", error[error.size() * 95 / 100] < 1.5,
          error[error.size() * 95 / 100]);
    check("  direction: median error (degrees)", angle[angle.size() / 2] < 1, angle[angle.size() / 2]);
    dvec3 net(0);
    double cover = 0;
    for (int c = 0; c < g.cells; ++c) {
        int p = now.plateAt(g.centre[c]);
        if (p < 0) continue;
        cover += g.area[c];
        net += glm::cross(dvec3(g.centre[c]), glm::cross(now.plates[p].spin, dvec3(g.centre[c]))) *
               double(g.area[c]);
    }
    check("The plates cover the complete Earth", cover / (4 * k::pi) > .999, cover / (4 * k::pi));
    check("All plates together do not turn (degrees/Ma)", glm::length(net) * 180 / k::pi < .02,
          glm::length(net) * 180 / k::pi);
    for (auto &p : now.plates)
        if (p.code == "PA") // NNR-MORVEL56 (Argus and others, 2011) gives 0.651 degrees per million years
            near("Speed of the Pacific plate (degrees/Ma)", glm::length(p.spin) * 180 / k::pi, .651, .05);

    PlateHistory past;
    ok = past.load(dataDir());
    check("Load the plates of the last 1000 million years", ok, double(past.shapes.size()));
    // The GPlates service calculated the old positions of ten cities with the same model.
    double worst = 0;
    int count = 0;
    for (auto &r : readCsv(dataDir() + "/plates_check.csv")) {
        dvec3 today = onGlobe(std::stod(r[1]), std::stod(r[2])),
              old = onGlobe(std::stod(r[4]), std::stod(r[5]));
        int i = past.shapeAt(today, 0);
        if (i < 0) continue;
        dvec3 p = past.rotation(past.shapes[i].plate, std::stod(r[3])) * today;
        worst = std::max(worst, std::acos(std::min(1., glm::dot(p, old))) * 6371);
        ++count;
    }
    check("Old positions of cities against GPlates: worst error (km)", worst < 5 && count > 60, worst);
    // India moved very fast to Asia. Papers give 150 to 200 mm per year for the time 65 million years ago.
    int india = past.index(501), asia = past.index(301);
    auto place = [&](double age) {
        return glm::inverse(past.rotation(asia, age)) * (past.rotation(india, age) * onGlobe(78, 20));
    };
    double fast = 0;
    for (double t = 40; t < 80; t += 5)
        fast = std::max(fast, std::acos(glm::dot(place(t), place(t + 5))) * 6371 / 5);
    check("India moved to Asia with up to 150-200 mm/year", fast > 130 && fast < 210, fast);
    CubeGrid coarse(20);
    double land[3] = {}, all[3] = {};
    const double ages[3] = {0, 100, 250};
    for (int k_ = 0; k_ < 3; ++k_)
        for (int c = 0; c < coarse.cells; ++c)
            if (int i = past.shapeAt(coarse.centre[c], ages[k_]); i >= 0) {
                all[k_] += coarse.area[c] / (4 * k::pi);
                land[k_] += past.shapes[i].land * coarse.area[c] / (4 * k::pi);
            }
    check("The shapes cover the Earth of today", all[0] > .995, all[0]);
    // Today the edges of the continents are long and thin. In the past they were not yet stretched, thus the
    // shapes overlap a little.
    near("Continents keep their area for 100 million years", land[1], land[0], .12);
    near("  and for 250 million years", land[2], land[0], .20);
    check("Most sea floor of 250 million years ago does not exist now", all[2] - land[2] < .02,
          all[2] - land[2]);
    // Cut all outlines into triangles. The triangles must have the area of the outline.
    double error2 = 0, total2 = 0;
    for (size_t i = 0; i < past.shapes.size(); i += 5) {
        auto &ring = past.shapes[i].ring;
        double outline = 0, parts = 0;
        dvec3 c = past.shapes[i].centre;
        auto solid = [](dvec3 a, dvec3 b, dvec3 d) { // solid angle of a triangle (Van Oosterom and Strackee)
            return 2 * std::atan2(glm::dot(a, glm::cross(b, d)),
                                  1 + glm::dot(a, b) + glm::dot(b, d) + glm::dot(d, a));
        };
        for (size_t j = 0; j < ring.size(); ++j) outline += solid(c, ring[j], ring[(j + 1) % ring.size()]);
        auto t = triangulate(ring);
        for (size_t j = 0; j + 2 < t.size(); j += 3)
            parts += std::abs(solid(ring[t[j]], ring[t[j + 1]], ring[t[j + 2]]));
        error2 += std::abs(parts - std::abs(outline));
        total2 += std::abs(outline);
    }
    check("Triangles have the area of the outlines (relative error)", error2 / total2 < .002,
          error2 / total2);
}

// Plate tectonics, part 2: the force model.
static void drift() {
    near("Depth of new sea floor (m)", oceanDepth(0), 2600, 1e-9);
    near("Depth of sea floor with an age of 150 Ma (m)", oceanDepth(150), 5613, .01);
    near("Crust thickness of a plain with 800 m (km)", landHeight(landThickness(800)), 800, 1e-6);
    check("Tibet: a height of 5 km needs a crust of 65-75 km",
          landThickness(5000) > 65 && landThickness(5000) < 75, landThickness(5000));
    // Heat flow (W/m2), temperature of surface and mantle, mantle depth, gravity, water. Only the Earth has a
    // thin and wet shell that can break into plates.
    auto earth = plateBudget(.087, 288, 1600, 2890, 9.81, 1),
         venus = plateBudget(.031, 737, 1700, 2900, 8.87, 0),
         mars = plateBudget(.019, 210, 1500, 1700, 3.71, .1),
         moon = plateBudget(.012, 250, 1350, 1200, 1.62, 0),
         mercury = plateBudget(.025, 440, 1650, 400, 3.7, 0);
    check("Earth: slab pull is stronger than the friction", earth.ratio > 1, earth.ratio);
    check("Venus, Mars, Moon and Mercury: one solid shell",
          std::max({venus.ratio, mars.ratio, moon.ratio, mercury.ratio}) < 1,
          std::max({venus.ratio, mars.ratio, moon.ratio, mercury.ratio}));

    // The climate of the past
    Climate today = pastClimate(0), warm = pastClimate(90), frozen = pastClimate(700);
    check("Sea level: 0 today, more than 150 m at 90 million years", today.sea == 0 && warm.sea > 150,
          warm.sea);
    check("Ice: at the poles today, none at 90 and everywhere at 700 million years",
          today.iceSouth < 70 && warm.iceSouth > 90 && warm.iceNorth > 90 && frozen.iceNorth == 0);
    check("Names of the periods",
          std::string(periodName(-70)) == "Cretaceous" && std::string(periodName(-60)) == "Paleogene" &&
              std::string(periodName(-1000)) == "Tonian" && std::string(periodName(5)) == "Future");

    PlatesNow now;
    PlateHistory past;
    EarthHeights heights;
    if (!now.load(dataDir()) || !past.load(dataDir()) || !heights.load(dataDir())) {
        check("Load the data", false);
        return;
    }
    auto g = std::make_shared<CubeGrid>(64);
    EarthStart s = earthToday(*g, now, past, heights);
    PlateWorld::Settings set;
    set.earth = true;
    PlateWorld w(g, set, s.cells, s.spins, 1, s.slabs);
    // Compare the calculated motion with the measured motion for all plates with more than 2 million km2.
    dvec3 net(0);
    double both = 0, a2 = 0, b2 = 0;
    for (int c = 0; c < g->cells; ++c) {
        dvec3 p = g->centre[c];
        net += glm::cross(p, glm::cross(w.spin[w.crust[w.top[c]].plate], p)) * double(g->area[c]) * 3. /
               (8 * k::pi);
    }
    for (int c = 0; c < g->cells; ++c) {
        int k_ = w.crust[w.top[c]].plate;
        if (now.plates[k_].area < .004) continue;
        dvec3 p = g->centre[c], v = glm::cross(w.spin[k_] - net, p) * 6371., m = now.velocity(k_, p);
        both += glm::dot(v, m) * g->area[c];
        a2 += glm::dot(v, v) * g->area[c];
        b2 += glm::dot(m, m) * g->area[c];
    }
    check("Forces against measured plate motion: correlation", both / std::sqrt(a2 * b2) > .93,
          both / std::sqrt(a2 * b2));
    near("  mean speed (mm/year)", std::sqrt(a2 / 12.566), std::sqrt(b2 / 12.566), .15);
    // 100 million years into the future.
    double v0 = w.landVolume(), made = 0, lost = 0, slow = 1e9, quick = 0;
    int n = 0, few = 99;
    for (; w.time < 100; ++n) {
        w.step(.5);
        made += w.created;
        lost += w.consumed;
        double v = 0;
        if (n % 20 == 0) {
            for (int c = 0; c < g->cells; ++c)
                if (w.top[c] >= 0)
                    v += glm::length(glm::cross(w.spin[w.crust[w.top[c]].plate], dvec3(g->centre[c]))) *
                         6371 * g->area[c] / 12.566;
            slow = std::min(slow, v);
            quick = std::max(quick, v);
            few = std::min(few, w.plates());
        }
    }
    near("100 Ma later: volume of the continents", w.landVolume() + 0., v0, 2e-3);
    check("  new sea floor in km2 per year (Earth: 3.4)", made / n > 1.7 && made / n < 5, made / n);
    near("  sea floor in trenches / new sea floor", lost / made, 1, .15);
    check("  mean speed of the plates stays between 20 and 90 mm/year", slow > 20 && quick < 90, quick);
    check("  smallest number of plates", few >= 5, few);
    double age = 0, sea = 0, top = 0;
    int empty = 0;
    for (int c = 0; c < g->cells; ++c) {
        if (w.top[c] < 0) {
            ++empty;
            continue;
        }
        auto &q = w.crust[w.top[c]];
        top = std::max(top, w.heightOf(q));
        if (!w.isLand(q)) age += (w.time - q.born) * g->area[c], sea += g->area[c];
    }
    check("  no gaps in the crust", empty == 0, empty);
    check("  mean age of the sea floor in Ma (Earth: 64)", age / sea > 40 && age / sea < 100, age / sea);
    check("  highest area in m (Tibet: 5000)", top > 2500 && top < 7000, top);
    // A different planet: Mars with a wet and hot inside. The plates must continue after the first push.
    PlateWorld::Settings mars_;
    mars_.radius = 3390;
    mars_.gravity = 3.71;
    mars_.pull = .5;
    auto m = randomWorld(std::make_shared<CubeGrid>(48), mars_, 12, 2);
    while (m->time < 60) m->step(.5);
    auto view = m->frame();
    check("Other planets: the forces keep the plates in motion (mm/year)",
          view.speed > 10 && view.speed < 150, view.speed);
    check("  ridges make new crust (km2/year)", view.created > .2 && view.created < 5, view.created);

    // The same seed gives the same future, and another seed gives another future.
    auto run = [&](uint64_t seed) {
        PlateWorld q(g, set, s.cells, s.spins, seed, s.slabs);
        while (q.time < 60) q.step(1);
        return q.frame().id;
    };
    auto first = run(5);
    check("Same seed: same future. Other seed: other future", first == run(5) && first != run(6));
}

// Runs the group with the given name, or all groups.
int main(int argc, char **argv) {
    std::pair<const char *, void (*)()> g[] = {{"orbits", orbits},       {"relativity", relativity},
                                               {"ephemeris", ephemeris}, {"moons", moons},
                                               {"quantum", quantum},     {"tdse", tdse},
                                               {"nuclear", nuclear},     {"nucleus", nucleus},
                                               {"eclipse", eclipse},     {"structure", structure},
                                               {"galaxy", galaxy},       {"chemistry", chemistry},
                                               {"reactions", reactions}, {"soup", soup},
                                               {"life", life},           {"lipids", lipids},
                                               {"accretion", accretion}, {"plates", plates},
                                               {"drift", drift}};
    for (auto &[n, f] : g)
        if (argc < 2 || !strcmp(argv[1], n)) {
            printf("--- %s\n", n);
            f();
        }
    printf("%d of %d checks passed\n", total - failed, total);
    return failed || !total;
}
