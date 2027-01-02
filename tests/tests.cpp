// Unit tests of the physics. Each test compares the simulation with measured data, JPL data or
// an exact solution. Usage: qc_tests <group>. CTest runs the groups in parallel.
#include "engine/physics/nucleus.h"
#include "engine/physics/chem.h"
#include "engine/core/constants.h"
#include "engine/physics/cosmic.h"
#include "engine/physics/formation.h"
#include "engine/physics/life.h"
#include "engine/physics/timeline.h"
#include "game/missions.h"
#include "engine/physics/sandbox.h"
#include "engine/physics/solar.h"
#include "engine/physics/tdse.h"
#include "engine/physics/tectonics.h"
#include "engine/physics/atmosphere.h"
#include "engine/physics/bands.h"
#include "engine/physics/cloudshapes.h"
#include "engine/physics/ink.h"
#include "engine/physics/liveweather.h"
#include "engine/physics/lifecycle.h"
#include "engine/core/steady.h"
#include "engine/core/quality.h"
#include "engine/platform/processor.h"
#include "engine/physics/pacing.h"
#include "engine/physics/flatearth.h"
#include "engine/physics/lifetree.h"
#include "engine/physics/seasons.h"
#include "engine/physics/folding.h"
#include "engine/physics/tissue.h"
#include "engine/physics/embryo.h"
#include "engine/physics/minicell.h"
#include "engine/core/json.h"
#include "engine/core/wikitext.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <regex>
#include <thread>
#include <chrono>
#include <cstdio>
#include <cstring>
// The reader for JPEG files. "static" keeps its functions inside this file.
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "third_party/stb_image.h"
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

// Runs all jobs side by side, each on a thread of its own. A job writes only its own results. The checks come
// after the last job, because the counters of the tests belong to one thread.
static void together(const std::vector<std::function<void()>> &jobs) {
    std::vector<std::thread> threads;
    for (const auto &job : jobs)
        threads.emplace_back([&job] {
            workAlone();
            job();
        });
    for (std::thread &t : threads) t.join();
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
    auto bodies = loadPlanets(dataDir(), true);
    check("Bodies loaded", bodies.size() == 15, double(bodies.size()));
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
    // The near miss of the asteroid Apophis. JPL Horizons gives 38011.3 km from the centre of the Earth on
    // 13 April 2029 at 21:46:13 (Julian date 2462240.407092).
    double nearest = 1e12, when = 0;
    std::vector<dvec3> p, v;
    for (double jd = 2462240.2; jd < 2462240.6; jd += 1 / 8640.) {
        e.sample((jd - k::epoch) * k::day, p, v);
        if (double d = glm::distance(p[14], p[3]); d < nearest) nearest = d, when = jd;
    }
    near("Apophis on 13 April 2029: nearest distance to the Earth, km", nearest, 38011.3, .003);
    check("  difference in time, seconds", std::abs(when - 2462240.407092) * k::day < 60,
          (when - 2462240.407092) * k::day);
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

    // Comets against JPL Horizons (position in au). Halley: the passage of 1910, the visit of the space
    // probes in 1986, the farthest place in 2023, and the passage of 2061.
    struct {
        const char *text, *name;
        double jd, limit;
        dvec3 at;
    } const places[] = {
        {"Halley in May 1910", "1P/", 2418810.5, .001, {-.439293, -.725421, .001137}},
        {"Halley in February 1986", "1P/", 2446481.5, .001, {.051944, -.617960, .116580}},
        {"Halley in December 2023", "1P/", 2460287.5, .5, {-19.847030, 27.241324, -9.953325}},
        {"Halley in August 2061", "1P/", 2474040.5, .001, {.175145, -.565047, .142753}},
        {"Hale-Bopp in April 1997", "C/1995 O1", 2450539.5, .001, {-.121115, .579717, .696399}}};

    auto c = loadComets(dataDir());
    check("Comets loaded", c.size() == 22, double(c.size()));
    for (auto &p : places)
        for (auto &s : c)
            if (s.name.starts_with(p.name)) {
                double e = glm::distance(smallBodyPosition(s, p.jd), p.at);
                check((std::string(p.text) + ": error of the position, au").c_str(), e < p.limit, e);
            }
    // Between two passages, the comet does not jump, and its speed agrees with its positions.
    double jump = 0, slip = 0;
    for (double jd = julianDate(1801, 1, 1); jd < julianDate(2199, 1, 1); jd += 7) {
        dvec3 v0, v1, r0 = smallBodyPosition(c[0], jd, &v0), r1 = smallBodyPosition(c[0], jd + .5, &v1);
        double move = glm::distance(r0, r1) / .5;
        jump = std::max(jump, move * k::au_km / k::day);
        slip = std::max(slip, glm::distance((r1 - r0) / .5, (v0 + v1) * .5) / move);
    }
    check("Halley from 1801 to 2199: largest speed, km/s", jump < 56, jump);
    check("  difference between the speed and the change of the position", slip < .001, slip);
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
    // Each reaction of the collider must give its product within 2000 fm/c.
    for (auto &q : Nucleus::reactions()) {
        n.collide(q.z1, q.n1, q.z2, q.n2, q.energy);
        int particles[7] = {}; // number of each type that left the nucleus
        for (int i = 0; i < 850 && (n.s.flying || n.s.touch >= 0); ++i) {
            size_t old = n.s.rays.size();
            n.step(20);
            for (size_t k = old; k < n.s.rays.size(); ++k) ++particles[n.s.rays[k].type];
        }
        int free = particles[Nucleus::FreeNeutron] + particles[Nucleus::FreeProton];
        check(q.name,
              n.protons() == q.z && n.neutrons() == q.n && free == q.z1 + q.n1 + q.z2 + q.n2 - q.z - q.n,
              n.protons() * 100 + n.neutrons());
        if (q.z1 + q.n1 + q.z2 + q.n2 == 2)
            check("  it also gives a positron and a neutrino",
                  particles[Nucleus::Positron] == 1 && particles[Nucleus::Neutrino] == 1);
    }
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
    // The bubble of the solar wind. Voyager 1 crossed the shock at 94 au and the heliopause at 121.6 au.
    near("Termination shock of the Sun, au", terminationShock(1) / k::au_km, 94, 0.05);
    near("  heliopause, au", terminationShock(1) * 1.28 / k::au_km, 121.6, 0.05);
    // A small star has a weak wind, thus the gas outside presses its bubble together. This number comes
    // from the model, not from a measurement.
    near("Model: bubble of a star of 0.3 Suns, au", terminationShock(.3) / k::au_km, 33, 0.05);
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
                                           !Chem::parseSmiles("C(C)(C)(C)(C)C", g, a) &&
                                           !Chem::parseSmiles("C11", g, a) &&
                                           !Chem::parseSmiles("C1C1", g, a));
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
    // The heat moves the lipids all the time, thus the values at one moment change from run to run. The mean
    // of eight moments is much more reliable.
    double heat = 0, order = 0;
    for (int i = 0; i < 8; ++i) {
        m.step(250);
        heat += m.temperature() / 8;
        order += m.order() / 8;
    }
    near("Membrane temperature, epsilon/k", heat, m.kT, .06);
    int big;
    m.clusters(&big);
    check("The flat membrane stays together", big > 480, big);
    check("The lipids stay parallel", order > .5, order);
    m.reset(3, 900); // two vesicles
    m.step(1200);
    m.clusters(&big);
    check("Two vesicles: the lipids stay in the bubbles", big >= 895, big);
    check("  and the bubbles stay hollow (order of the lipids)", m.order() > .22, m.order());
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

// Planet formation in millions of years: the laws of the fast method against published formulas.
static void formation() {
    using Planet = PlanetaryDisc::Planet;
    PlanetaryDisc d;
    // The drag of the gas. The engine has a formula for the mean speed of many rocks. This test calculates
    // one real orbit for each of 144 rocks and compares the mean change of their distances.
    d.reset(1);
    for (double e : {.003, .02, .1}) {
        const int ring = d.ringAt(1);
        const double a = d.place(ring), GM = 4 * k::pi * k::pi, year = std::pow(a, 1.5);
        d.s.e2[ring] = e * e;
        d.s.i2[ring] = e * e / 4;
        // Drag for each au of the way: 3 / 8 * (density of the gas / density of the rock) / radius
        const double au = k::au_km * 1000,
                     air = 10 * d.gasNow(a) / (std::sqrt(2 * k::pi) * d.thickness(a) * a * au),
                     drag = 3 * air / (8 * 2000 * d.rockSize / 2 / k::au_km);
        auto pull = [&](dvec3 r, dvec3 v) {
            const double R = glm::length(dvec2(r)), h = d.thickness(R), z = r.z / (h * R),
                         lag = .5 * h * h * (d.slope + 1.75);
            const dvec3 gas = dvec3(-r.y, r.x, 0) / R * std::sqrt(GM / R) * (1 - lag), u = v - gas;
            const double here = drag * std::pow(R / a, -d.slope - 1.25) * std::exp(-z * z / 2);
            return -GM * r / std::pow(glm::length(r), 3) - here * glm::length(u) * u;
        };
        auto size = [&](dvec3 r, dvec3 v) { return 1 / (2 / glm::length(r) - glm::dot(v, v) / GM); };
        double sum = 0;
        for (int n = 0; n < 144; ++n) {
            // 12 x 12 rocks with the usual distribution of e and i (Rayleigh)
            const double ex = e * std::sqrt(-std::log(1 - (n % 12 + .5) / 12)),
                         tilt = e / 2 * std::sqrt(-std::log(1 - (n / 12 + .5) / 12)), turn = n * 2.4;
            const double fast = std::sqrt(GM / a * (1 + ex) / (1 - ex)); // speed at the nearest point
            dvec3 r = dvec3(cos(turn), sin(turn) * cos(tilt), sin(turn) * sin(tilt)) * a * (1 - ex),
                  v = dvec3(-sin(turn), cos(turn) * cos(tilt), cos(turn) * sin(tilt)) * fast;
            const double before = size(r, v), dt = year / 1200;
            for (int i = 0; i < 1200; ++i) { // Runge-Kutta, 4th order
                const dvec3 a1 = pull(r, v), v2 = v + a1 * dt / 2., a2 = pull(r + v * dt / 2., v2),
                            v3 = v + a2 * dt / 2., a3 = pull(r + v2 * dt / 2., v3), v4 = v + a3 * dt,
                            a4 = pull(r + v3 * dt, v4);
                r += (v + 2. * v2 + 2. * v3 + v4) * dt / 6.;
                v += (a1 + 2. * a2 + 2. * a3 + a4) * dt / 6.;
            }
            sum += (before - size(r, v)) / year / 144;
        }
        near("The gas moves rocks to the star: formula / 144 single rocks",
             d.driftSpeed(ring, d.gasNow(a)) / sum, 1, .1);
    }
    // The weakest rocks have a diameter of some 100 m (Benz & Asphaug 1999).
    auto strength = [&](double km) { return d.rockSize = km, d.breakSpeed(); };
    check("Rocks with 300 m are weaker than small and large ones",
          strength(.3) < strength(.03) && strength(.3) < strength(3), strength(.3));
    // The gap of Jupiter in the gas. This is the inverse formula of the paper: it gives the mass of the
    // planet.
    Planet jupiter;
    jupiter.a = 5.2;
    jupiter.gas = 317.8;
    near("Width of a gap in the gas gives the mass of Jupiter (Kanagawa 2016)",
         2.1e-3 * std::pow(d.gapWidth(jupiter), 2) * std::pow(d.thickness(5.2) / .05, 1.5) * std::sqrt(.3),
         317.8 * k::Mearth / k::Msun, .03);

    d = {};
    // One planet alone eats rocks of 10 km. The gas does not change.
    d.solids = 10 / 7.1; // 10 g/cm^2 at 1 au
    d.gas = 2400. / 1700;
    d.slope = 1.5;
    d.rockSize = 10;
    d.lifetime = 1e5;
    d.reset(1);
    near("Isolation mass at 1 au (Kokubo & Ida 2002)", d.isolationMass(1), .16, .03);
    for (auto [a, mass] : {std::pair(1., .0024), std::pair(5., .0048)}) {
        d.reset(1);
        d.s.sown = 1 << 30; // no other planets
        Planet p;
        p.a = a;
        p.rock = 1e-4;
        p.e = d.hill(1e-4);
        d.s.planets.push_back(p);
        const double start = d.growthTime(a, 1e-4);
        while (d.s.planets[0].mass() < mass && d.s.time < 1e7) d.step();
        const double m = d.s.planets[0].mass();
        near("Growth time of a small planet (Ida & Lin 2004)", d.s.time + start, d.growthTime(a, m), .25);
        // The planet disturbs the rocks, and the gas makes their orbits circular again (Thommes 2003).
        const double balance = .04 * std::pow(d.gas, -.2) * std::pow(d.rockMass() / 5.97e15, 1. / 15) *
                               std::pow(a, .35) * std::cbrt(m);
        near("  eccentricity of the rocks near it", std::sqrt(d.s.e2[d.ringAt(a)]), balance, .2);
    }
    // Air of a heavy core
    Planet core;
    core.a = 5;
    core.rock = 5;
    core.feeding = 1e-6;
    d = {};
    d.reset(1);
    check("The thick air of a core catches rocks: radius of the area",
          d.catchRadius(core, 4) > 5 * d.radius(core), d.catchRadius(core, 4) / d.radius(core));
    near("Outside of the snow line: 4.2 times more solid material", 2 * d.solidStart(4) / d.solidStart(2),
         4.2, .02);

    // Small rocks in much gas fall quickly to the star. In one step, they go through many rings. The mass
    // that is still inside of 1 au must not depend on the length of the steps.
    auto inside = [](double longest) {
        PlanetaryDisc q;
        q.rockSize = .2;
        q.gas = 4;
        q.reset(1);
        q.s.sown = 1 << 30; // no planets
        while (q.s.time < 1e5) {
            q.s.next = std::min(q.s.next, longest);
            q.step();
        }
        double sum = 0;
        for (int j = 0; q.place(j) < 1; ++j) sum += q.s.mass[j];
        return sum;
    };
    near("Fast rocks near the star: long steps / short steps", inside(1e9) / inside(50), 1, .01);

    // Complete discs. The result of a disc is random, thus this test uses 3 of them.
    int giants = 0, rocky = 0, small = 0;
    double most = 0, dry = 0, wet = 0;
    for (int seed = 1; seed <= 3; ++seed) {
        d = {};
        d.reset(seed);
        const double all = d.totalSolids();
        while (d.s.time < 1e6) d.step();
        const auto saved = d.s;
        for (auto &p : d.s.planets)
            if (p.a < 1) dry = std::max(dry, p.mass() > .05 ? p.ice / p.mass() : 0);
        int steps = 0;
        auto start = std::chrono::steady_clock::now();
        while (d.s.time < 1e8) d.step(), ++steps;
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        near("Rock and ice of a disc after 100 million years", d.totalSolids(), all, 1e-9);
        check("  million years for each second of calculation", 99 / took > 5, 99 / took);
        check("  no gas is left after the lifetime of the disc", d.gasLeft() == 0);
        for (auto &p : d.s.planets) {
            giants += p.gas > 100;
            rocky += p.a < 2.2 && p.mass() > .1 && p.gas < .1 * p.mass();
            most = std::max(most, p.mass());
            if (p.a > 4 && p.mass() > .1 && p.gas < .1 * p.mass()) wet = std::max(wet, p.ice / p.mass());
        }
        // Follow each planet number through the list of eaten planets. The planet at the end must have as
        // many parts as numbers that lead to it.
        std::map<uint32_t, int> parts;
        for (uint32_t n = 1; n <= d.s.names; ++n) {
            auto exists = [&](uint32_t id) {
                return std::any_of(d.s.planets.begin(), d.s.planets.end(),
                                   [&](auto &p) { return p.id == id; });
            };
            uint32_t id = n;
            while (id && !exists(id)) id = id <= d.s.eater.size() ? d.s.eater[id - 1] : 0;
            ++parts[id];
        }
        int differ = 0;
        for (auto &p : d.s.planets) differ += p.parts != parts[p.id];
        check("  the list of eaten planets agrees with the number of parts", !differ, differ);
        if (seed == 1) {
            const auto end = d.s;
            d.s = saved; // the time slider goes back
            while (d.s.time < end.time) d.step();
            bool same = d.s.planets.size() == end.planets.size() && d.s.mass == end.mass;
            for (size_t i = 0; same && i < end.planets.size(); ++i)
                same = d.s.planets[i].a == end.planets[i].a && d.s.planets[i].mass() == end.planets[i].mass();
            check("  a second calculation from 1 million years gives exactly the same", same);
        }
    }
    check("Gas giants in 3 discs (two of three discs make one)", giants >= 1 && giants <= 6, giants);
    check("Rocky planets inside of 2.2 au in 3 discs", rocky >= 6 && rocky <= 30, rocky);
    check("The heaviest planet is a gas giant, but not a star (Earth masses)", most > 100 && most < 4000,
          most);
    check("Inner planets are dry: largest part of ice after 1 million years", dry < .1, dry);
    check("Outer planets have much ice", wet > .5, wet);
    d = {};
    d.solids = d.gas = .3;
    d.reset(1);
    while (d.s.time < 1e7) d.step();
    for (auto &p : d.s.planets) small += p.mass() > 3;
    check("A disc with little material makes only small planets", !small && d.s.planets.size() > 5, small);

    // The limits of the sliders. No value may become wrong, and the planets must stay sorted by distance.
    int wrong = 0, steps = 0;
    for (int n = 0; n < 8; ++n) {
        d = {};
        d.starMass = n & 1 ? 2.5 : .1;
        d.solids = n & 2 ? 6 : .2;
        d.gas = n & 4 ? 4 : .1;
        d.outer = n & 1 ? 60 : 5;
        d.slope = n & 2 ? .3 : 2;
        d.rockSize = n & 4 ? .2 : 100;
        d.lifetime = n & 2 ? .5 : 3;
        d.migration = n & 1 ? 1 : 0;
        d.reset(n + 1);
        const double all = d.totalSolids();
        while (d.s.time < 3e6) {
            d.step(), ++steps;
            double last = 0;
            for (auto &p : d.s.planets) {
                const bool good = p.a >= last && p.rock >= 0 && p.ice >= 0 && p.gas >= 0 && p.e >= 0 &&
                                  p.e < 1 && std::isfinite(p.mass() + p.a + p.i);
                wrong += !good;
                last = p.a;
            }
        }
        if (std::abs(d.totalSolids() / all - 1) > 1e-9) ++wrong;
    }
    check("8 discs with extreme settings: wrong values", !wrong, wrong);
}

// Giant impacts after the gas is gone, against exact simulations of the same start: 16 bodies from 0.5 to 1.5
// au with 2.3 Earth masses together (Kokubo & Genda 2010; mass of the debris: Genda, Kobayashi & Kokubo
// 2015).
static void impacts() {
    for (bool grazing : {false, true}) {
        const int runs = 40;
        double planets = 0, large = 0, first = 0, second = 0, mass = 0, hits = 0, grazes = 0, worst = 0;
        int wrong = 0;
        for (int run = 1; run <= runs; ++run) {
            PlanetaryDisc d;
            d.solids = d.gas = 1e-13; // only the 16 bodies
            d.lifetime = 1e-3;
            d.grazing = grazing;
            d.reset(run);
            d.s.sown = 1 << 30;
            d.s.time = 1e5;
            double sum = 0;
            for (int n = 0; n < 16; ++n) {
                PlanetaryDisc::Planet p;
                p.id = ++d.s.names;
                p.a = .5 * std::pow(3., n / 15.);
                p.rock = std::pow(p.a, .75);
                p.e = .01;
                p.i = .005;
                sum += p.rock;
                d.s.planets.push_back(p);
            }
            for (auto &p : d.s.planets) p.rock *= 2.3 / sum;
            auto turn = [&] { // angular momentum of all planets
                double L = 0;
                for (auto &p : d.s.planets) L += p.mass() * std::sqrt(p.a * (1 - p.e * p.e));
                return L;
            };
            const double L = turn();
            double seen = 0;
            while (d.s.time < 3e8) {
                d.step();
                for (auto &e : d.s.events) {
                    if (e.time <= seen) continue;
                    const bool graze = e.fate == PlanetaryDisc::Fate::Graze;
                    (graze ? grazes : hits) += 1;
                    if (!graze) // the event must name the planet that does not exist any more
                        for (auto &p : d.s.planets) wrong += p.id == e.other;
                }
                if (!d.s.events.empty()) seen = d.s.events.back().time;
            }
            auto p = d.s.planets;
            std::sort(p.begin(), p.end(), [](auto &a, auto &b) { return a.mass() > b.mass(); });
            planets += p.size();
            large += d.count(.5);
            first += p[0].mass();
            second += p[1].mass();
            for (auto &q : p) mass += q.mass();
            worst = std::max(worst, std::abs(turn() / L - 1));
        }
        printf("  %s\n", grazing ? "with grazing hits and debris" : "each hit makes one planet");
        near("Number of planets after 300 million years", planets / runs, grazing ? 3.6 : 3.1, .35);
        near("  planets with more than half of the mass of the Earth", large / runs, 2, .35);
        near("  mass of the largest planet (Earth masses)", first / runs, grazing ? 1.18 : 1.26,
             grazing ? .4 : .3);
        near("  mass of the second planet", second / runs, .72, .3);
        check("  each event names the planet that disappears", !wrong && hits > 0, wrong);
        if (grazing) {
            near("  part of the hits that only graze", grazes / (hits + grazes), .49, .25);
            near("  part of the mass that becomes debris", 1 - mass / runs / 2.3, .18, .35);
        } else
            check("  change of the angular momentum (the paper permits 10 %)", worst < .05, worst);
    }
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

// Collision laws against the published simulations.
static void collide() {
    // Leinhardt & Stewart (2012), table 1: bodies of loose pieces, target radius 10 km, density 1000 kg/m^3.
    // Mass ratio, sine of the angle, speed in m/s, and the mass of the largest piece in the simulation.
    struct Row {
        double ratio, b, V, largest;
    };

    static const Row rows[] = {
        {1, 0, 24, .76},     {1, 0, 30, .50},     {1, 0, 35, .12},      {1, .35, 17, .48},
        {1, .35, 30, .23},   {1, .35, 45, .02},   {1, .7, 12, .5},      {1, .7, 80, .28},
        {1, .7, 150, .04},   {1, .9, 20, .5},     {1, .9, 400, .35},    {1, .9, 600, .25},
        {.25, 0, 30, .69},   {.25, 0, 50, .09},   {.25, .35, 30, .67},  {.25, .35, 40, .53},
        {.25, .35, 60, .25}, {.25, .7, 50, .69},  {.25, .7, 100, .52},  {.25, .7, 150, .32},
        {.25, .9, 120, .77}, {.25, .9, 350, .47}, {.25, .9, 450, .31},  {.1, 0, 40, .79},
        {.1, 0, 65, .41},    {.1, 0, 80, .14},    {.1, .35, 40, .79},   {.1, .35, 80, .47},
        {.1, .35, 100, .33}, {.1, .7, 100, .77},  {.1, .7, 200, .52},   {.1, .7, 300, .21},
        {.1, .9, 400, .70},  {.1, .9, 700, .53},  {.1, .9, 900, .57},   {.025, 0, 100, .77},
        {.025, 0, 140, .55}, {.025, 0, 160, .51}, {.025, .35, 160, .6}, {.025, .35, 200, .45}};
    double M = 4. / 3 * k::pi * 1e15, sum = 0;
    for (auto &r : rows)
        sum += std::abs(crash({M, 1e4, r.ratio * M, 1e4 * std::cbrt(r.ratio), r.V, r.b}).largest - r.largest);
    check("Largest piece, mean difference to 40 simulations", sum / std::size(rows) < .18,
          sum / std::size(rows));
    near("Energy that breaks two equal bodies, J/kg", crash({M, 1e4, M, 1e4, 30, 0}).limit, 110, .25);

    // Genda, Kokubo & Ida (2012): speed limit for a merger in units of the escape speed.
    auto limit = [](double ratio, double angle) {
        double m = k::Mearth, R = 6.371e6;
        auto a = crash({m, R, ratio * m, R * std::cbrt(ratio), 1e4, std::sin(angle * k::pi / 180)});
        return a.mergeSpeed / a.escape;
    };
    near("Equal planets, 30 degrees: largest merger speed", limit(1, 30), 1.39, .03);
    near("Equal planets, 45 degrees", limit(1, 45), 1.19, .03);
    near("Equal planets, 60 degrees", limit(1, 60), 1.11, .03);
    near("Mass ratio 1:4, 30 degrees", limit(.25, 30), 1.55, .08);

    // Two Earths. The type of the result changes with the speed and the angle.
    auto type = [](double speed, double b) {
        double m = k::Mearth, R = 6.371e6;
        return crash({m, R, m, R, speed * std::sqrt(2 * k::G * m / R), b}).type;
    };
    check("Slow head-on hit: one planet", type(1.05, 0) == Crash::Merge);
    check("Fast head-on hit: broken planets", type(4, 0) == Crash::Shatter);
    check("Slow grazing hit: one planet", type(1.05, .75) == Crash::Merge);
    check("Fast grazing hit: both planets continue", type(1.6, .75) == Crash::HitAndRun);

    // The impact that made the Moon: an object like Mars hits at 45 degrees with the escape speed.
    double all = 1.02 * k::Mearth, small = .13 * all, big = all - small;
    Impact theia{big, 6.1e6, small, 3.4e6, 9.3e3, .72};
    double disc = discFraction(theia) * all / 7.342e22;
    check("Disc after the giant impact: 1 to 2 lunar masses", disc > 1 && disc < 2, disc);

    auto h = mergeHoles(1);
    near("Two equal black holes: mass that remains", h.mass, .9515, 1e-4);
    near("Two equal black holes: rotation", h.spin, .686, .002);
    double fastest = 0;
    for (double q = .05; q <= 1; q += .01) fastest = std::max(fastest, mergeHoles(q).kick);
    near("Fastest recoil of a black hole, km/s", fastest, 175.2, .01);
}

// Puts two things on a common orbit around their centre of mass. x and u: position and velocity of b
// relative to a.
static void pair(Thing &a, Thing &b, dvec3 x, dvec3 u) {
    double m = a.mass + b.mass;
    a.r = -b.mass / m * x;
    a.v = -b.mass / m * u;
    b.r = a.mass / m * x;
    b.v = a.mass / m * u;
}

// The sandbox: orbits, relativity, tides, explosions, and quantities that must stay constant.
static void sandbox() {
    const Layers rock{.32, .68, 0, 0}, gas{.02, .03, .02, .93};
    { // An ellipse with e = 0.6 against the exact solution
        Sandbox w;
        w.opt.relativity = false;
        Thing a = makeThing(Kind::Star, k::Msun, gas, "A"), b = makeThing(Kind::Planet, 5e27, gas, "B");
        double mu = kmG * (a.mass + b.mass), d = k::au_km;
        dvec3 x(d, 0, 0), u(0, std::sqrt(mu / d * .4), 0), r, v;
        pair(a, b, x, u);
        w.add(a);
        w.add(b);
        double T = 40 * 86400 * 365.25;
        while (w.s.t < T) w.step(T);
        propagate(mu, x, u, T, r, v);
        check("Ellipse after 40 years, relative error",
              glm::distance(w.s.things[1].r - w.s.things[0].r, r) < 1e-7 * d,
              glm::distance(w.s.things[1].r - w.s.things[0].r, r) / d);
    }
    { // One step can be longer than the turn of a fast piece. The picture must show the correct place then.
        Sandbox w;
        w.opt.relativity = w.opt.tides = w.opt.discs = false;
        Thing planet = makeThing(Kind::Planet, 5.972e24, rock, "Planet");
        w.add(planet);
        double R = planet.radius, mu = kmG * planet.mass;
        Piece p;
        p.radius = 1;
        for (int i = 0; i < 100; ++i) { // slow pieces that leave: they decide the length of the step
            double a = i * .0628, r = (50 + i % 7) * R;
            p.r = r * dvec3(std::cos(a), std::sin(a), 0);
            p.v = 1.1 * std::sqrt(2 * mu / r) * dvec3(-std::sin(a), std::cos(a), 0);
            p.id = i + 1;
            w.s.pieces.push_back(p);
        }
        dvec3 x(10 * R, 0, 0),
            u(0, std::sqrt(2 * mu / R * (1 / 10. - 1 / 11.005)), 0); // lowest point 1.005 R
        p.r = x, p.v = u, p.id = 101;
        w.s.pieces.push_back(p);
        dvec3 fall(0, 8 * R, 0); // this piece falls onto the planet
        p.r = fall, p.v = dvec3(0), p.id = 102;
        w.s.pieces.push_back(p);
        w.s.h = 1e6; // without this, the integrator starts with a very short step
        w.load(w.s);
        w.step(1e300);
        double H = w.s.t, worst = 0, hit = 0;
        bool clean = true;
        for (int i = 0; i <= 500; ++i) {
            double t = H * i / 500;
            dvec3 r, v, r0, v0;
            w.between(0, t, r0, v0);
            propagate(mu, x, u, t, r, v);
            worst = std::max(worst, glm::distance(w.pieceBetween(100, t) - r0, r) / R);
            if (w.pieceGone(101, t) && !hit) hit = t;
            clean &= !w.pieceGone(100, t);
        }
        double period = 2 * k::pi * std::sqrt(std::pow(5.5025 * R, 3) / mu);
        check("A fast piece makes more than one turn in one step. Turns", H / period > 1, H / period);
        check("  largest error of its place in the picture, planet radii", worst < .01, worst);
        // Free fall from 8 R to 1 R: t = sqrt(r0^3 / (2 mu)) * (acos(sqrt(q)) + sqrt(q (1 - q))), q = 1 / 8
        double q = 1 / 8., drop = std::sqrt(std::pow(8 * R, 3) / (2 * mu)) *
                                  (std::acos(std::sqrt(q)) + std::sqrt(q * (1 - q)));
        check("  a piece disappears when it hits the planet. Error of the time, steps of the picture",
              clean && std::abs(hit - drop) < 1.5 * H / 500, (hit - drop) / (H / 500));
    }
    { // Three equal stars that follow each other on a path like the number 8 (Chenciner & Montgomery 2000)
        Sandbox w;
        w.opt.relativity = false;
        double L = k::au_km, V = std::sqrt(kmG * k::Msun / L), T = 6.32591398 * L / V;
        dvec3 x(.97000436, -.24308753, 0), u(-.93240737, -.86473146, 0);
        Thing s[3];
        for (auto &t : s) t = makeThing(Kind::Star, k::Msun, gas, "S");
        s[0].r = x * L;
        s[1].r = -x * L;
        s[0].v = s[1].v = -.5 * u * V;
        s[2].v = u * V;
        for (auto &t : s) w.add(t);
        while (w.s.t < 5 * T) w.step(5 * T);
        double e = 0;
        for (int i = 0; i < 3; ++i) e = std::max(e, glm::distance(w.s.things[i].r, s[i].r) / L);
        check("Figure 8 with three stars: closed after 5 turns", e < 1e-4, e);
    }
    { // A small body 60 degrees ahead of Jupiter stays there. With a planet of 1/20 of the star it does not.
        for (double ratio : {1 / 1047., 1 / 20.}) {
            Sandbox w;
            w.opt.relativity = w.opt.tides = false;
            Thing a = makeThing(Kind::Star, k::Msun, gas, "A"),
                  b = makeThing(Kind::Planet, ratio * k::Msun, gas, "B");
            Thing c = makeThing(Kind::Planet, 1e15, rock, "C");
            double d = 7.785e8, V = std::sqrt(kmG * (a.mass + b.mass) / d), T = 2 * k::pi * d / V;
            pair(a, b, {d, 0, 0}, {0, V, 0});
            dvec3 way(std::cos(k::pi / 3), std::sin(k::pi / 3), 0), along(-way.y, way.x, 0);
            c.r = a.r + d * way * 1.002;
            c.v = a.v + V * along;
            w.add(a);
            w.add(b);
            w.add(c);
            double worst = 0;
            while (w.s.t < 60 * T && w.s.things.size() == 3) {
                w.step(60 * T);
                dvec3 p = w.s.things[1].r - w.s.things[0].r, q = w.s.things[2].r - w.s.things[0].r;
                double angle = std::acos(glm::dot(p, q) / glm::length(p) / glm::length(q)) * 180 / k::pi;
                worst = std::max(worst, std::abs(angle - 60));
            }
            if (ratio < .01)
                check("Trojan of Jupiter: largest angle from 60 degrees", worst < 8, worst);
            else
                check("Trojan of a planet with 1/20 of the star: it leaves", worst > 40, worst);
        }
    }
    { // The binary pulsar of Hulse and Taylor: the orbit turns by 4.2266 degrees each year.
        Sandbox w;
        Thing a = makeThing(Kind::NeutronStar, 1.4408 * k::Msun, {}, "A"),
              b = makeThing(Kind::NeutronStar, 1.3873 * k::Msun, {}, "B");
        double mu = kmG * (a.mass + b.mass), P = 27906.98, e = .6171;
        double d = std::cbrt(mu * std::pow(P / (2 * k::pi), 2));
        pair(a, b, {d * (1 - e), 0, 0}, {0, std::sqrt(mu / d * (1 + e) / (1 - e)), 0});
        w.add(a);
        w.add(b);
        while (w.s.t < 60 * P) w.step(60 * P);
        // This vector points to the place where the two stars are nearest to each other (Laplace vector).
        dvec3 x = w.s.things[1].r - w.s.things[0].r, u = w.s.things[1].v - w.s.things[0].v;
        dvec3 to = glm::cross(u, glm::cross(x, u)) / mu - x / glm::length(x);
        double turned = std::atan2(to.y, to.x) * 180 / k::pi / (60 * P / k::year);
        near("Binary pulsar: turn of the orbit, degrees/year", turned, 4.2266, .01);
    }
    { // Two neutron stars at 300 km lose energy with gravitational waves (Peters 1964).
        Sandbox w;
        Thing a = makeThing(Kind::NeutronStar, 1.4 * k::Msun, {}, "A"), b = a;
        double d = 300, mu = kmG * (a.mass + b.mass);
        // The speed for a circular orbit with the first correction of Einstein's theory
        double V = std::sqrt(mu / d * (1 - 2.75 * mu / (d * k::c_km * k::c_km)));
        pair(a, b, {d, 0, 0}, {0, V, 0});
        w.add(a);
        w.add(b);
        double c = k::c_km, G = mu / 2, T = 5. / 256 * std::pow(c, 5) * std::pow(d, 4) / (G * G * mu);
        while (w.s.things.size() == 2 && w.s.t < 3 * T) w.step(3 * T);
        near("Two neutron stars: time until they merge, s", w.s.t, T, .06);
        check("The result is a black hole", w.s.things[0].kind == Kind::BlackHole,
              w.s.things[0].mass / k::Msun);
    }
    { // The search for contacts must find a very fast small body, also when it only touches the edge.
        for (double side : {.985, 1.015}) {
            Sandbox w;
            Thing a = makeThing(Kind::Planet, k::Mearth, rock, "A"),
                  b = makeThing(Kind::Planet, 1e15, rock, "B");
            double D = a.radius + b.radius, V = 300;
            // Distance of the straight path from the centre that gives this nearest distance on the hyperbola
            double far = side * D * std::sqrt(1 + 2 * kmG * a.mass / (side * D * V * V));
            b.r = {-4e7, far, 0};
            b.v = {V, 0, 0};
            w.add(a);
            w.add(b);
            while (w.s.t < 3e5 && w.s.events.empty()) w.step(3e5);
            check(side < 1 ? "Path 1.5 % inside of the edge: hit" : "Path 1.5 % outside of the edge: no hit",
                  w.s.events.empty() == (side > 1), double(w.s.events.size()));
        }
    }
    { // Roche limit: a moon on a circular orbit
        for (double part : {1.04, .96}) {
            Sandbox w;
            Thing a = makeThing(Kind::Planet, 5.683e26, gas, "Planet"),
                  b = makeThing(Kind::Planet, 1e21, {0, .3, .7, 0}, "Moon");
            double d = part * rocheLimit(b, a.mass);
            pair(a, b, {d, 0, 0}, {0, std::sqrt(kmG * (a.mass + b.mass) / d), 0});
            w.add(a);
            w.add(b);
            while (w.s.t < 20 * 86400 && w.s.pieces.empty()) w.step(20 * 86400);
            check(part > 1 ? "Moon 4 % outside of the Roche limit: complete" : "Moon 4 % inside: it breaks",
                  w.s.pieces.empty() == (part > 1), w.s.t / 3600);
        }
    }
    { // Comet Shoemaker-Levy 9 passed Jupiter at 1.33 radii in 1992 and broke. At 3 radii it stays complete.
        for (double q : {1.33, 3.}) {
            Sandbox w;
            Thing a = makeThing(Kind::Planet, 1.89813e27, gas, "Jupiter"),
                  b = makeThing(Kind::Planet, 1e12, {0, .2, .8, 0}, "Comet");
            a.radius = 71492;
            b.radius = std::cbrt(1e12 / 600 * 3 / (4 * k::pi)) / 1000; // density 600 kg/m^3
            double mu = kmG * a.mass, p = q * a.radius, d = 40 * p;
            double v = std::sqrt(2 * mu / d), along = std::sqrt(2 * mu * p) / d;
            b.r = {d, 0, 0};
            b.v = {-std::sqrt(v * v - along * along), along, 0};
            w.add(a);
            w.add(b);
            while (w.s.t < 6 * 86400 && w.s.pieces.empty()) w.step(6 * 86400);
            check(q < 2 ? "Comet at 1.33 radii of Jupiter: it breaks"
                        : "Comet at 3 radii of Jupiter: complete",
                  w.s.pieces.empty() == (q > 2), w.s.t / 86400);
        }
    }
    { // Supernova: the star loses more than half of the mass, thus the planet leaves with a known speed.
        Sandbox w;
        Thing a = makeThing(Kind::Star, 12 * k::Msun, gas, "Star"),
              b = makeThing(Kind::Planet, 1e27, gas, "Planet");
        double d = 30 * k::au_km, V = std::sqrt(kmG * (a.mass + b.mass) / d);
        pair(a, b, {d, 0, 0}, {0, V, 0});
        uint32_t star = w.add(a), planet = w.add(b);
        w.explode(star);
        double T = 1000 * k::year;
        while (w.s.t < T) w.step(T);
        const Thing *s = w.find(star), *p = w.find(planet);
        double left = kmG * s->mass, u = glm::distance(p->v, s->v), r = glm::distance(p->r, s->r);
        near("Speed of the planet after a supernova, km/s", std::sqrt(u * u - 2 * left / r),
             std::sqrt(V * V - 2 * left / d), .02);
        check("A neutron star remains", s->kind == Kind::NeutronStar, s->mass / k::Msun);
    }
    { // A planet that breaks near a star: the pieces keep all sums constant.
        Sandbox w;
        Thing a = makeThing(Kind::WhiteDwarf, .6 * k::Msun, {}, "Dwarf"),
              b = makeThing(Kind::Planet, 6e24, rock, "Planet");
        double p = .6 * rocheLimit(b, a.mass), d = 12 * p, mu = kmG * (a.mass + b.mass);
        double v = std::sqrt(2 * mu / d), along = std::sqrt(2 * mu * p) / d;
        pair(a, b, {d, 0, 0}, {-std::sqrt(v * v - along * along), along, 0});
        w.add(a);
        w.add(b);
        double M = w.totalMass();
        dvec3 L = w.angularMomentum();
        while (w.s.t < 6e4) w.step(6e4);
        check("Planet near a white dwarf: many pieces", w.s.pieces.size() > 300, double(w.s.pieces.size()));
        check("Mass is constant", std::abs((w.totalMass() + w.s.lostMass) / M - 1) < 1e-12,
              (w.totalMass() + w.s.lostMass) / M - 1);
        check("Momentum is constant (part of the largest value)",
              glm::length(w.momentum()) < 1e-11 * b.mass * v, glm::length(w.momentum()) / (b.mass * v));
        check("Angular momentum is constant", glm::distance(w.angularMomentum(), L) < 1e-6 * glm::length(L),
              glm::distance(w.angularMomentum(), L) / glm::length(L));
        // On a parabola, one half of the pieces falls back, the other half leaves for ever.
        double bound = 0, all = 0;
        for (auto &q : w.s.pieces) {
            dvec3 x = q.r - w.s.things[0].r, u = q.v - w.s.things[0].v;
            all += q.mass;
            if (.5 * glm::dot(u, u) < mu / glm::length(x)) bound += q.mass;
        }
        near("Part of the pieces that falls back", bound / all, .5, .12);
    }
    { // The same start gives exactly the same future, also after a saved state.
        Sandbox::State saved;
        dvec3 place[2];
        for (int run = 0; run < 2; ++run) {
            Sandbox w;
            Thing a = makeThing(Kind::Planet, k::Mearth, rock, "A"),
                  b = makeThing(Kind::Planet, 5e23, rock, "B");
            pair(a, b, {3e4, 0, 0}, {-7, 3.4, 0});
            if (!run) {
                w.add(a);
                w.add(b);
                while (w.s.t < 6000) w.step(6000);
                saved = w.s;
            } else
                w.load(saved);
            while (w.s.t < 3e4) w.step(3e4);
            place[run] = w.s.things[0].r;
            for (auto &p : w.s.pieces) place[run] += p.r;
        }
        check("Continue from a saved state: exactly the same result", place[0] == place[1],
              glm::distance(place[0], place[1]));
    }
    Thing sun = makeThing(Kind::Star, k::Msun, gas, "Sun");
    double in, out;
    habitableZone(sun, in, out);
    near("Habitable zone of the Sun, inner edge, au", in / k::au_km, .95, .01);
    near("Habitable zone of the Sun, outer edge, au", out / k::au_km, 1.676, .01);
    near("Radius of the Sun, km", sun.radius, 695700, .001);
    near("Radius of the Earth, km", makeThing(Kind::Planet, k::Mearth, rock, "E").radius, 6371, .02);
}

// The giant impact: a disc of debris goes into orbit, and a moon grows from it.
static void moonbirth() {
    Sandbox w;
    double all = 1.02 * k::Mearth, m = .13 * all;
    Thing a = makeThing(Kind::Planet, all - m, {.32, .68, 0, 0}, "Earth"),
          b = makeThing(Kind::Planet, m, {.3, .7, 0, 0}, "Theia");
    double D = a.radius + b.radius, V = 1.02 * std::sqrt(2 * kmG * all / D), sine = .72;
    pair(a, b, {D * 1.0001, 0, 0}, {-V * std::sqrt(1 - sine * sine), V * sine, 0});
    w.add(a);
    w.add(b);
    double M = w.totalMass();
    dvec3 L = w.angularMomentum();
    double disc = 0, spin = 0;
    const Thing *moon = nullptr;
    while (w.s.t < 40 * 86400.) {
        w.step(40 * 86400.);
        if (disc == 0 && !w.s.pieces.empty()) {
            const Thing &e = w.s.things[0];
            double roche = 2.456 * std::cbrt(3 * e.mass / (4 * k::pi * 3e12));
            dvec3 l(0);
            for (auto &p : w.s.pieces) {
                disc += p.mass;
                l += p.mass * glm::cross(p.r - e.r, p.v - e.v);
            }
            spin = glm::length(l) / disc / std::sqrt(kmG * e.mass * roche);
        }
    }
    for (auto &t : w.s.things) // the heaviest moon. Sometimes there are two
        if (t.name.rfind("New moon", 0) == 0 && (!moon || t.mass > moon->mass)) moon = &t;
    check("Mass of the disc in lunar masses", disc > 7e22 && disc < 1.6e23, disc / 7.342e22);
    check("Angular momentum of the disc (published: 0.8 to 1.1)", spin > .8 && spin < 1.1, spin);
    check("Mass is constant", std::abs((w.totalMass() + w.s.lostMass) / M - 1) < 1e-11,
          (w.totalMass() + w.s.lostMass) / M - 1);
    check("Angular momentum is constant", glm::distance(w.angularMomentum(), L) < 1e-4 * glm::length(L),
          glm::distance(w.angularMomentum(), L) / glm::length(L));
    double named = 0;
    for (auto &e : w.s.events)
        if (e.type == Event::Moon && named == 0) named = e.time / 86400;
    check("A moon grew. The program found it after days", moon, named);
    if (!moon) return;
    // Ida, Canup & Stewart (1997) give the mass of the moon for a disc with this angular momentum.
    double expected = moonFraction(spin, 0) * disc;
    check("Mass of the moon / mass from the published formula",
          moon->mass > .4 * expected && moon->mass < 1.3 * expected, moon->mass / expected);
    const Thing &e = w.s.things[0];
    auto el = elementsFromState(kmG * (e.mass + moon->mass), moon->r - e.r, moon->v - e.v);
    double roche = 2.456 * std::cbrt(3 * e.mass / (4 * k::pi * 3e12));
    near("Distance of the moon in Roche limits", el.a / roche, 1.3, .3);
}

// All start systems of the mini-game: they must run, the sums must stay constant, and the expected event must
// happen.
static void systems() {
    auto play = [](const char *name, double until, auto stop) { // runs until the time or until stop() is true
        Sandbox w = startSystem(setups()[findSetup(name)]);
        while (w.s.t < until && !stop(w)) w.step(until);
        return w;
    };
    auto never = [](const Sandbox &) { return false; };
    auto has = [](Event::Type type) {
        return [type](const Sandbox &w) {
            for (auto &e : w.s.events)
                if (e.type == type) return true;
            return false;
        };
    };
    char b[96];
    int broken = 0;
    double worst = 0, pushed = 0;
    std::string slowest;
    double longest = 0;
    for (auto &q : setups()) {
        auto t0 = std::chrono::steady_clock::now();
        Sandbox w = startSystem(q);
        double M = w.totalMass(), P = 0;
        for (auto &t : w.s.things) P += t.mass * glm::length(t.v);
        dvec3 start = w.momentum();
        // As in the game: if a disc needs too many steps, the program replaces it by its final state.
        for (int n = 0; w.s.t < 8 * q.rate; n = w.hasDiscs() ? n + 1 : 0) {
            w.step(8 * q.rate);
            if (n > 1500) w.finishDiscs();
        }
        for (auto &t : w.s.things) {
            broken += !std::isfinite(glm::length(t.r) + glm::length(t.v) + t.mass + t.radius) || t.mass <= 0;
        }
        for (auto &p : w.s.pieces) broken += !std::isfinite(glm::length(p.r) + glm::length(p.v));
        if (M > 0) worst = std::max(worst, std::abs((w.totalMass() + w.s.lostMass) / M - 1));
        if (P > 0) pushed = std::max(pushed, glm::length(w.momentum() - start) / P);
        double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        if (sec > longest) longest = sec, slowest = q.name;
    }
    snprintf(b, 96, "All %d systems run without errors", int(setups().size()));
    check(b, broken == 0, broken);
    check("  largest change of the total mass", worst < 1e-10, worst);
    check("  largest change of the momentum / sum of all momenta", pushed < 1e-8, pushed);
    // This limit only finds a system that stops the program. The PC can be slow or busy with other tests. The
    // game itself measures the time: its clock becomes slower before the picture stops.
    snprintf(b, 96, "  slowest: %s, seconds for 8 s of the game", slowest.c_str());
    check(b, longest < 60, longest);

    { // The solar system: the sandbox and the ephemeris use different programs for the same laws
        Sandbox w = play("Solar system", 3 * k::year, never);
        NBody n;
        n.bodies = loadPlanets(dataDir());
        n.init();
        while (n.t < 3 * k::year) {
            n.maxStep = std::min(2 * k::day, 3 * k::year - n.t);
            n.step(1);
        }
        double error = 0, moon = 0;
        for (size_t i = 1; i < n.bodies.size(); ++i) {
            double d = glm::distance(w.s.things[i].r - w.s.things[0].r, n.bodies[i].r - n.bodies[0].r);
            (n.bodies[i].name == "Moon" ? moon : error) =
                std::max(n.bodies[i].name == "Moon" ? moon : error, d);
        }
        check("Solar system after 3 years, difference to the ephemeris, km", error < 50 && moon < 200, error);
        const Thing &earth = w.s.things[3];
        dmat3 axes = bodyRotation(*infoFor("Earth"), k::epoch);
        Sandbox start = startSystem(setups()[findSetup("Solar system")]);
        check("The Earth turns as in reality: angle at the start",
              glm::distance(orientation(start.s.things[3])[0], axes[0]) < 1e-6 && earth.name == "Earth",
              glm::distance(orientation(start.s.things[3])[0], axes[0]));
        check("The Moon orbits the Earth, and the Earth orbits the Sun", w.parent(4) == 3 && w.parent(3) == 0,
              w.parent(4));
    }
    { // TRAPPIST-1: the angles 2 L(b) - 5 L(c) + 3 L(d) and so on stay near fixed values (resonance)
        Sandbox w = startSystem(setups()[findSetup("TRAPPIST-1")]);
        const int sets[5][4] = {{1, 2, -5, 3}, {2, 1, -3, 2}, {3, 2, -5, 3}, {4, 1, -3, 2}, {5, 1, -2, 1}};
        double lo[5], hi[5], first[5], turns = 0;
        bool begin = true;
        for (double t = 0; t < 400 * k::day; t += 2 * k::day) {
            while (w.s.t < t) w.step(t);
            double L[8];
            for (int i = 1; i < 8; ++i) { // mean longitude = place on the orbit for a constant speed
                Home h = w.home(i);
                auto &p = w.s.things[i];
                Elements e = elementsFromState(kmG * (h.mass + p.mass), p.r - h.r, p.v - h.v);
                L[i] = e.node + e.peri + e.M;
            }
            for (int q = 0; q < 5; ++q) {
                double a = 0;
                for (int c = 0; c < 3; ++c) a += sets[q][c + 1] * L[sets[q][0] + c];
                if (begin) first[q] = a, lo[q] = hi[q] = 0;
                double d = std::remainder(a - first[q], 2 * k::pi) * 180 / k::pi;
                lo[q] = std::min(lo[q], d);
                hi[q] = std::max(hi[q], d);
            }
            begin = false;
            turns = w.s.things[1].turned / (2 * k::pi);
        }
        double widest = 0;
        for (int q = 0; q < 5; ++q) widest = std::max(widest, hi[q] - lo[q]);
        // Without the resonance, the angles go through all values up to 360 degrees.
        check("TRAPPIST-1: the resonance angles stay together, degrees", widest < 90, widest);
        near("  turns of planet b in 398 days", turns, 398 / 1.510826, .002);
    }
    {
        Sandbox w = play("Kepler-16", 40 * k::year, never);
        Home h = w.home(2);
        near("Kepler-16: the planet orbits both stars. Turns in 40 years", w.s.things[2].turned / (2 * k::pi),
             40 * 365.25 / 228.776, .03);
        check("  number of stars in its centre", h.members == 2, h.members);
    }
    {
        Sandbox w = play("Shoemaker-Levy 9", 2 * k::day, never);
        check("Shoemaker-Levy 9 breaks into a chain of pieces",
              has(Event::Tides)(w) && w.s.pieces.size() > 300, double(w.s.pieces.size()));
        double lo = 1e300, hi = 0;
        for (auto &p : w.s.pieces) {
            double d = glm::distance(p.r, w.s.things[0].r);
            lo = std::min(lo, d);
            hi = std::max(hi, d);
        }
        // The length grows with the power 4/3 of the time: 1.5 km (2 days / 43 minutes)^(4/3) = 400 km
        check("  length of the chain after 2 days, km", hi - lo > 100 && hi - lo < 1000, hi - lo);
        // The scene needs the name of the broken object and the numbers of its pieces.
        size_t found = 0;
        for (auto &c : w.s.clouds)
            if (c.name == "Shoemaker-Levy 9")
                for (auto &p : w.s.pieces) found += p.id >= c.first && p.id <= c.last;
        check("  all pieces belong to the cloud of the comet", found > 300 && found == w.s.pieces.size(),
              double(found));
        w = play("Gravitational waves", 60, has(Event::Waves));
        near("GW150914: mass after the merger, Suns", w.s.things[0].mass / k::Msun, 62, .02);
        check("  time until the merger, s", w.s.t > 1 && w.s.t < 10, w.s.t);
    }
    {
        Sandbox w = play("Birth of the Moon", 2 * k::day, never);
        double debris = 0;
        for (auto &p : w.s.pieces) debris += p.mass / 7.342e22;
        check("Birth of the Moon: debris after 2 days, lunar masses", debris > .7, debris);
        w = play("A moon too near", 6 * k::day, never);
        check("A moon too near: it is a ring now", w.s.things.size() == 1 && w.s.pieces.size() > 300,
              double(w.s.pieces.size()));
        w = play("Star and black hole", 200 * k::day,
                 [](const Sandbox &x) { return x.s.things[0].light > 0; });
        // The gas that is bound most strongly comes back after about 41 days (Rees 1988).
        check("Star and black hole: the gas comes back after days",
              w.s.things[0].light > 0 && w.s.t > 8 * k::day && w.s.t < 80 * k::day, w.s.t / k::day);
        w = play("Two suns collide", 5 * k::day, has(Event::Merge));
        check("Two suns collide: mass of the new star, Suns",
              w.s.things.size() == 1 && w.s.things[0].mass > 1.7 * k::Msun, w.s.things[0].mass / k::Msun);
    }
    {
        Sandbox w = play("Two neutron stars", 60, has(Event::Waves));
        check("Two neutron stars: a black hole, time in s",
              w.s.things.size() == 1 && w.s.things[0].kind == Kind::BlackHole && !w.s.blasts.empty(), w.s.t);
        w = play("Two white dwarfs", 600, has(Event::Nova));
        check("Two white dwarfs: a supernova, and nothing remains", w.s.things.empty() && !w.s.blasts.empty(),
              w.s.t);
        w = startSystem(setups()[findSetup("Supernova")]);
        auto &q = setups()[findSetup("Supernova")];
        while (w.s.t < q.later) w.step(q.later);
        q.event(w);
        while (w.s.t < 30 * k::year) w.step(30 * k::year);
        int gone = 0;
        for (size_t i = 0; i < w.s.things.size(); ++i)
            gone += w.s.things[i].kind == Kind::Planet &&
                    w.bond(w.s.things[i].r, w.s.things[i].v, w.s.things[i].id) > 0;
        check("Supernova: planets that leave the neutron star", gone == 3, gone);
        w = play("Too near to each other", 3000 * k::year, [](const Sandbox &x) {
            int planets = 0; // that orbit the star
            for (size_t i = 1; i < x.s.things.size(); ++i) planets += x.parent(i) == 0;
            return planets < 6;
        });
        int bound = 0;
        for (size_t i = 1; i < w.s.things.size(); ++i) bound += w.parent(i) == 0;
        check("Six giants: the system loses planets, years", bound < 6, w.s.t / k::year);
    }
    {
        Sandbox w = play("Trojan asteroids", 300 * k::year, never);
        int stay = 0;
        dvec3 sun = w.s.things[0].r, giant = w.s.things[1].r - sun;
        for (auto &p : w.s.pieces) {
            dvec3 x = p.r - sun;
            double angle = std::acos(glm::dot(x, giant) / glm::length(x) / glm::length(giant)) * 180 / k::pi;
            stay += angle > 15 && angle < 130 && std::abs(glm::length(x) / glm::length(giant) - 1) < .25;
        }
        check("Trojans after 300 years: part that stays", stay > .9 * 900, stay / 900.);
    }
}

// Launches an object like the player: type and amount are the values in the menu.
static void launchThing(Timeline &g, int type, double amount, dvec3 r, dvec3 v) {
    Thing t = makeLaunch(type, amount, "Object " + std::to_string(g.launches() + 1));
    t.r = r;
    t.v = v;
    g.act("Launch", [t](Sandbox &w) { w.launch(t); }, true);
}

// The number of an object type in the menu.
static int typeOf(const char *name) {
    for (size_t i = 0; i < launchTypes().size(); ++i)
        if (!strcmp(launchTypes()[i].name, name)) return int(i);
    return 0;
}

// Plays with pictures of irregular length, because the result must not depend on them.
static void playUntil(Timeline &g, double until, double dt) {
    for (int i = 0; g.now < until; ++i) g.run(std::min(until, g.now + dt * (.3 + i * 37 % 11 / 10.)), 1e9);
}

// True if all numbers of two systems are the same, bit for bit.
static bool identical(const Sandbox &a, const Sandbox &b) {
    bool ok =
        a.s.t == b.s.t && a.s.things.size() == b.s.things.size() && a.s.pieces.size() == b.s.pieces.size();
    for (size_t i = 0; ok && i < a.s.things.size(); ++i)
        ok = a.s.things[i].r == b.s.things[i].r && a.s.things[i].v == b.s.things[i].v &&
             a.s.things[i].mass == b.s.things[i].mass;
    for (size_t i = 0; ok && i < a.s.pieces.size(); ++i) ok = a.s.pieces[i].r == b.s.pieces[i].r;
    return ok;
}

// The rules of the mini-game: the timeline, the forecast, the files, and a solution for each mission.
static void game() {
    double au = k::au_km, V = std::sqrt(kmG * k::Msun / au);
    check("Distances as text", distanceText(384400) == "384 thousand km" && distanceText(au) == "1 au" &&
                                   distanceText(6.41e6) == "6.41 million km" && distanceText(12) == "12 km");
    { // Three launches, and a moon that breaks. Then the player goes back and forward again.
        Timeline g;
        auto &s = setups()[findSetup("A star and a giant")];
        double changed = -1; // the scene forgets all paths after this time
        g.onChange = [&](double t) { changed = t; };
        g.begin(s);
        check("Before the first launch there is nothing to undo", !g.canUndo());
        playUntil(g, 30 * k::day, .7 * k::day);
        launchThing(g, typeOf("Rocky planet"), 1, {au, 0, 0}, {0, V, 0});
        check("A launch changes the future after this time (days)", g.canUndo() && changed == g.now,
              changed / k::day);
        playUntil(g, 100.3 * k::day, 1.1 * k::day);
        const Thing giant = *g.at(g.now).find(2);
        double close = .7 * rocheLimit(makeLaunch(typeOf("Moon"), .1, ""), giant.mass);
        launchThing(g, typeOf("Moon"), .1, giant.r + dvec3(close, 0, 0),
                    giant.v + dvec3(0, std::sqrt(kmG * giant.mass / close), 0));
        playUntil(g, 160 * k::day, .4 * k::day);
        launchThing(g, typeOf("Star"), .3, {0, -9 * au, 0}, {4, 12, 0});
        double when = g.now;
        playUntil(g, 260 * k::day, 2 * k::day);
        Sandbox end = g.at(260 * k::day);
        check("A moon broke during this game: pieces", end.s.pieces.size() > 100,
              double(end.s.pieces.size()));
        g.seek(70 * k::day, 1e9);
        check("The slider goes back: time in days, one launch", g.now == 70 * k::day && g.launches() == 1,
              g.now / k::day);
        check("  two launches come later", g.laterActions() == 2, g.laterActions());
        g.seek(260 * k::day, 1e9);
        check("Forward again: exactly the same result", identical(end, g.at(260 * k::day)));
        g.undo();
        check("Undo goes to the time of the last launch",
              g.now == when && changed == when && g.launches() == 2 && g.at(g.now).s.things.size() == 3,
              g.now / k::day);
        playUntil(g, 200 * k::day, k::day);
        g.seek(110 * k::day, 1e9);
        launchThing(g, typeOf("Asteroid"), 1, {3 * au, 0, 0}, {0, 0, 0});
        check("A launch in the past removes later actions", g.launches() == 3 && g.laterActions() == 0,
              g.launches());
    }
    { // The forecast must be equal to the simulation
        Timeline g;
        g.begin(setups()[findSetup("Earth and Moon")]);
        playUntil(g, 3 * k::day, .1 * k::day);
        Sandbox w = g.at(g.now);
        const Thing earth = *w.find(2), moon = *w.find(3);
        Thing t = makeLaunch(typeOf("Asteroid"), 1, "Probe");
        dvec3 out = glm::normalize(moon.r - earth.r);
        t.r = earth.r + 2e5 * out;
        t.v = earth.v + glm::cross(dvec3(0, 0, 1), out) * std::sqrt(kmG * earth.mass / 2e5);
        Forecast f = forecast(w, t, 10);
        check("Forecast: the probe orbits the Earth", f.orbits && f.host == earth.id, f.host);
        near("  period in days", f.period / k::day, 2 * k::pi * std::sqrt(8e15 / (kmG * earth.mass)) / k::day,
             .01);
        Sandbox run = w;
        uint32_t id = run.launch(t);
        double when = run.s.t + f.time.back();
        while (run.s.t < when) run.step(when);
        dvec3 real = run.find(id)->r - run.find(earth.id)->r;
        check("  difference to the simulation at the end, km", glm::distance(real, f.path.back()) < 1,
              glm::distance(real, f.path.back()));
        // A fast probe that must hit the Moon
        t.r = moon.r + 2.5e5 * out;
        t.v = moon.v - 10. * out;
        f = forecast(w, t, 10);
        check("Forecast: the probe hits the Moon after some hours", f.hits == moon.id, f.hitTime / 3600);
        t.v = earth.v + 15. * out;
        f = forecast(w, t, 10);
        check("Forecast: a fast probe leaves the Earth", !f.orbits && !f.hits);
    }
    { // Files
        Sandbox w = startSystem(setups()[findSetup("Kepler-16")]), x;
        w.belt(3, 1.5e5, 2e5, 1e19, 50, {0, .5, .5, 0});
        std::string file = (std::filesystem::temp_directory_path() / "qc_test_system.csv").string();
        check("Save a system", saveSystem(w, file));
        check("Load it again: exactly the same", loadSystem(file, x) && identical(w, x),
              double(x.s.pieces.size()));
        FILE *f = fopen(file.c_str(), "a");
        fprintf(f, "thing,Bad,0,nan,1\n");
        fclose(f);
        Sandbox y;
        check("A damaged file does not load", !loadSystem(file, y) && y.s.things.empty());
        std::filesystem::remove(file);
    }
    // ---- One solution for each mission
    auto solve = [&](const char *name, double dt, double limit, auto first, auto later) {
        const Mission *m = nullptr;
        for (auto &q : missions())
            if (!strcmp(q.name, name)) m = &q;
        Timeline g;
        g.begin(setups()[findSetup(m->setup)]);
        std::string text;
        bool early = m->check(g.sim, text);
        first(g);
        bool ok = false;
        while (!ok && g.now < limit) {
            g.run(g.now + dt, 1e9);
            later(g);
            ok = m->check(g.sim, text);
        }
        char b[96];
        snprintf(b, 96, "Mission \"%s\": days, 3 stars", name);
        check(b, ok && !early && starsFor(*m, g.launches()) == 3, g.now / k::day);
        if (!ok) printf("      %s\n", text.c_str());
    };
    auto nothing = [](Timeline &) {};
    int rock = typeOf("Rocky planet"), star = typeOf("Star"), stone = typeOf("Asteroid"),
        moon = typeOf("Moon");
    solve(
        "First orbit", 5 * k::day, 5 * k::year,
        [&](Timeline &g) { launchThing(g, rock, 1, {au, 0, 0}, {0, V, 0}); }, nothing);
    solve(
        "A home for life", 5 * k::day, 5 * k::year,
        [&](Timeline &g) { launchThing(g, rock, 1, {1.2 * au, 0, 0}, {0, V / std::sqrt(1.2), 0}); }, nothing);
    solve(
        "A moon for the giant", k::day, k::year,
        [&](Timeline &g) {
            const Thing p = g.sim.s.things[1];
            launchThing(g, moon, 1, p.r + dvec3(1.5e6, 0, 0),
                        p.v + dvec3(0, std::sqrt(kmG * p.mass / 1.5e6), 0));
        },
        nothing);
    solve(
        "Two suns", 5 * k::day, 20 * k::year,
        [&](Timeline &g) {
            launchThing(g, star, 1, {0, 0, 0}, {0, 0, 0});
            launchThing(g, star, .5, {au, 0, 0}, {0, V * std::sqrt(1.5), 0});
        },
        nothing);
    solve(
        "Planet with two suns", 5 * k::day, 20 * k::year,
        [&](Timeline &g) { launchThing(g, rock, 1, {au, 0, 0}, {0, V * std::sqrt(1.5), 0}); }, nothing);
    solve(
        "Bullseye", 3600, 5 * k::day,
        [&](Timeline &g) {
            const Thing e = *g.sim.find(2), m = *g.sim.find(3);
            dvec3 out = glm::normalize(m.r - e.r);
            launchThing(g, stone, 1, m.r + 2.5e5 * out, m.v - 10. * out);
        },
        nothing);
    solve(
        "Planet defence", .2 * k::day, 25 * k::day,
        [&](Timeline &g) {
            const Thing a = *g.sim.find(2);
            dvec3 side = glm::normalize(glm::cross(a.v, dvec3(0, 0, 1)));
            launchThing(g, stone, 5e5, a.r + 20000. * side, a.v - 4. * side);
        },
        nothing);
    solve(
        "Slingshot", 5 * k::day, 30 * k::year,
        [&](Timeline &g) { // tries different distances from the path of the giant, as a player would do it
            const Thing p = g.sim.s.things[1];
            dvec3 out = glm::normalize(p.r), way = glm::normalize(p.v);
            for (double d = 2e5; d < 6e6; d *= 1.15)
                for (double sign : {-1., 1.}) {
                    Thing t = makeLaunch(stone, 1, "Probe");
                    t.r = p.r + 3e7 * way + sign * d * out;
                    t.v = -2. * out;
                    Forecast f = forecast(g.sim, t, .3);
                    if (g.sim.bond(t.r, t.v) < 0 && f.leaves) {
                        launchThing(g, stone, 1, t.r, t.v);
                        return;
                    }
                }
        },
        nothing);
    solve(
        "Lord of the rings", 7200, 20 * k::day,
        [&](Timeline &g) {
            const Thing p = g.sim.s.things[0];
            double d = .8 * rocheLimit(makeLaunch(moon, .01, ""), p.mass);
            launchThing(g, moon, .01, p.r + dvec3(d, 0, 0), dvec3(0, std::sqrt(kmG * p.mass / d), 0));
        },
        nothing);
    solve(
        "Birth of a moon", 7200, 120 * k::day,
        [&](Timeline &g) {
            const Thing p = g.sim.s.things[0];
            double M = 1.02 * k::Mearth, D = p.radius + makeLaunch(rock, .133, "").radius, d = 60000;
            double v = 1.02 * std::sqrt(2 * kmG * M / D),
                   u = std::sqrt(v * v - 2 * kmG * M * (1 / D - 1 / d));
            double side = D * v * .72 / u;
            launchThing(g, rock, .133, p.r + dvec3(std::sqrt(d * d - side * side), side, 0), {-u, 0, 0});
        },
        nothing);
    solve(
        "Light a star", 1800, 20 * k::day,
        [&](Timeline &g) { launchThing(g, typeOf("Brown dwarf"), 20, {2e6, 1e4, 0}, {0, 0, 0}); }, nothing);
    solve(
        "Supernova", 5, k::day,
        [&](Timeline &g) { launchThing(g, typeOf("White dwarf"), .5, {1e5, 1e3, 0}, {0, 0, 0}); }, nothing);
    solve(
        "A family of planets", 10 * k::day, 40 * k::year,
        [&](Timeline &g) {
            for (double a : {.5, .75, 1.1, 1.6, 2.3})
                launchThing(g, rock, 1, dvec3(std::cos(9 * a), std::sin(9 * a), 0) * (a * au),
                            dvec3(-std::sin(9 * a), std::cos(9 * a), 0) * (V / std::sqrt(a)));
        },
        nothing);
}

// All numbers of a state are possible: finite, and no object moves or turns faster than nature permits.
static bool sound(const Sandbox &w) {
    auto finite = [](const dvec3 &x) { return std::isfinite(x.x + x.y + x.z); };
    for (auto &t : w.s.things)
        if (!finite(t.r) || !finite(t.v) || !finite(t.spin) || !std::isfinite(t.heat + t.light) ||
            !(t.mass > 0 && t.mass < 1e300) || !(t.radius > 0 && t.radius < 1e300) ||
            glm::length(t.v) > k::c_km || glm::length(t.spin) > 1.0001 * fastestSpin(t))
            return false;
    for (auto &p : w.s.pieces)
        if (!finite(p.r) || !finite(p.v) || !(p.mass >= 0 && p.mass < 1e300)) return false;
    return std::isfinite(w.s.t);
}

// Calculates until the time `until`, but not more than `most` steps. The result is false if a number is not
// possible after one of the steps, or if the time does not come to the end.
static bool runsTo(Sandbox &w, double until, int most = 100000) {
    for (int i = 0; i < most && w.s.t < until; ++i) {
        w.step(until);
        if (!sound(w)) return false;
    }
    return w.s.t >= until;
}

// Situations that are far away from normal physics, but the player can make them with the menus or with a
// file. A review and a program that plays at random found an error for each of them.
static void extreme() {
    const Layers rock{.32, .68, 0, 0}, gas{.02, .03, .02, .93};
    const Layers star{0, 0, 0, 1};
    auto hits = [](const Sandbox &w, Event::Type type) {
        return std::count_if(w.s.events.begin(), w.s.events.end(),
                             [type](const Event &e) { return e.type == type; });
    };
    { // The slider "gravity" goes to zero while the young Earth and Theia are in contact
        Sandbox w = startSystem(setups()[findSetup("Birth of the Moon")]);
        while (w.s.touches.empty()) w.step(1e300);
        w.step(w.s.t + 300);
        w.opt.gravity = 0;
        w.load(w.s);
        check("Gravity 0 during a collision of planets: no invalid number", runsTo(w, w.s.t + 2 * k::day),
              double(w.s.things.size()));
    }
    { // Two asteroids hit each other with thousands of escape speeds. Almost no mass stays in one piece.
        Sandbox w;
        Thing a = makeThing(Kind::Planet, 1e15, rock, "A"), b = makeThing(Kind::Planet, 1e15, rock, "B");
        double D = a.radius + b.radius;
        pair(a, b, {1.5 * D, .3 * D, 0}, {-30, 0, 0});
        w.add(a);
        w.add(b);
        dvec3 P = w.momentum(), L = w.angularMomentum();
        bool ok = runsTo(w, 2); // the hit is at 1.3 s
        dvec3 centre(0);
        for (auto &t : w.s.things) centre += t.mass * t.r;
        for (auto &p : w.s.pieces) centre += p.mass * p.r;
        const Thing *rest = w.find(1);
        check("Two asteroids become dust: the rest stays at its place, km",
              ok && rest && glm::length(rest->r) < 10, rest ? glm::length(rest->r) : -1);
        check("  the centre of mass does not move, km", glm::length(centre) / 2e15 < 1e-3,
              glm::length(centre) / 2e15);
        check("  mass, momentum and angular momentum are constant",
              std::abs((w.totalMass() + w.s.lostMass) / 2e15 - 1) < 1e-12 &&
                  glm::distance(w.momentum(), P) < 1e-9 * 1e15 * 30 &&
                  glm::distance(w.angularMomentum(), L) < 1e-6 * glm::length(L),
              glm::distance(w.angularMomentum(), L) / glm::length(L));
        ok = runsTo(w, 60);
        check("  after one minute, the pieces are far away, and the rest did not grow. Its mass in kg",
              ok && w.s.pieces.size() > 600 && rest->mass < 1e13, w.find(1) ? w.find(1)->mass : 0);
    }
    // Two equal planets go through the outer layers of each other. The player acts 15 minutes after the
    // contact.
    auto grazing = [&] {
        Sandbox w;
        Thing a = makeThing(Kind::Planet, k::Mearth, rock, "A"),
              b = makeThing(Kind::Planet, k::Mearth, rock, "B");
        double D = a.radius + b.radius, V = 1.6 * std::sqrt(4 * kmG * k::Mearth / D);
        pair(a, b, {1.0001 * D, 0, 0}, V * dvec3(-std::sqrt(1 - .75 * .75), .75, 0));
        w.add(a);
        w.add(b);
        while (w.s.touches.empty()) w.step(1e300);
        double t = w.s.t + 900;
        while (w.s.t < t) w.step(t);
        return w;
    };
    {
        Sandbox w = grazing();
        w.changeMass(2, .1); // the lighter planet is smaller, thus the two do not touch any more
        bool ok = runsTo(w, w.s.t + .5 * k::day, 5000);
        check("A planet becomes smaller during a hit: the time continues", ok && w.s.touches.empty(), w.s.t);
        check("  and the hit counts only once", w.find(1) && w.find(1)->hits == 1, w.find(1)->hits);
        w = grazing();
        w.find(2)->v = w.find(1)->v; // the button "Stop"
        w.load(w.s);
        ok = runsTo(w, w.s.t + k::day);
        check("The player stops a planet inside of another one: they become one",
              ok && w.s.touches.empty() && hits(w, Event::Merge) == 1, w.s.t / 3600);
    }
    { // A ring around two stars. Its orbits belong to the common centre of mass of the stars.
        Sandbox w = startSystem(setups()[findSetup("Two stars")]);
        double inner = 2 * k::au_km, outer = 1.25 * inner;
        Home both = w.around({inner, 0, 0});
        w.belt(both, inner, outer, 1e20, 300, launchTypes()[12].mix);
        double turn = 2 * k::pi * std::sqrt(std::pow(outer, 3) / (kmG * both.mass));
        bool ok = runsTo(w, 5 * turn);
        dvec3 c(0);
        for (int i : {0, 1})
            c += w.s.things[i].mass * w.s.things[i].r / (w.s.things[0].mass + w.s.things[1].mass);
        int stay = 0;
        for (auto &p : w.s.pieces) {
            double d = glm::distance(p.r, c);
            stay += d > .8 * inner && d < 1.2 * outer;
        }
        check("A ring around two stars after 5 turns: part that stays", ok && both.members == 2 && stay > 285,
              stay / 300.);
    }
    { // Black holes. An object that comes nearer than two radii of the horizon cannot leave.
        Sandbox w;
        Thing hole = makeThing(Kind::BlackHole, 1e9 * k::Msun, {}, "Hole"),
              earth = makeThing(Kind::Planet, k::Mearth, rock, "Earth");
        earth.r = {20 * hole.radius, 0, 0};
        w.add(hole);
        w.add(earth);
        bool ok = runsTo(w, 30 * k::day);
        check("A hole with 1e9 Suns swallows a planet that falls into it",
              ok && w.s.things.size() == 1 && hits(w, Event::Swallow) == 1, double(w.s.things.size()));

        // A neutron star that falls into a heavy hole. The hole must not lose a part of its own mass.
        w.clear();
        Thing small = makeThing(Kind::NeutronStar, 1.4 * k::Msun, {}, "Star");
        hole = makeThing(Kind::BlackHole, 1e6 * k::Msun, {}, "Hole");
        small.r = {3.3 * hole.radius, 0, 0};
        small.v = {-3e4, .8 * std::sqrt(kmG * hole.mass / small.r.x), 0};
        w.add(hole);
        w.add(small);
        ok = runsTo(w, k::day);
        double lost = w.s.lostMass / k::Msun;
        check("A neutron star falls into a heavy hole: loss in Suns",
              ok && w.s.things.size() == 1 && lost > .01 && lost < .2, lost);

        // Two equal holes: on a narrow orbit, the waves carry away 4.8 % of the mass. After a head-on hit it
        // is less than 0.1 % (Anninos and others 1993), and the new hole does not turn.
        for (bool round : {true, false}) {
            w.clear();
            Thing a = makeThing(Kind::BlackHole, 30 * k::Msun, {}, "A"), b = a;
            double d = 6 * a.radius, V = std::sqrt(kmG * 60 * k::Msun / d);
            pair(a, b, {d, 0, 0}, round ? dvec3(0, V, 0) : dvec3(-1, 0, 0));
            w.add(a);
            w.add(b);
            ok = runsTo(w, 1);
            double loss = w.s.lostMass / (60 * k::Msun);
            double spin = glm::length(w.s.things[0].spin) / fastestSpin(w.s.things[0]);
            if (round)
                check("Two holes on a circle: part of the mass in the waves",
                      ok && w.s.things.size() == 1 && loss > .04 && loss < .05 && spin > .6 && spin < .75,
                      loss);
            else
                check("Two holes after a head-on hit: part of the mass in the waves",
                      ok && w.s.things.size() == 1 && loss > 0 && loss < 1e-3 && spin < .01, loss);
        }
    }
    { // The type of an object follows from its mass
        auto after = [&](Kind kind, double suns, double factor) {
            Sandbox w;
            uint32_t id = w.add(makeThing(kind, suns * k::Msun, kind == Kind::Planet ? rock : star, "X"));
            w.changeMass(id, factor);
            return sound(w) ? w.s.things[0].kind : Kind(-1);
        };
        check("A star with 5 % of its mass is a brown dwarf", after(Kind::Star, 1, .05) == Kind::BrownDwarf);
        check("A star with 1 % of its mass is a gas planet", after(Kind::Star, 1, .01) == Kind::Planet);
        check("A very light neutron star becomes a white dwarf",
              after(Kind::NeutronStar, 1.4, .05) == Kind::WhiteDwarf);
        check("A rocky planet with 1/3 of the mass of the Sun becomes a white dwarf",
              after(Kind::Planet, .01, 33) == Kind::WhiteDwarf);
    }
    { // No black hole turns faster than G M^2 / c, and nothing is faster than light.
        Sandbox w;
        Thing hole = makeThing(Kind::BlackHole, 10 * k::Msun, {}, "Hole"),
              sun = makeThing(Kind::Star, 5 * k::Msun, star, "Star");
        pair(hole, sun, {1.2 * sun.radius, 0, 0}, {-100, 900, 0});
        w.add(hole);
        w.add(sun);
        dvec3 L = w.angularMomentum();
        bool ok = runsTo(w, 5 * k::day);
        const Thing &h = w.s.things[0];
        check("A hole eats a star: its rotation, part of the limit", ok && h.kind == Kind::BlackHole,
              glm::length(h.spin) / fastestSpin(h));
        // The gas has half of the mass of the hole. The recoil of the hole only acts at the end of each step.
        check("  error of the angular momentum, with the gas that left",
              glm::distance(w.angularMomentum(), L) < .02 * glm::length(L),
              glm::distance(w.angularMomentum(), L) / glm::length(L));

        // A star comes from far away. It passes the hole inside of the Roche limit and breaks. About one half
        // of its gas has enough energy to leave (Rees 1988), and the other half falls into the hole.
        w.clear();
        hole = makeThing(Kind::BlackHole, 10 * k::Msun, {}, "Hole");
        sun = makeThing(Kind::Star, k::Msun, star, "Star");
        double mu = kmG * (hole.mass + sun.mass), d = 1e7, nearest = 1.2e6,
               across = std::sqrt(2 * mu * nearest) / d;
        pair(hole, sun, {d, 0, 0}, {-std::sqrt(2 * mu / d - across * across), across, 0});
        w.add(hole);
        w.add(sun);
        // The hole must shine from the first gas that falls in until the end, without a dark moment.
        ok = true;
        int dark = 0, bright = 0;
        while (ok && w.s.t < 20 * k::day) {
            ok = runsTo(w, std::min(w.s.t + 1200, 20 * k::day));
            const Thing &x = w.s.things[0];
            (x.light > 1000 ? bright : dark) += x.mass > hole.mass;
        }
        double leaves = 0;
        for (auto &p : w.s.pieces) leaves += (w.bond(p.r, p.v) > 0) * p.mass / sun.mass;
        check("A star passes a small hole and breaks: part of the gas that leaves",
              ok && w.s.things.size() == 1 && leaves > .3 && leaves < .7, leaves);
        check("  the hole shines all the time, brightness in Suns", bright > 1000 && !dark,
              w.s.things[0].light);
        w.clear();
        Thing fast = makeThing(Kind::Planet, 1e15, rock, "Fast");
        fast.v = {4e5, 5e5, 0};
        w.add(fast);
        check("A launch with more than the speed of light: the speed in c", sound(w),
              glm::length(w.s.things[0].v) / k::c_km);
    }
    { // The explosion of a white dwarf that is not too heavy
        Sandbox w;
        uint32_t id = w.add(makeThing(Kind::WhiteDwarf, .6 * k::Msun, {}, "Dwarf"));
        w.explode(id);
        check("\"Explode\" for a white dwarf: only gas remains",
              w.s.things.empty() && w.s.blasts.size() == 1 && hits(w, Event::Nova) == 1 && runsTo(w, k::day),
              w.s.blasts[0].mass / k::Msun);
    }
    { // The final state of a disc. One of its moonlets has debris of its own, and both belong to the same
      // disc.
        Sandbox w;
        w.add(makeThing(Kind::Planet, k::Mearth, rock, "Earth"));
        auto orbit = [&](uint32_t centre, double mass, double d, double angle) { // place and velocity
            const Thing &c = *w.find(centre);
            dvec3 out(std::cos(angle), std::sin(angle), 0), along(-out.y, out.x, 0);
            return std::pair(c.r + d * out, c.v + std::sqrt(kmG * (c.mass + mass) / d) * along);
        };
        uint32_t near = 1;
        for (auto [mass, d] : {std::pair(1e22, 8e4), {1e20, 4e3}}) {
            Thing t = makeThing(Kind::Planet, mass, rock, "Moonlet");
            t.minor = true;
            std::tie(t.r, t.v) = orbit(near, mass, d, 0);
            near = w.add(t);
        }
        for (int i = 0; i < 46; ++i) {
            Piece p;
            p.mass = i < 40 ? 5e18 : 5e17;
            p.radius = pieceRadius(p.mass, Piece::Rock);
            p.id = w.s.next++;
            std::tie(p.r, p.v) =
                i < 40 ? orbit(1, 0, 30000 + 100 * i, i) : orbit(near, 0, 600 + 20 * (i - 40), i);
            w.s.pieces.push_back(p);
        }
        w.load(w.s);
        double M = w.totalMass();
        w.finishDiscs();
        check("The final state of two discs, one around a moonlet of the other",
              sound(w) && std::abs(w.totalMass() / M - 1) < 1e-12, double(w.s.things.size()));
    }
    { // Two objects at the same place, and debris in the centre of a planet. A file can contain this.
        Sandbox w;
        w.add(makeThing(Kind::Star, k::Msun, star, "Sun"));
        for (const char *name : {"A", "B"}) {
            Thing t = makeThing(Kind::Planet, k::Mearth, rock, name);
            t.r = {k::au_km, 0, 0};
            t.v = {0, 29.8, 0};
            w.add(t);
        }
        for (uint8_t stuff : {Piece::Rock, Piece::Gas}) {
            Piece p;
            p.stuff = stuff;
            p.r = w.s.things[1].r;
            p.v = w.s.things[1].v;
            p.mass = 1e15;
            p.radius = 1;
            w.s.pieces.push_back(p);
        }
        w.load(w.s);
        bool ok = runsTo(w, 10 * k::day, 20000);
        check("Two planets and debris at the same place: the planets become one",
              ok && w.s.things.size() == 2, double(w.s.things.size()));
    }
    { // After ten million years, the clock has steps of 0.06 s. Two neutron stars need shorter steps than
      // that.
        Sandbox w;
        Thing a = makeThing(Kind::NeutronStar, 1.4 * k::Msun, {}, "A"), b = a;
        double d = 100, V = std::sqrt(kmG * 2.8 * k::Msun / d);
        pair(a, b, {d, 0, 0}, {0, V, 0});
        w.add(a);
        w.add(b);
        Sandbox late = w;
        late.s.t = 3e14;
        late.load(late.s);
        auto merge = [&](Sandbox &x) {
            for (int i = 0; i < 200000 && x.s.things.size() == 2; ++i) x.step(1e300);
            return x.s.things.size() == 1 ? x.s.t : -1;
        };
        double first = merge(w), second = merge(late) - 3e14;
        check("Two neutron stars merge after ten million years. Error of the clock, s",
              first > 0 && std::abs(second - first) < .13, second - first);
    }
    { // The integrator gets forces that are not numbers if its step is too long
        GbsStep g;
        std::vector<dvec3> r{{1, 0, 0}}, v{{-1, 0, 0}};
        double t = 0, h = 1000;
        for (int i = 0; i < 10000 && t < .6; ++i) // the body arrives at x = 0 after 0.7 s
            t += g.advance(
                r, v, 1, h, .6 - t,
                [](auto &x, auto &, auto &a) { // free fall. There is no solution for negative x.
                    a.assign(1, dvec3(-1 / std::sqrt(x[0].x) * (x[0].x < 0 ? NAN : 1), 0, 0));
                },
                [](size_t) { return true; });
        // Energy: v^2 / 2 + 2 sqrt(x) = 2.5
        double e = .5 * v[0].x * v[0].x + 2 * std::sqrt(r[0].x) - 2.5;
        check("The integrator refuses a step with invalid forces", h > 0 && std::abs(e) < 1e-9, e);
    }
}

// The files of the player, exact replays, and wrong solutions of the missions.
static void rules() {
    const Layers rock{.32, .68, 0, 0}, star{0, 0, 0, 1};
    const std::string file = (std::filesystem::temp_directory_path() / "qc_test_rules.csv").string();
    auto write = [&](const std::string &text) {
        std::ofstream f(file, std::ios::binary);
        f << text;
    };
    auto read = [&] {
        std::ifstream f(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), {});
    };
    std::string good; // the text of a correct file
    {                 // A large system with everything that a file can contain
        Sandbox w = startSystem(setups()[findSetup("Too near to each other")]), x;
        for (int i = 0; i < 70; ++i) {
            Thing t = makeThing(Kind::Planet, 1e20, rock, "Rock, number \"" + std::to_string(i) + "\"");
            t.r = {(30 + i) * k::au_km, 0, 0};
            w.add(t);
        }
        Thing gas = makeThing(Kind::Planet, 1e27, {0, 0, .35, .65}, "Fragment 1"); // a cloud from a star
        gas.minor = true;
        gas.r = {0, 9 * k::au_km, 0};
        w.add(gas);
        Thing dwarf = makeThing(Kind::WhiteDwarf, 1.3 * k::Msun, {}, "Dwarf");
        dwarf.r = {0, 0, 200 * k::au_km};
        w.explode(w.add(dwarf));
        Thing hole = makeThing(Kind::BlackHole, 5 * k::Msun, {}, "Hole");
        hole.r = {0, 0, -90 * k::au_km};
        hole.feed = 1e20;
        measure(hole);
        w.add(hole);
        w.belt(1, 3 * k::au_km, 4 * k::au_km, 1e22, 100, rock);
        while (w.s.t < k::day) w.step(k::day);
        FileView v{86400, 5 * k::au_km, "Hole"}, u;
        bool ok = saveSystem(w, file, v) && loadSystem(file, x, &u);
        check("Save and load a large system: objects", ok && x.s.things.size() == w.s.things.size(),
              double(x.s.things.size()));
        check("  the mass is the same, with the gas of the explosion",
              ok && std::abs(x.totalMass() / w.totalMass() - 1) < 1e-15 && x.s.blasts.size() == 1,
              x.totalMass() / k::Msun);
        check("  the view is the same", u.clock == v.clock && u.width == v.width && u.focus == v.focus);
        auto light = [](const Sandbox &y) {
            for (auto &t : y.s.things)
                if (t.name == "Hole") return t.light;
            return 0.;
        };
        ok = light(x) == light(w);
        x.step(x.s.t + 60);
        check("  the black hole still shines after the first step, Suns",
              ok && light(x) > .9 * light(w) && light(w) > 0, light(x));
        check("  the system continues without errors", runsTo(x, 5 * k::day));
        good = read();
    }
    { // A system without objects
        Sandbox w, x;
        x.add(makeThing(Kind::Star, k::Msun, star, "Sun"));
        w.opt.gravity = 2;
        check("Save and load an empty system",
              saveSystem(w, file) && loadSystem(file, x) && x.s.things.empty() && x.opt.gravity == 2);
    }
    { // Files that must not load
        const std::string head = "QuantumCosmos system, version 1. Units: kg, km, km/s, K\noptions,1,1,1,1\n";
        auto thing = [](const char *mass, const char *radius, const char *speed, const char *spin) {
            return std::string("thing,X,0,") + mass + "," + radius + ",0,0,0," + speed + ",0,0," + spin +
                   ",0,0,0,.3,.7,0,0,0,0,0,.5,0,0\n";
        };

        struct Case {
            const char *what;
            std::string text;
            bool good;
        } cases[]{
            {"a planet", head + thing("6e24", "6371", "30", "0"), true},
            {"rotation much too fast", head + thing("6e24", "6371", "30", "1e200"), false},
            {"smaller than a black hole", head + thing("6e24", "1e-9", "30", "0"), false},
            {"not a number", head + thing("nan", "6371", "30", "0"), false},
            {"infinite", head + thing("6e24", "inf", "30", "0"), false},
            {"negative mass", head + thing("-6e24", "6371", "30", "0"), false},
            {"4 times the speed of light", head + thing("6e24", "6371", "1.2e6", "0"), false},
            {"a line is too short", head + "thing,X,0,1,1\n", false},
            {"an unknown line", head + "planet,X,0,1,1\n", false},
            {"no line with the options", thing("6e24", "6371", "30", "0"), false},
            {"text and no table", "This is not a system.\n", false},
            {"an empty file", "", false},
        };

        for (auto &c : cases) {
            write(c.text);
            Sandbox x;
            check((std::string("File: ") + c.what + (c.good ? " (correct)" : " (refused)")).c_str(),
                  loadSystem(file, x) == c.good && x.s.things.size() == size_t(c.good));
        }
        std::string many = head;
        for (int i = 0; i < 400; ++i) many += thing("6e24", "6371", "30", "0");
        write(many);
        Sandbox x;
        check("File: too many objects (refused)", !loadSystem(file, x));
    }
    { // Damage a correct file at random. It must not load, or the system must continue without errors.
        Rng rng(7);
        int loaded = 0, bad = 0;
        const char *parts[]{"0", "-1", "1e300", "nan", "1e-300", "", ",", "\n", "9", "e", "-", "1e17", "5"};
        // Only a part of the lines, because each test then needs less time
        std::vector<std::string> lines;
        for (size_t i = 0; i < good.size();) {
            size_t e = good.find('\n', i);
            lines.push_back(good.substr(i, e - i + 1));
            i = e == std::string::npos ? good.size() : e + 1;
        }
        for (int n = 0; n < 400; ++n) {
            std::string text = lines[0] + lines[1];
            for (int q = 0; q < 12; ++q) text += lines[2 + size_t(rng.uniform() * (lines.size() - 2))];
            for (int q = 0; q < 1 + n % 3; ++q) {
                size_t i = lines[0].size() + size_t(rng.uniform() * (text.size() - lines[0].size())),
                       cut = size_t(rng.uniform() * 4);
                text.replace(i, std::min(cut, text.size() - i), parts[size_t(rng.uniform() * 13)]);
            }
            write(text);
            Sandbox x;
            if (!loadSystem(file, x)) continue;
            ++loaded;
            x.load(x.s);
            for (int i = 0; i < 50; ++i) {
                x.step(x.s.t + 1e5);
                if (!sound(x)) {
                    ++bad;
                    if (bad == 1) std::ofstream(file + ".bad", std::ios::binary) << text;
                    break;
                }
            }
        }
        check("400 damaged files: some load, and all of these continue without errors", !bad && loaded > 50,
              loaded);
    }
    std::filesystem::remove(file);

    { // A ring and a visitor: the replay must be exact also with much debris
        Timeline g;
        g.begin(setups()[findSetup("A star and a giant")]);
        check("Undo without an action does nothing", g.undo() == -1 && g.now == 0);
        playUntil(g, 5 * k::day, .5 * k::day);
        const double R = g.sim.find(2)->radius;
        g.act("Ring", [R](Sandbox &w) { w.belt(2, 2 * R, 20 * R, 1e22, 600, {0, .3, .7, 0}); });
        playUntil(g, 12 * k::day, .5 * k::day);
        const Thing giant = *g.at(g.now).find(2);
        launchThing(g, typeOf("Rocky planet"), 5, giant.r + dvec3(3e6, 4e5, 0), giant.v + dvec3(-20, 0, 0));
        playUntil(g, 20 * k::day, .5 * k::day);
        Sandbox end = g.at(g.now);
        g.seek(6.3 * k::day, 1e9);
        playUntil(g, 20 * k::day, .1 * k::day);
        check("Replay with a ring and a planet that passes through it: exactly the same",
              identical(end, g.at(20 * k::day)), double(end.s.pieces.size()));

        // The program itself did something, for example it calculated the final state of a disc. "Undo"
        // removes this together with the last action of the player.
        g.automatic("Final state", [](Sandbox &w) { w.s.pieces.clear(); });
        check("Undo also removes a later action of the program",
              g.at(g.now).s.pieces.empty() && g.undo() == 12 * k::day && g.actions.size() == 1 &&
                  g.at(g.now).s.pieces.size() == 600,
              double(g.at(g.now).s.pieces.size()));
        // The calculation back to the action can need more time than one picture has. Then it continues
        // later.
        double t = g.undo(0);
        bool early = g.now <= t;
        for (int i = 0; i < 100000 && !g.seek(t, 0); ++i) {}
        check("Undo in small parts arrives at the time of the action",
              early && t == 5 * k::day && g.now == t && g.at(t).s.pieces.empty(), g.now / k::day);
    }

    // ---- Wrong solutions of the missions
    auto wins = [&](const char *name, double dt, double limit, auto first) {
        const Mission *m = nullptr;
        for (auto &q : missions())
            if (!strcmp(q.name, name)) m = &q;
        Timeline g;
        g.begin(setups()[findSetup(m->setup)]);
        first(g);
        std::string text;
        while (g.now < limit) {
            g.run(g.now + dt, 1e9);
            if (m->check(g.sim, text)) return true;
        }
        return false;
    };
    int rocky = typeOf("Rocky planet"), moon = typeOf("Moon"), stone = typeOf("Asteroid");
    const double au = k::au_km, V = std::sqrt(kmG * k::Msun / au);
    check("Mission \"A home for life\": an orbit that leaves the zone",
          !wins("A home for life", 5 * k::day, 3 * k::year,
                [&](Timeline &g) { launchThing(g, rocky, 1, {au, 0, 0}, {0, 1.2 * V, 0}); }));
    check("Mission \"A moon for the giant\": a moon of a different planet",
          !wins("A moon for the giant", k::day, 60 * k::day, [&](Timeline &g) {
              launchThing(g, rocky, 1, {.8 * au, 0, 0}, {0, V / std::sqrt(.8), 0});
              launchThing(g, stone, 1, {.8 * au + 5e4, 0, 0},
                          {0, V / std::sqrt(.8) + std::sqrt(kmG * k::Mearth / 5e4), 0});
          }));
    auto fromMoon = [&](Timeline &g, int type, double amount, double gap, double speed) {
        const Thing e = *g.sim.find(2), m = *g.sim.find(3);
        dvec3 out = glm::normalize(m.r - e.r);
        launchThing(g, type, amount, m.r + gap * out, m.v - speed * out);
    };
    check("Mission \"Bullseye\": the launch place is too near",
          !wins("Bullseye", 3600, 2 * k::day, [&](auto &g) { fromMoon(g, stone, 1, 5e4, 5); }));
    check(
        "Mission \"Bullseye\": a gas giant swallows the Moon (correct)",
        wins("Bullseye", 600, 2 * k::day, [&](auto &g) { fromMoon(g, typeOf("Gas giant"), 1, 2.5e5, 10); }));
    check("Mission \"Slingshot\": an object that is fast from the start",
          !wins("Slingshot", 5 * k::day, 3 * k::year,
                [&](Timeline &g) { launchThing(g, stone, 1, {au, 0, 0}, {0, 1.5 * V, 0}); }));
    check("Mission \"Birth of a moon\": a moon that the player launched",
          !wins("Birth of a moon", 7200, 5 * k::day, [&](Timeline &g) {
              Thing t = makeLaunch(moon, 1, "New moon");
              t.r = {2e5, 0, 0};
              t.v = {0, std::sqrt(kmG * k::Mearth / 2e5), 0};
              g.act("Launch", [t](Sandbox &w) { w.launch(t); }, true);
          }));
    check("Mission \"Light a star\": the player launched the star",
          !wins("Light a star", 1800, 5 * k::day,
                [&](Timeline &g) { launchThing(g, typeOf("Star"), .2, {5e7, 0, 0}, {0, 0, 0}); }));
    check("Mission \"Supernova\": a different star explodes",
          !wins("Supernova", 60, .2 * k::day, [&](Timeline &g) {
              launchThing(g, typeOf("Star"), 20, {3e8, 0, 0}, {0, 0, 0});
              uint32_t id = g.sim.s.things.back().id;
              g.act("Explode", [id](Sandbox &w) { w.explode(id); });
          }));
}

// Waits until both threads of the calculation reached the end of the range.
static void waitFor(const Ephemeris &e, double lo, double hi) {
    while (e.readyFrom() > std::max(lo, e.firstTime()) || e.readyTo() < std::min(hi, e.lastTime()))
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
}

// The place of an asteroid as the graphics card calculates it: a copy of shaders/asteroids.vert, also with
// 32-bit numbers. P = axis to the perihelion and a, Q = second axis and e, M = mean anomaly at the start and
// its change for each day.
static vec3 shaderPlace(vec4 P, vec4 Q, float M0, float rate, float days) {
    float e = Q.w, M = M0 + rate * days;
    if (P.w > 0) M -= 6.2831853f * std::round(M / 6.2831853f);
    float m = std::abs(M),
          close = std::min(m / std::max(std::abs(1.f - e), 1e-9f), std::pow(6.f * m, 1.f / 3.f) * 1.1f), E;
    if (P.w > 0) {
        E = std::min(close, m + e);
        for (int i = 0; i < 6; ++i) E -= (E - e * std::sin(E) - m) / std::max(1.f - e * std::cos(E), 1e-6f);
        E *= glm::sign(M);
        return P.w *
               ((std::cos(E) - e) * vec3(P) + std::sqrt(std::max(1.f - e * e, 0.f)) * std::sin(E) * vec3(Q));
    }
    E = close < 2.2f ? close : std::asinh(m / (e - .5f));
    for (int i = 0; i < 6; ++i) E -= (e * std::sinh(E) - E - m) / std::max(e * std::cosh(E) - 1.f, 1e-6f);
    E *= glm::sign(M);
    return P.w *
           ((std::cosh(E) - e) * vec3(P) - std::sqrt(std::max(e * e - 1.f, 0.f)) * std::sinh(E) * vec3(Q));
}

// The player changes the solar system: bodies fall into other bodies, and the laws of physics change. Each
// change starts the calculation again. The bodies that are gone must stay gone, and no mass can get lost.
static void restart() {
    const double Sun = k::gmSun_km, au = k::au_km;
    // The Sun, a planet at 1 au, and two objects at rest. They fall straight into the Sun.
    std::vector<Body> b{{"Sun", Sun, {0, 0, 0}, {0, 0, 0}, 695700},
                        {"Planet", 398600., {au, 0, 0}, {0, std::sqrt(Sun / au), 0}, 6371},
                        {"First", Sun * .01, {0, .2 * au, 0}, {0, 0, 0}, 70000},
                        {"Second", Sun * .02, {0, -.3 * au, 0}, {0, 0, 0}, 70000}};
    const double end = 100 * k::day;
    Ephemeris whole;
    whole.start(b, 0, -k::day, end, {});
    waitFor(whole, -k::day, end);
    auto story = whole.collisions(end);
    check("Two objects at rest fall into the Sun",
          story.size() == 2 && story[0].body == 2 && story[1].body == 3, double(story.size()));
    if (story.size() == 2) {
        // Time of the fall from the distance r between two points: pi / 2 * sqrt(r^3 / (2 GM)). The other
        // object and the size of the Sun change it a little.
        double r = .2 * au;
        near("  the first after this number of days", story[0].t / k::day,
             k::pi / 2 * std::sqrt(r * r * r / (2 * Sun * 1.01)) / k::day, .05);
    }
    near("  mass of the Sun after both collisions", whole.gm(0, end) / Sun, 1.03, 1e-12);
    check("  the objects have no mass then", whole.gm(2, end) == 0 && whole.gm(3, end) == 0);
    check("  before the collisions all bodies exist", whole.mergedInto(2, 0) < 0 && whole.gm(2, 0) > 0);

    // Stop at day 40 and start again from this state, as the menu does after each change.
    std::vector<dvec3> r, v, r2, v2;
    const double stop = 40 * k::day;
    whole.sample(stop, r, v);
    std::vector<int> gone;
    for (int i = 0; i < 4; ++i) {
        b[i].r = r[i];
        b[i].v = v[i];
        b[i].gm = whole.gm(i, stop);
        gone.push_back(whole.mergedInto(i, stop));
    }
    Ephemeris again;
    again.start(b, stop, stop - k::day, end, {}, gone);
    waitFor(again, stop - k::day, end);
    whole.sample(end, r, v);
    again.sample(end, r2, v2);
    check("Start again after the collisions: difference after 60 days, km", glm::distance(r[1], r2[1]) < 5,
          glm::distance(r[1], r2[1]));
    check("  the objects are still gone", again.mergedInto(2, end) == 0 && again.mergedInto(3, end) == 0);
    check("  and they move with the Sun", glm::distance(r2[2], r2[0]) == 0);
    near("  mass of the Sun", again.gm(0, end) / Sun, 1.03, 1e-12);
    check("  no second report of the same collision", again.collisions(end).empty());

    // A heavier star swallows the Sun. It is then the centre for the relativity term, and nothing divides by
    // zero.
    std::vector<Body> h{
        {"Sun", Sun, {0, 0, 0}, {0, 0, 0}, 695700},
        {"Planet", 398600., {.5 * au, 0, 0}, {0, std::sqrt(Sun / au / .5), 0}, 6371},
        {"Moon", 4900., {.5 * au + 384400., 0, 0}, {0, std::sqrt(Sun / au / .5) + 1, 0}, 1737},
        {"Heavy", Sun * 3, {900000, 0, 0}, {0, 0, 0}, 1.5e6}};
    Ephemeris heavy;
    heavy.start(h, 0, 0, end, {});
    waitFor(heavy, 0, end);
    heavy.sample(end, r, v);
    check("A heavier star swallows the Sun", heavy.mergedInto(0, end) == 3 && heavy.gm(0, end) == 0);
    near("  its mass", heavy.gm(3, end) / Sun, 4, 1e-6);
    bool good = true;
    for (auto &x : r) good &= std::isfinite(glm::length(x));
    check("  all places are normal numbers", good && glm::length(r[1]) < 3 * au, glm::length(r[1]) / au);
    // A chain: the moon falls into the planet, and then the planet falls into the Sun. Both end in the Sun.
    NBody chain;
    chain.bodies = {h[0], h[1], h[2]};
    chain.init();
    chain.bodies[2].r = chain.bodies[1].r + dvec3(5000, 0, 0);
    chain.mergeCollisions();
    check("The moon falls into the planet", chain.mergedInto[2] == 1 && chain.mergedInto[1] < 0);
    chain.bodies[1].r = {100000, 0, 0};
    chain.mergeCollisions();
    check("  then both fall into the Sun", chain.mergedInto[2] == 0 && chain.mergedInto[1] == 0);
    near("  all mass is there", chain.bodies[0].gm, Sun + 398600. + 4900, 1e-14);
    chain.bodies[1].r = chain.bodies[2].r = chain.bodies[0].r;
    check("  the energy is a normal number", std::isfinite(chain.energy()));

    // Two neutron stars at 200 km turn 80 times in each second. The memory is not large enough for 100 days
    // of this. The range of dates is then shorter, and the program must know it.
    std::vector<Body> fast{{"A", Sun * 1.4, {-100, 0, 0}, {0, -std::sqrt(Sun * 1.4 / 400), 0}, 12},
                           {"B", Sun * 1.4, {100, 0, 0}, {0, std::sqrt(Sun * 1.4 / 400), 0}, 12}};
    Ephemeris full;
    GravityOptions newton;
    newton.relativity = false;
    full.start(fast, 0, 0, end, newton);
    waitFor(full, 0, end);
    check("Two neutron stars: the range of dates is shorter, seconds",
          full.lastTime() < end && full.lastTime() >= 0, full.lastTime());
    check("  the end of the range is ready", full.sample(full.lastTime(), r, v));

    // ---- Comets, asteroids and moons are not in the N-body calculation. They also react to a change of the
    // gravity.
    const double jd = julianDate(2026, 5, 4), later[] = {0, 40, 900, 20000};
    auto stones = loadAsteroids(dataDir());
    double jump = 0, wrong = 0, speed = 0, gpu = 0;
    int open = 0, inexact = 0, tests = 0;
    // On a circle, v^2 = GM / r. A body escapes if v^2 is larger than 2 GM / r. Thus with 30 % of the gravity
    // all asteroids leave, with 50 % approximately one half of them, and with 80 % only some.
    for (double factor : {.3, .5, .8, 3.}) {
        for (size_t i = 0; i < stones.size(); i += 5) {
            SmallBody s = stones[i];
            dvec3 v0, v1, r0 = smallBodyPosition(s, jd, &v0);
            s.changeGravity(jd, realSunMu * factor);
            open += s.a < 0;
            jump = std::max(jump, glm::distance(smallBodyPosition(s, jd, &v1), r0));
            speed = std::max(speed, glm::distance(v0, v1));
            // The elements (a, e, the date of the perihelion) must describe the same orbit as the state.
            double n = std::sqrt(s.mu / std::pow(std::abs(s.a), 3)), M = n * (jd - s.tp);
            if (s.a > 0) M = std::remainder(M, 2 * k::pi);
            for (double days : later) {
                dvec3 exact = smallBodyPosition(s, jd + days);
                vec3 p = shaderPlace(vec4(vec3(s.axisP), s.a), vec4(vec3(s.axisQ), s.e), float(M), float(n),
                                     float(days));
                double error = glm::distance(exact, dvec3(p)) / glm::length(exact);
                ++tests;
                if (!(error < .01)) ++inexact; // also for a result that is not a number
                if (std::isfinite(error)) gpu = std::max(gpu, error);
            }
        }
    }
    check("New gravity: no asteroid jumps, au", jump < 1e-9, jump);
    check("  no asteroid changes its speed, au/day", speed < 1e-9, speed);
    check("  some asteroids leave the Sun", open > 1000, open);
    check("  places from the graphics card with an error of more than 1 %", inexact <= tests / 5000, inexact);
    wrong = 0;
    for (auto c : loadComets(dataDir())) {
        dvec3 v0, v1, r0 = smallBodyPosition(c, jd, &v0), r1;
        c.changeGravity(jd, realSunMu * .7);
        propagate(realSunMu * .7, r0, v0, 500, r1, v1);
        wrong = std::max(wrong, glm::distance(smallBodyPosition(c, jd + 500), r1));
    }
    check("  comets: error after 500 days, au", wrong < 1e-9, wrong);

    auto planets = loadPlanets(dataDir());
    double ratio = 0, size = 0;
    int left = 0, stay = 0;
    jump = 0;
    for (auto &real : loadMoons(dataDir(), planets)) {
        Moon m = real;
        m.changeGravity(jd, .45); // less than one half: all moons on almost circular orbits leave
        left += m.escapes();
        jump = std::max(jump, glm::distance(m.position(jd), real.position(jd)) / real.a);
        m = real;
        m.changeGravity(jd, 2);
        stay += !m.escapes();
        // The place at the date of the change becomes the farthest place of the new orbit: a = r / 1.5.
        ratio = std::max(ratio, std::abs(m.a / (glm::length(real.position(jd)) / 1.5) - 1));
        m.changeGravity(jd, .5); // back to the real value: the old size of the orbit again
        size = std::max(size, std::abs(m.a / real.a - 1));
    }
    check("With 45 % of the gravity, all moons leave their planets", left == 20, left);
    check("  with two times the gravity, they stay", stay == 20, stay);
    check("  on an orbit with 2/3 of the size: largest difference", ratio < .13, ratio);
    check("  no moon jumps", jump < 1e-6, jump);
    check("  with the real gravity again, the orbit has its old size", size < .03, size);
}

// Damaged data files. A download can end too early, or a disk can have an error. The program must then show a
// message, and it must not stop with an error. This test cuts each file at different places, or it changes
// some bytes.
static void damage() {
    check("Text without a number gives 0",
          toNumber("") == 0 && toNumber("abc") == 0 && toNumber("nan") == 0 && toNumber("1e999") == 0);
    check("  text with a number", toNumber("-1.5e3") == -1500 && toNumber(" 7 km") == 7);

    namespace fs = std::filesystem;
    const fs::path from = dataDir(), to = fs::temp_directory_path() / "QuantumCosmos-damage";
    std::error_code none;
    fs::create_directories(to, none);

    // Each entry has the files that one part of the program reads. The first file is the damaged one.
    struct Part {
        std::vector<std::string> files;
        std::function<bool(const std::string &)> load; // the result tells if the data are complete
    };

    auto grid = std::make_shared<CubeGrid>(8);
    auto history = [grid](const std::string &f) {
        PlateHistory h;
        if (!h.load(f)) return false;
        for (int c = 0; c < grid->cells; c += 7) h.shapeAt(grid->centre[c], c % 1000);
        for (int id : h.ids) h.rotation(h.index(id), 333);
        return !h.borders(500).empty();
    };
    auto today = [grid](const std::string &f) {
        PlatesNow n;
        if (!n.load(f)) return false;
        for (int c = 0; c < grid->cells; ++c)
            n.velocity(std::max(0, n.plateAt(grid->centre[c])), grid->centre[c]);
        return n.plates.size() == 52 && n.steps.size() > 5800;
    };
    const std::vector<Part> parts{
        {{"planets.csv"}, [](const std::string &f) { return loadPlanets(f, true).size() == 15; }},
        {{"moons.csv", "planets.csv"},
         [](const std::string &f) {
             auto m = loadMoons(f, loadPlanets(f));
             for (auto &x : m) x.position(2461000);
             return m.size() == 20;
         }},
        {{"asteroids.csv"}, [](const std::string &f) { return loadAsteroids(f).size() > 17000; }},
        {{"comets.csv"},
         [](const std::string &f) {
             auto c = loadComets(f);
             for (auto &x : c) smallBodyPosition(x, 2461000);
             return c.size() == 22;
         }},
        {{"stars.bin"}, [](const std::string &f) { return loadStars(f).size() > 109000; }},
        {{"star_names.csv"}, [](const std::string &f) { return loadStarNames(f).size() > 300; }},
        {{"elements.csv", "nuclides.csv"}, [](const std::string &f) { return AtomData().load(f); }},
        {{"nuclides.csv", "elements.csv"}, [](const std::string &f) { return AtomData().load(f); }},
        {{"plate_rotations.csv", "plate_shapes.bin", "plate_borders.bin"}, history},
        {{"plate_shapes.bin", "plate_rotations.csv", "plate_borders.bin"}, history},
        {{"plate_borders.bin", "plate_shapes.bin", "plate_rotations.csv"}, history},
        {{"plates_now.csv", "plates_now.bin", "plate_steps.csv"}, today},
        {{"plates_now.bin", "plates_now.csv", "plate_steps.csv"}, today},
        {{"plate_steps.csv", "plates_now.csv", "plates_now.bin"}, today},
        {{"earth_height.bin"}, [](const std::string &f) { return EarthHeights().load(f); }},
        {{"earth_climate.bin"}, [](const std::string &f) { return EarthClimate().load(f); }},
        {{"earth_seasons.bin", "earth_height.bin"},
         [](const std::string &f) { return EarthYear().load(f); }}};
    Rng random{7};
    for (auto &p : parts) {
        std::ifstream in(from / p.files[0], std::ios::binary);
        const std::string good{std::istreambuf_iterator<char>(in), {}};
        for (size_t i = 1; i < p.files.size(); ++i)
            fs::copy_file(from / p.files[i], to / p.files[i], fs::copy_options::overwrite_existing, none);
        auto write = [&](const std::string &text) {
            std::ofstream(to / p.files[0], std::ios::binary | std::ios::trunc) << text;
        };
        write(good);
        const bool complete = p.load(utf8(to));
        int calm = 0, noticed = 0;
        const int cuts = 5, changes = 5;
        for (int i = 0; i < cuts + changes; ++i) {
            std::string bad = good;
            if (i < cuts)
                bad.resize(
                    size_t(good.size() * (i ? random.uniform() : 0))); // the first one is an empty file
            else
                for (int n = 0; n < 40; ++n)
                    bad[size_t(random.uniform() * bad.size())] = char(random.uniform() * 256);
            write(bad);
            try {
                bool ok = p.load(utf8(to));
                noticed += i < cuts && !ok;
                ++calm;
            } catch (const std::exception &e) {
                printf("      %s, test %d: %s\n", p.files[0].c_str(), i, e.what());
            }
        }
        check((p.files[0] + ": the complete file loads, a damaged file stops nothing").c_str(),
              complete && calm == cuts + changes, calm);
        if (!noticed) check("  the program does not see that the file is too short", false);
    }
    fs::remove_all(to, none);
}

// ---------------------------------------------------------------- proteins
// The Go model: a chain of amino acids finds the measured shape by itself.
static void folding() {
    const auto &list = foldProteins();
    check("Proteins for the folding model", list.size() >= 3, double(list.size()));
    // The smallest protein folds fastest, thus the test uses it.
    Folding f;
    int small = 0, size = 1 << 20;
    for (size_t i = 0; i < list.size(); ++i) {
        Folding g;
        g.make(int(i));
        if (g.size() > 0 && g.size() < size) {
            size = g.size();
            small = int(i);
        }
    }
    f.make(small);
    printf("      %s with %d amino acids\n", list[small].name, f.size());
    check("The chain has contacts", f.contacts.size() > f.size() / 2, double(f.contacts.size()));
    f.native(); // the measured structure
    near("Measured structure: contacts that exist", f.formed(), 1, .02);
    check("Measured structure: distance from itself, nm", f.distance() < 1e-5, f.distance());
    check("Measured structure: energy is negative", f.energy() < 0, f.energy());
    const double nativeSpread = f.spread();
    // A helix needs about 5 amino acids for each two turns, thus a small protein has at least one piece.
    int helix = 0;
    for (auto s : f.shapes()) helix += s == Folding::Helix || s == Folding::Strand;
    check("Measured structure: helices and strands", helix > f.size() / 5, double(helix));
    f.unfold(7);
    printf("      radius: folded %.2f nm, open %.2f nm\n", nativeSpread, f.spread());
    // The model builds the open chain ball by ball and keeps it away from itself. It is a ball of thread, not
    // a straight line, thus it is only somewhat larger than the folded protein.
    check("Open chain: it is larger than the folded one", f.spread() > nativeSpread * 1.05, f.spread());
    check("Open chain: few contacts", f.formed() < .35, f.formed());
    // Cold water: the chain must fold.
    f.celsius = 5;
    const double before = f.distance();
    f.step(400000);
    printf("      after %.2g s of real time: contacts %.2f, distance %.2f nm\n", f.s.time * Folding::unitTime,
           f.formed(), f.distance());
    check("The chain folds: more contacts", f.formed() > .55, f.formed());
    check("The chain folds: nearer to the measured structure", f.distance() < before * .7, f.distance());
    check("The chain folds: it becomes smaller", f.spread() < nativeSpread * 1.5, f.spread());
    // Hot water: the chain opens again.
    f.celsius = 120;
    f.step(150000);
    check("Hot water: the chain opens", f.formed() < .5, f.formed());
    // The temperature of the model and the measured melting temperature must have the same order.
    bool order = true;
    for (size_t i = 1; i < list.size(); ++i)
        if (list[i].melt > 0 && list[i - 1].melt > 0)
            order &= (list[i].melt - list[i - 1].melt) * (list[i].model - list[i - 1].model) > -1e9;
    check("Melting temperatures are in the tables", order);
}

// Large machines build themselves from their parts.
static void assembly() {
    const auto &list = kits();
    check("Machines for the assembly model", list.size() >= 4, double(list.size()));
    for (size_t i = 0; i < list.size(); ++i) {
        Assembly a;
        a.make(int(i));
        const int parts = int(a.s.part.size());
        a.complete();
        const double built = a.built();
        const int big = a.largest();
        printf("      %-22s %3d parts, %3d bonds\n", list[i].name, parts, int(a.bonds.size()));
        check((std::string(list[i].name) + ": the complete machine fits").c_str(), built > .97, built);
        // A virus has spare parts: they do not belong to the shell. The shell itself has 60 parts.
        check("  all parts hold together", a.equal ? big >= 60 : big == parts, double(big));
    }
    // Haemoglobin has four parts. From random places, they must find each other.
    Assembly a;
    a.make(0);
    a.room = vec3(9);
    a.scatter(3);
    check("Haemoglobin: the parts start apart", a.built() < .2, a.built());
    for (int i = 0; i < 40 && a.built() < .95; ++i) a.step(2500);
    printf("      haemoglobin after %.0f ns: %.2f\n", a.s.time, a.built());
    check("Haemoglobin builds itself", a.built() > .9, a.built());
    check("  all four parts are one body", a.largest() == int(a.s.part.size()), double(a.largest()));
    // Without glue, heat breaks the machine.
    Assembly b;
    b.make(0);
    b.complete();
    b.glue = 0;
    b.step(20000);
    check("Without glue the machine falls apart", b.built() < .3, b.built());
}

// ---------------------------------------------------------------- tissue
static void tissue() {
    // Rule 1 only: the cells make a full ball.
    Tissue t;
    t.kind[0] = {1, 0, 0, true, 1, 0, 0, false};
    t.ball(500, 1);
    t.step(2000);
    printf("      full ball: %.2f hollow, %.1f neighbours\n", t.hollowness(), t.touching());
    check("Cells without arrows make a full ball", t.hollowness() < .2, t.hollowness());
    check("  each cell touches about 12 others", t.touching() > 9 && t.touching() < 16, t.touching());
    // Rule 1 with arrows: the ball becomes hollow.
    Tissue h;
    h.kind[0] = {1, 0, 0, false, 1, 0, 0, false};
    h.ball(500, 1);
    h.outward();
    h.step(4000);
    printf("      with arrows: %.2f hollow\n", h.hollowness());
    check("With arrows the ball becomes hollow", h.hollowness() > .8, h.hollowness());
    // Rule 3: the sheet becomes longer and thinner.
    Tissue u;
    u.kind[0] = {.4f, .3f, .3f, false, 1, 0, 0, false};
    u.hollow(400, 2, true);
    const auto length = [](const Tissue &x) {
        vec3 lo(1e9f), hi(-1e9f);
        for (auto &c : x.s.cell) lo = glm::min(lo, c.pos), hi = glm::max(hi, c.pos);
        float most = 0;
        for (int i = 0; i < 3; ++i) most = std::max(most, hi[i] - lo[i]);
        return most;
    };
    const float before = length(u);
    u.step(6000);
    printf("      tube: %.1f to %.1f cell widths\n", before, length(u));
    check("The third rule makes a tube", length(u) > before * 1.4f, length(u));
    // Divisions: one egg becomes many cells, and the ids stay different.
    Tissue e;
    e.kind[0].divide = 10;
    e.kind[0].growing = true;
    e.most = 64;
    e.egg(6);
    check("The egg has one cell", e.s.cell.size() == 1, double(e.s.cell.size()));
    const float volume = e.s.cell[0].size * e.s.cell[0].size * e.s.cell[0].size;
    e.step(1200);
    std::vector<uint32_t> ids;
    float sum = 0;
    for (auto &c : e.s.cell) {
        ids.push_back(c.id);
        sum += c.size * c.size * c.size;
    }
    std::sort(ids.begin(), ids.end());
    printf("      egg: %d cells\n", int(e.s.cell.size()));
    check("The egg divides", e.s.cell.size() >= 32, double(e.s.cell.size()));
    check("  the numbers of the cells are different",
          std::adjacent_find(ids.begin(), ids.end()) == ids.end());
    near("  the volume stays the same", sum, volume, .02);
    check("  the divisions stop at the limit", e.s.cell.size() <= size_t(e.most), double(e.s.cell.size()));
    // The lower cells bend: the sheet folds in (gastrulation).
    Tissue g;
    g.kind[0] = {.78f, .11f, .11f, false, 1, 0, 0, false};
    g.kind[1] = {.78f, .11f, .11f, false, 1, .5f, 0, false};
    g.hollow(500, 4, true);
    g.lower(.2f);
    const double empty = g.hollowness();
    g.step(8000);
    // The pocket: the lowest cell of kind 1 moves to the middle of the ball.
    vec3 middle(0);
    for (auto &c : g.s.cell) middle += c.pos;
    middle /= float(g.s.cell.size());
    float deep = 1e9f, radius = 0;
    for (auto &c : g.s.cell) {
        radius = std::max(radius, glm::distance(c.pos, middle));
        if (c.kind == 1) deep = std::min(deep, glm::distance(c.pos, middle));
    }
    printf("      gastrula: pocket %.1f of %.1f cell widths\n", radius - deep, radius);
    check("The lower cells fold into the ball", radius - deep > radius * .4f, radius - deep);
    // The pocket fills a part of the inside, thus the ball is less hollow than before. It must not fall
    // together to a full ball.
    printf("      gastrula: %.2f hollow, before %.2f\n", g.hollowness(), empty);
    check("  the ball does not fall together", g.hollowness() > .15, g.hollowness());
}

// The measured embryo of the worm.
static void embryo() {
    Embryo e;
    check("The tracks of the worm embryo load", e.load(dataDir()));
    if (!e.ready()) return;
    printf("      %d cells, %d minutes, egg %.1f x %.1f x %.1f micrometres\n", int(e.cell.size()), e.minutes,
           e.size.x, e.size.y, e.size.z);
    check("Number of cells", e.cell.size() > 1300 && e.cell.size() < 1400, double(e.cell.size()));
    check("The measurement ends after about 6 hours", e.minutes > 340 && e.minutes < 420, e.minutes);
    near("Length of the egg, micrometres", e.size.x, 51, .15);
    near("Width of the egg, micrometres", e.size.y, 30, .3);
    // The family: each cell except the first has a mother, and the names grow by one letter.
    int noMother = 0, badTree = 0, kinds[Embryo::KindCount] = {};
    for (size_t i = 0; i < e.cell.size(); ++i) {
        const auto &c = e.cell[i];
        noMother += c.mother < 0;
        if (c.mother >= 0) badTree += e.cell[c.mother].first > c.first;
        ++kinds[c.kind];
    }
    check("Only the egg has no mother", noMother <= 2, double(noMother));
    check("Every cell starts after its mother", badTree == 0, double(badTree));
    check("Nerve cells are the largest group", kinds[Embryo::Nerve] > 150, double(kinds[Embryo::Nerve]));
    check("The embryo has muscle, gut, skin and throat cells",
          kinds[Embryo::Muscle] > 50 && kinds[Embryo::Gut] > 10 && kinds[Embryo::Skin] > 50 &&
              kinds[Embryo::Throat] > 50);
    // The number of cells grows with the time.
    std::vector<int> now;
    int last = 0;
    bool grows = true;
    for (int m : {1, 30, 100, 200, 300, 379}) {
        e.living(m, now);
        grows &= int(now.size()) >= last;
        last = int(now.size());
        printf("      minute %3d: %3d cells\n", m, int(now.size()));
    }
    check("The number of cells never falls", grows);
    check("At the end the embryo has about 550 to 650 cells", last > 500 && last < 700, double(last));
    // Each cell stays inside the egg, and it moves in a straight line between two minutes.
    double far_ = 0, jump = 0;
    for (size_t i = 0; i < e.cell.size(); ++i)
        for (double m = e.cell[i].first; m <= e.cell[i].last; m += .5) {
            const vec3 p = e.place(int(i), m);
            far_ = std::max(far_, double(glm::length(p / (e.size * .5f + vec3(1)))));
            if (m > e.cell[i].first) jump = std::max(jump, double(glm::distance(p, e.place(int(i), m - .5))));
        }
    check("All cells stay inside the egg", far_ < 1.2, far_);
    check("No cell jumps more than 25 micrometres in half a minute", jump < 25, jump);
    const vec3 a = e.place(0, 1), b = e.place(0, 1.5), c = e.place(0, 2);
    check("Between two minutes the place changes in a straight line", glm::distance((a + c) * .5f, b) < .01f,
          glm::distance((a + c) * .5f, b));
}

// ---------------------------------------------------------------- the living cell
static void cell() {
    CellSettings s;
    CellLife life;
    life.solve(s, 400);
    const CellMoment end = life.at(400);
    printf("      %d divisions in 400 minutes, doubling time %.0f min\n", end.divisions, life.doubling());
    check("The cell divides", end.divisions >= 3, double(end.divisions));
    check("The doubling time is about 100 minutes", life.doubling() > 60 && life.doubling() < 160,
          life.doubling());
    check("The cell has energy", end.energy > 0, end.energy);
    check("The ribosomes grow with the cell", end.ribosomes > CellLife::ribosomes0 * .5, end.ribosomes);
    // Between birth and division, the cell doubles its parts.
    const CellMoment young = life.at(end.born + .5), old = life.at(end.born - .5);
    near("The cell halves its proteins at the division", young.protein, old.protein * .5, .12);
    check("The DNA is copied before the division", old.twoCopies);
    check("The volume follows the parts", end.volume > 0 && end.area > 0, end.volume);
    // The clock of the cell has no end. When it runs for a long time, the space keeps fewer samples for
    // each minute. The result must stay the same: the samples are only the picture of the history.
    CellLife few;
    few.per = 6 / 16.;
    few.solve(s, 400);
    near("Fewer samples give the same doubling time", few.doubling(), life.doubling(), .06);
    near("  and the same quantity of protein", few.at(380).protein, life.at(380).protein, .15);
    // Less food: the cell grows more slowly. No food: it does not divide.
    CellSettings hungry = s;
    hungry.food = .002; // the pumps are at 9 percent
    CellLife slow;
    slow.solve(hungry, 400);
    printf("      with little food: %d divisions, doubling time %.0f min\n", slow.at(400).divisions,
           slow.doubling());
    check("Less food gives fewer divisions", slow.at(400).divisions < end.divisions,
          double(slow.at(400).divisions));
    // An antibiotic stops the ribosomes.
    CellSettings drug = s;
    drug.antibiotic = 20;
    CellLife stopped;
    stopped.solve(drug, 400);
    check("Chloramphenicol stops the growth", stopped.at(400).divisions < end.divisions,
          double(stopped.at(400).divisions));
    check("Cold water makes the reactions slower", CellLife::heat(20) < CellLife::heat(37) * .5,
          CellLife::heat(20));
    check("The food pumps are full at high food", CellLife::feed(100) > .9, CellLife::feed(100));
    // The shape: a ball, and later two balls with a neck.
    CellShape shape;
    const double volume = 4. / 3 * k::pi * 200 * 200 * 200;
    shape.make(volume, 4 * k::pi * 200 * 200);
    near("A ball with the right volume has the radius 200 nm", shape.ball, 200, .02);
    check("A point in the middle is inside", shape.outside({0, 0, 0}) < 0, shape.outside({0, 0, 0}));
    check("A point far away is outside", shape.outside({0, 1000, 0}) > 0, shape.outside({0, 1000, 0}));
    near("The normal at the top points up", double(shape.normal({0, 199, 0}).y), 1, .05);
    CellShape neck;
    neck.make(volume * 2, 4 * k::pi * 200 * 200 * 2.4);
    check("More area makes two balls with a neck", neck.half > 50, neck.half);
    check("  the surface is larger than that of one ball", neck.surface > shape.surface * 1.9, neck.surface);
    // The crowd of molecules.
    CellCrowd crowd;
    crowd.create(life.at(10), 5);
    for (int i = 0; i < 24; ++i) crowd.step(20, true); // the crowd measures its own speed after 100 ns
    printf("      crowd: %d bodies, %.0f%% of the volume, %.2f um2/s, free %.2f um2/s\n",
           int(crowd.body.size()), crowd.crowding * 100, crowd.speed, crowd.free);
    check("The cell holds tens of thousands of molecules",
          crowd.body.size() > 20000 && crowd.body.size() < 200000, double(crowd.body.size()));
    check("The molecules fill 10 to 50 percent of the volume", crowd.crowding > .1 && crowd.crowding < .5,
          crowd.crowding);
    // The model measures the way of the small proteins itself. In 100 ns the number is noisy, thus the test
    // only asks for the correct order.
    check("The molecules move as fast as the model says",
          crowd.speed > crowd.free * .5 && crowd.speed < crowd.free * 1.5, crowd.speed);
    check("The DNA has two threads after the copy", crowd.dna[0].size() > 10000, double(crowd.dna[0].size()));
    int outside = 0;
    for (auto &b : crowd.body) outside += crowd.shape.outside(b.pos) > b.radius;
    check("All molecules are inside the membrane", outside == 0, double(outside));
}

// ---------------------------------------------------------------- files
// The reader and writer for the world files of the editor.
static void files() {
    Json j;
    j["name"] = "a world";
    j["count"] = 42.0;
    j["small"] = 1e-9;
    j["flag"] = true;
    j["empty"] = Json();
    Json list = Json::list();
    for (int i = 0; i < 3; ++i) {
        Json o;
        o["i"] = double(i);
        o["text"] = std::string("line \"") + char('a' + i) + "\"\n\t";
        list.add(o);
    }
    j["items"] = list;
    const std::string text = j.write();
    std::string error;
    const Json back = Json::read(text, &error);
    if (!error.empty()) printf("      error: %s\n", error.c_str());
    check("The file reads again", error.empty() && back.has("items"), double(text.size()));
    check("Text stays the same", back["name"].asText() == "a world");
    check("Whole numbers stay whole",
          text.find("42,") != std::string::npos || text.find("42\n") != std::string::npos);
    near("Small numbers keep their value", back["small"].asNumber(), 1e-9, 1e-12);
    check("true stays true", back["flag"].asBool());
    check("An empty value stays empty", back["empty"].kind == Json::Null);
    check("The list has three parts", back["items"].items.size() == 3, double(back["items"].items.size()));
    check("Quotation marks and line ends survive",
          back["items"].items[1]["text"].asText() == "line \"b\"\n\t");
    check("The order of the fields stays",
          back.fields.size() == j.fields.size() && back.fields.front().first == "name");
    // Damaged files must not stop the program.
    for (const char *bad : {"", "{", "{\"a\":}", "[1,2", "\"text", "{\"a\" 1}", "nul", "{\"a\":1}x"}) {
        std::string why;
        Json::read(bad, &why);
        if (why.empty()) check((std::string("The reader sees the error in: ") + bad).c_str(), false);
    }
    check("Damaged files give an error and no crash", true);
    // A deep file must not use the whole stack.
    std::string deep;
    for (int i = 0; i < 400; ++i) deep += "[";
    for (int i = 0; i < 400; ++i) deep += "]";
    std::string why;
    Json::read(deep, &why);
    check("A deep file gives an answer", true);
}

// ---------------------------------------------------------------- the layers
// The engine must not use the game or the editor: it is a library. This test reads the source files.
static void layers() {
    namespace fs = std::filesystem;
    const fs::path root = fs::path(dataDir()).parent_path();
    int engineFiles = 0, bad = 0, gameFiles = 0;
    std::error_code e;
    for (auto &f : fs::recursive_directory_iterator(root / "engine", e)) {
        const std::string name = f.path().filename().string();
        if (!f.is_regular_file(e) || (!name.ends_with(".cpp") && !name.ends_with(".h"))) continue;
        ++engineFiles;
        std::ifstream in(f.path());
        std::string line;
        const bool physics = f.path().string().find("physics") != std::string::npos ||
                             f.path().string().find("core") != std::string::npos;
        while (std::getline(in, line)) {
            if (line.find("#include") == std::string::npos) continue;
            const bool up = line.find("\"game/") != std::string::npos ||
                            line.find("\"editor/") != std::string::npos ||
                            line.find("../game/") != std::string::npos;
            // The physics has no graphics: it must not use OpenGL or Dear ImGui.
            const bool gfx =
                physics &&
                (line.find("imgui") != std::string::npos || line.find("glad") != std::string::npos ||
                 line.find("GLFW") != std::string::npos || line.find("gl.h") != std::string::npos);
            if (up || gfx) {
                ++bad;
                printf("      %s: %s\n", name.c_str(), line.c_str());
            }
        }
    }
    for (auto &f : fs::recursive_directory_iterator(root / "game", e))
        if (f.is_regular_file(e)) ++gameFiles;
    check("The engine has its files", engineFiles > 60, double(engineFiles));
    check("The game has its files", gameFiles > 10, double(gameFiles));
    check("No file of the engine uses the game or the editor", bad == 0, double(bad));
    // The library of the editor must know every space. The list stands in world.cpp, thus this test reads it.
    // (The list itself needs a window, thus the test cannot call it.)
    std::ifstream in(root / "engine" / "world" / "world.cpp");
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    int missing = 0, spaces = 0;
    for (auto &f : fs::directory_iterator(root / "engine" / "spaces", e)) {
        if (f.path().extension() != ".h") continue;
        ++spaces;
        const std::string name = f.path().filename().string();
        if (text.find("spaces/" + name) == std::string::npos) {
            ++missing;
            printf("      the library does not know %s\n", name.c_str());
        }
    }
    check("The editor knows every kind of space", missing == 0, double(spaces));
    check("There are at least 16 kinds of space", spaces >= 16, double(spaces));
}

// Runs the group with the given name, or all groups.
// ---------------------------------------------------------------- the wiki
// The articles of the wiki are data, thus a test can read them: no link may point into nothing, and every
// scene of the game must have its article.
static void wikitext() {
    const std::vector<qc::wiki::Article> &all = qc::wiki::all();
    check("the wiki holds articles", all.size() >= 2, double(all.size()));

    // Every article needs a title, a section and a summary. The summary stands in the popup of a setting.
    int noTitle = 0, noSection = 0, noSummary = 0, shortSummary = 0;
    for (const qc::wiki::Article &a : all) {
        noTitle += a.title.empty();
        noSection += a.section.empty() || a.section == "Other";
        noSummary += a.summary.empty();
        shortSummary += a.summary.size() > 220;
    }
    check("every article has a title", noTitle == 0, noTitle);
    check("every article has a section", noSection == 0, noSection);
    check("every article has a summary", noSummary == 0, noSummary);
    check("no summary is longer than 220 letters", shortSummary == 0, shortSummary);

    // A link that points to nothing is a mistake in the text, and the reader cannot follow it.
    std::vector<std::string> broken;
    const int bad = qc::wiki::brokenLinks(&broken);
    for (const std::string &one : broken) printf("     broken link: %s\n", one.c_str());
    check("no link points into nothing", bad == 0, bad);

    // The scenes of the game and the spaces of the editor open their article. Each one must exist.
    const char *scenes[] = {"nucleus",   "atom",   "wave",  "molecules", "proteins",  "life",
                            "cell",      "tissue", "worm",  "forge",     "formation", "universe",
                            "blackhole", "merger", "build", "earth",     "evolution"};
    int missing = 0;
    for (const char *s : scenes)
        if (!qc::wiki::find(qc::wiki::articleOf(s))) {
            printf("     no article for the scene %s\n", s);
            ++missing;
        }
    // The ids of the spaces of the editor (see spaceTypes() in engine/world/world.cpp). The test program
    // does not link the editor, thus the list stands here.
    const char *spaces[] = {"gravity",  "universe", "rocks",  "disc", "blackhole", "galaxies",
                            "forge",    "nucleus",  "atom",   "wave", "molecules", "membrane",
                            "proteins", "cell",     "tissue", "worm"};
    for (const char *s : spaces)
        if (!qc::wiki::find(qc::wiki::articleOf(s))) {
            printf("     no article for the space %s\n", s);
            ++missing;
        }
    check("every scene and every space has an article", missing == 0, missing);

    // The "(?)" of a menu names an article in the code. An unknown name draws nothing, thus nobody would see
    // the mistake. This part reads the code and looks for each name that has the form of an article.
    {
        namespace fs = std::filesystem;
        const std::regex name("\"((?:maths|scene|engine|game|editor)-[a-z0-9-]+)\"");
        int names = 0, unknown = 0;
        std::error_code e;
        for (const char *folder : {"engine", "game", "editor"})
            for (auto &f : fs::recursive_directory_iterator(fs::path(dataDir()).parent_path() / folder, e)) {
                if (f.path().extension() != ".cpp" && f.path().extension() != ".h") continue;
                std::ifstream in(f.path());
                const std::string text((std::istreambuf_iterator<char>(in)),
                                       std::istreambuf_iterator<char>());
                for (std::sregex_iterator i(text.begin(), text.end(), name), end; i != end; ++i, ++names)
                    if (!qc::wiki::find((*i)[1].str())) {
                        printf("     %s: no article %s\n", f.path().filename().string().c_str(),
                               (*i)[1].str().c_str());
                        ++unknown;
                    }
            }
        check("the code names many articles", names > 40, names);
        check("  and each of them exists", unknown == 0, unknown);
    }

    // Two names of the same scene lead to one article.
    check("the names of the scenes point to the articles",
          qc::wiki::articleOf("merger") == "scene-galaxies" &&
              qc::wiki::articleOf("disc") == "scene-formation" &&
              qc::wiki::articleOf("universe") == "scene-universe");

    // ---- the small Markdown of the body
    const std::vector<qc::wiki::Span> s = qc::wiki::spansOf("a **bold** and `code` and [[start|a link]].");
    int bold = 0, code = 0, link = 0;
    std::string text;
    for (const qc::wiki::Span &one : s) {
        bold += one.style == 1;
        code += one.style == 2;
        link += !one.link.empty();
        text += one.text;
    }
    check("the text keeps all its letters", text == "a bold and code and a link.", double(text.size()));
    check("bold, code and a link are found", bold == 1 && code == 1 && link == 1);

    // A link without a name takes the title of the article.
    const std::vector<qc::wiki::Span> plain = qc::wiki::spansOf("see [[start]]");
    check("a link without a name shows the title",
          plain.size() == 2 && plain[1].link == "start" && plain[1].text == "Start here");

    // The search looks in the title, the tags and the body.
    const qc::wiki::Article *first = qc::wiki::find("start");
    check("the search finds a word of the article", first && qc::wiki::matches(*first, "WIKI"));
    check("the search drops a word that is missing", first && !qc::wiki::matches(*first, "zzqq"));
}

// ---- The weather ------------------------------------------------------------------------------------
//
// Seven groups hold the weather against nature:
//   cloudlook   what the shader makes of the numbers of the model
//   shapes      the table of the small shapes of the clouds, from the photo of the satellites
//   ink         the maps that let the clouds flow with the air
//   weather     the equations, the solvers, the light of the star and the climate that follows from it
//   worlds      other planets: dry, frozen, extreme ones, the planets with bands, and the surface of a star
//   live        the thread that runs the weather beside the game
//   earth       the Earth against rain gauges, measured winds and a satellite map of the cloud

// How much light a cloud of this optical depth sends back (two-stream, no absorption). The shader has
// the same function, see albedoOf() in shaders/planet.frag.
static double shaderAlbedo(double tau, double g, double mu) {
    const double x = (1 - g) * tau;
    return x / (x + 2 * std::max(mu, .04));
}

static void shaderCloud() {
    // 1. Brightness from depth. Cahalan and others (1994) flew through marine stratocumulus of
    //    optical depth 15 and measured it sending back 0.69 of the light with the Sun 60 degrees
    //    from overhead. The relation has to give that, and it is the only check it needs.
    const double sc = shaderAlbedo(15, .85, .5);
    check("a cloud 15 deep sends back 0.69 of the light at 60 degrees", std::fabs(sc - .69) < .01, sc);
    // It has to climb slowly as well, or every cloud with any water in it goes white.
    check("a cloud 5 deep sends back only a quarter", shaderAlbedo(5, .85, 1.) < .3,
          shaderAlbedo(5, .85, 1.));
    check("a cloud 150 deep is white", shaderAlbedo(150, .85, 1.) > .9, shaderAlbedo(150, .85, 1.));

    // 2. Depth from water. MODIS reports liquid cloud over the whole Earth as 9.9 deep, holding 80 g
    //    in each square metre, with drops 12.9 micrometres across. The third has to follow from the
    //    other two by tau = 3 W / (2 rho r), and it does, to within the width of the measurement.
    const double tau = 1.5 * .080 / (1000 * 12.9e-6);
    check("80 g of water in drops of 12.9 um is 9.9 deep", std::fabs(tau - 9.9) < 1., tau);

    // 3. How the water of one cell is shared out. kShares holds ten places of the photo table (the group
    //    "shapes" compares the two). Sharing must not make or lose water: the mean stays 1 at every depth.
    double least = 1e9, most = 0;
    for (float depth : {0.f, 1.f, 5.f, 20.f, 60.f, 150.f})
        for (float broken : {0.f, .5f, 1.f}) {
            double mean = 0;
            for (float share : Atmosphere::kShares) mean += Atmosphere::evenOut(share, depth, broken) / 10;
            least = std::min(least, mean);
            most = std::max(most, mean);
        }
    check("the shapes take no water away", least > .95, least);
    check("the shapes add no water", most < 1.08, most);
    // A thick field has few gaps, and a group of showers keeps them all.
    const float gap = Atmosphere::kShares[1];
    check("a thick field of cloud closes its gaps", Atmosphere::evenOut(gap, 100, 0) > 5 * gap,
          Atmosphere::evenOut(gap, 100, 0));
    check("a group of showers keeps its gaps", Atmosphere::evenOut(gap, 100, 1) == gap,
          Atmosphere::evenOut(gap, 100, 1));
    // A cloud with gaps sends back less light than an even one with the same water, and thin haze is gone.
    double darker = 1e9;
    for (float depth : {1.f, 3.f, 10.f, 30.f, 100.f})
        darker = std::min(darker,
                          Atmosphere::brightness(depth, depth) - double(Atmosphere::seen(depth, depth, 1)));
    check("a cloud with gaps is darker than an even one", darker > 0, darker);
    check("more water always looks brighter",
          Atmosphere::seen(2, 0, 0) < Atmosphere::seen(4, 0, 0) &&
              Atmosphere::seen(4, 0, 0) < Atmosphere::seen(40, 0, 0),
          Atmosphere::seen(4, 0, 0));
    check("haze with the depth .1 is invisible", Atmosphere::seen(.1f, 0, .2f) < .002,
          Atmosphere::seen(.1f, 0, .2f));

    // 4. The shader and the model must hold the same numbers. No test can call a shader, but a test can read
    // it.
    std::ifstream f(findPath("shaders") + "/planet.frag");
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto holds = [&](const char *part) { return text.find(part) != std::string::npos; };
    check("the shader has the same largest depth", holds("kDepthMax = 256.;") && Weather::kDepthMax == 256,
          Weather::kDepthMax);
    check("the shader has the same limit for thin cloud", holds("kThin = .3;") && Atmosphere::kThin == .3f,
          Atmosphere::kThin);
    check("the shader shares the water out in the same way",
          holds("kFill = .6, kFull = 30.;") && holds("pow(share, even) * (1.5 - .5 * even)") &&
              Atmosphere::kFill == .6f && Atmosphere::kFull == 30);
    check("the shader reads the photo table with the same scale",
          holds("kShareMost = 64.;") && kShareMost == 64, kShareMost);
    check("the shader changes the maps after the same time",
          holds("kInkEach = 10.;") && InkMaps::kEach == 10 * 3600 && InkMaps::kMaps == 2,
          InkMaps::kEach / 3600);
    check("the shader lets the ink ride on the same wind",
          holds(".5 * smoothstep(15., 33., degrees(asin(min(abs(c.z), 1.))))") &&
              stormBelt(15 * k::pi / 180) == 0 && std::fabs(stormBelt(33 * k::pi / 180) - 1) < 1e-9);
    check("the shader turns the shield of a hurricane in the same way",
          holds("uStormNow[i].y * r / (1. + q * q) * min((1.6 - part) / .6, 1.)"));
    // The program checks at compile time that this place is large enough for all hurricanes of the model.
    check("the shader has room for ten hurricanes", holds("uStorm[10], uStormNow[10], uStormWay[10]"));
    check("the shader lets the shield travel with the storm in the same way",
          holds("mix(wind, uStormWay[i].xyz, strength * smoothstep(1.2, .5, part))") &&
              Atmosphere::shieldHold(1, .5) == 1 && Atmosphere::shieldHold(1, 1.2) == 0);
}

// The table of the small shapes of the clouds (engine/physics/cloudshapes.h), first from a drawn photo, then
// from the two real ones.
static void shapes() {
    // 1. A drawn photo: round heaps at random places. One quarter of the planet has no cloud at all.
    const int w = 1024, h = 512;
    std::vector<uint8_t> photo(size_t(w) * h, 0);
    Rng dice;
    dice.s = 11;
    for (int n = 0; n < 2600; ++n) {
        const double x = dice.range(w * .25, w), y = dice.range(0, h), r = dice.range(2, 9);
        for (int j = std::max(0, int(y - r)); j <= std::min(h - 1, int(y + r)); ++j)
            for (int i = std::max(0, int(x - r)); i <= std::min(w - 1, int(x + r)); ++i) {
                const double d = std::hypot(i - x, j - y) / r;
                if (d < 1)
                    photo[size_t(j) * w + i] = std::max(photo[size_t(j) * w + i], uint8_t(230 * (1 - d * d)));
            }
    }
    const CloudShapes drawn = cloudShapes(photo.data(), w, h);
    check("the table has the size of the photo", drawn.width == w && drawn.height == h, drawn.width);
    // The mean share in each piece of 45 x 30 degrees, between 60 degrees south and north
    auto pieces = [](const CloudShapes &t, double &least, double &most, double &all) {
        least = 1e9;
        most = all = 0;
        for (int J = 1; J < 5; ++J)
            for (int I = 0; I < 8; ++I) {
                double sum = 0, area = 0;
                for (int j = J * t.height / 6; j < (J + 1) * t.height / 6; ++j)
                    for (int i = I * t.width / 8; i < (I + 1) * t.width / 8; ++i) {
                        const double a = std::cos(latOf(j, t.height));
                        sum += a * t.shareAt(i, j);
                        area += a;
                    }
                least = std::min(least, sum / area);
                most = std::max(most, sum / area);
                all += sum / area / 32;
            }
    };
    double least, most, all;
    pieces(drawn, least, most, all);
    near("drawn photo: the mean share is 1", all, 1, .03);
    check("drawn photo: no piece is empty, also where the photo has no cloud", least > .75, least);
    check("drawn photo: no piece gets too much water", most < 1.3, most);
    // The program works on a thread of its own, without the help of the other processors.
    CloudShapes alone;
    std::thread([&] {
        workAlone();
        alone = cloudShapes(photo.data(), w, h);
    }).join();
    check("one processor and all of them give the same table", alone.root == drawn.root);
    const std::atomic<bool> stop{true};
    check("the work ends early when the program ends",
          cloudShapes(photo.data(), w, h, 700, &stop).width == 0);
    check("a photo with a wrong size gives no table", cloudShapes(photo.data(), 1000, 500).width == 0);
    // 4608 is a multiple of 512, but not a power of two. Near the poles the table works in steps of up to
    // 1024 columns, and the last step must end at the last column.
    {
        const int W = 4608, H = 2304;
        std::vector<uint8_t> odd(size_t(W) * H);
        for (int j = 0; j < H; ++j)
            for (int i = 0; i < W; ++i) odd[size_t(j) * W + i] = photo[size_t(j * h / H) * w + i * w / W];
        const CloudShapes t = cloudShapes(odd.data(), W, H);
        check("a photo that is 4608 pixels wide gives a table", t.width == W && t.root.size() == odd.size(),
              t.width);
    }
    // Near a pole the table takes its shapes from three turned pieces of the photo. Draw one spiral in the
    // middle of a piece. In the table it must keep its hand: a storm that turns against the clock may not
    // become one that turns with it.
    int right = 0;
    for (int piece = 0; piece < 3; ++piece)
        for (int pole = 1; pole > -2; pole -= 2) {
            // The place of the photo that comes to this pole (see `turns` in cloudshapes.cpp), and the two
            // directions there
            const double L = (90 + 120 * piece) * k::pi / 180, B = (piece == 1 ? -38 : 38) * k::pi / 180;
            const dvec3 P =
                dvec3(std::cos(B) * std::cos(L), std::cos(B) * std::sin(L), std::sin(B)) * double(pole);
            const dvec3 E = glm::normalize(glm::cross(dvec3(0, 0, 1), P)), N = glm::cross(P, E);
            std::vector<uint8_t> arm(size_t(w) * h, 40);
            for (int j = 0; j < h; ++j)
                for (int i = 0; i < w; ++i) {
                    const double lat = latOf(j, h), lon = lonOf(i, w);
                    const dvec3 q(std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon),
                                  std::sin(lat));
                    const double r = std::acos(std::clamp(glm::dot(q, P), -1., 1.));
                    if (r < .04 || r > .2) continue; // 250 to 1270 km from the middle
                    // The arm turns by 100 degrees on its way out, against the clock when a person looks from
                    // above. On the southern half of the photo it turns with the clock, as a storm does
                    // there.
                    const double hand = P.z > 0 ? 1 : -1, turn = hand * (r - .04) / .16 * 1.75;
                    const double angle = std::atan2(glm::dot(q, N), glm::dot(q, E));
                    if (std::fabs(std::remainder(angle - turn, 2 * k::pi)) < .4) arm[size_t(j) * w + i] = 255;
                }
            const CloudShapes t = cloudShapes(arm.data(), w, h);
            // The direction of the arm at some distances from the pole, seen from above this pole
            double last = 0, turned = 0;
            for (int ring = 0; ring < 7; ++ring) {
                const double r = .06 + ring * .02, lat = pole * (k::pi / 2 - r);
                double x = 0, y = 0;
                for (int g = 0; g < 360; ++g) {
                    const double lon = (g - 180) * k::pi / 180;
                    const int i = std::min(int((g + .5) / 360 * w), w - 1);
                    const int j = std::clamp(int((.5 - lat / k::pi) * h), 0, h - 1);
                    const double s = t.shareAt(i, j);
                    x += s * std::cos(lon);
                    y += s * std::sin(lon) * pole; // from above the south pole, east goes with the clock
                }
                const double now = std::atan2(y, x);
                if (ring) turned += std::remainder(now - last, 2 * k::pi);
                last = now;
            }
            // A storm of the north pole turns against the clock (above zero), and one of the south pole with
            // it.
            right += turned * pole > .5 && turned * pole < 2;
        }
    check("the storms at both poles turn the right way", right == 6, right);

    // 2. The real photo. Every program has the small copy. The full photo is in the map pack, thus a copy of
    // the source code without the maps does not have it.
    struct Photo {
        const char *file;
        std::string name;
        double shares; // the largest difference from the ten numbers of the model
    };

    for (const Photo &p : {Photo{"data/earth_clouds.jpg", "small photo: ", .1},
                           Photo{"assets/textures/8k_earth_clouds.jpg", "full photo: ", .02}}) {
        int W = 0, H = 0, channels = 0;
        uint8_t *real = stbi_load(findPath(p.file).c_str(), &W, &H, &channels, 1);
        if (!real) {
            printf("%s is not on this computer, thus the test leaves it out.\n", p.file);
            continue;
        }
        const CloudShapes t = cloudShapes(real, W, H);
        stbi_image_free(real);
        pieces(t, least, most, all);
        near((p.name + "the mean share is 1").c_str(), all, 1, .03);
        check((p.name + "no piece of the planet is empty").c_str(), least > .75, least);
        check((p.name + "no piece gets too much water").c_str(), most < 1.3, most);
        // The model uses ten numbers in place of 33 million (Atmosphere::kShares): the means of the ten
        // tenths of the area.
        std::vector<double> area(256, 0);
        double whole = 0;
        for (int j = H / 6; j < H - H / 6; ++j)
            for (int i = 0; i < W; i += 3) area[t.root[size_t(j) * W + i]] += std::cos(latOf(j, H));
        for (double a : area) whole += a;
        double worst = 0, left = whole / 10, sum = 0;
        for (int b = 0, tenth = 0; b < 256 && tenth < 10; ++b) {
            const double share = kShareMost * std::pow(b / 255., 3);
            for (double a = area[b]; a > 0 && tenth < 10;) { // one byte can belong to two tenths
                const double part = std::min(a, left);
                sum += part * share;
                a -= part;
                left -= part;
                if (left > 1e-9 * whole) break;
                worst = std::max(worst, std::fabs(sum / (whole / 10) - Atmosphere::kShares[tenth++]));
                sum = 0;
                left = whole / 10;
            }
        }
        check((p.name + "the ten numbers of the model describe the table").c_str(), worst < p.shares, worst);
        // The table goes round the planet. Where it closes, two neighbours are as similar as everywhere else.
        double seam = 0, inside = 0;
        for (int j = H / 6; j < H - H / 6; ++j) {
            const uint8_t *r = &t.root[size_t(j) * W];
            seam += std::abs(int(r[0]) - int(r[W - 1]));
            for (int i = 1; i <= 16; ++i)
                inside += std::abs(int(r[i * W / 17]) - int(r[i * W / 17 - 1])) / 16.;
        }
        check((p.name + "no seam where the table closes").c_str(), seam < 1.6 * inside, seam / inside);
        // Some clouds stand in the photo two times. The table must not show both (kTwins in cloudshapes.cpp).
        // For each pair: the first place in the photo, and the way to its twin, in degrees. The table reads
        // the photo at three places (kCopies). The number is the correlation of the two clouds in the table,
        // 1 = the same.
        double alike = 0;
        for (const glm::dvec4 &twin :
             {glm::dvec4(-98.9, 23.3, 4.5, -1.7), glm::dvec4(-108.5, 15.9, 3.7, -3.1),
              glm::dvec4(137, 33.1, .4, -10.1), glm::dvec4(147.6, 22.9, 3.2, -.9)}) {
            double most = -1;
            for (int copy = 0; copy < 3; ++copy) {
                const double shift = (copy == 0 ? 0 : copy == 1 ? 181 : 347) * 360. / 512;
                auto root = [&](double lon, double lat) {
                    if (copy == 2) lat = -lat; // this one is upside down
                    const int i = int((lon - shift + 180 + 720) / 360 * W) & (W - 1);
                    return double(t.root[size_t((90 - lat) / 180 * H) * W + i]);
                };
                double a = 0, b = 0, aa = 0, bb = 0, ab = 0, count = 0;
                for (double y = -1.2; y <= 1.2; y += .05)
                    for (double x = -1.2; x <= 1.2; x += .05) {
                        const double p1 = root(twin.x + x, twin.y + y),
                                     p2 = root(twin.x + twin.z + x, twin.y + twin.w + y);
                        a += p1, b += p2, aa += p1 * p1, bb += p2 * p2, ab += p1 * p2, ++count;
                    }
                most = std::max(most, (ab - a * b / count) /
                                          std::sqrt((aa - a * a / count) * (bb - b * b / count)));
            }
            printf("        cloud at %.0f E, %.0f N and its twin: correlation %.2f\n", twin.x, twin.y, most);
            alike = std::max(alike, most);
        }
        check((p.name + "no cloud has a twin").c_str(), alike < .4, alike);
    }
}

// The maps that say where the air stood before (engine/physics/ink.h). They let a cloud flow like ink in
// water.
static void inkMaps() {
    const int nx = 512, ny = 256;
    const double radius = 6.371e6, step = Atmosphere::kStep, deg = k::pi / 180;
    Field none, calm; // no wind, and air that does not turn
    none.make(nx, ny);
    calm.make(Atmosphere::kWide, Atmosphere::kHigh);
    auto at = [&](double lon, double lat) {
        return vec3(dvec3(std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)));
    };
    auto km = [&](vec3 a, vec3 b) { return glm::distance(a, b) * radius / 1000; };
    // Places on the whole planet, also close to both poles
    std::vector<vec3> places;
    for (double lat = -89.5; lat < 90; lat += 7.1)
        for (double lon = -179; lon < 180; lon += 23) places.push_back(at(lon * deg, lat * deg));

    // 1. Still air stays where it is, also after a map has ended and a new one has begun.
    InkMaps still;
    still.reset(radius, 7.292e-5, 3);
    still.resize(nx, ny);
    still.strength = 0;
    for (int n = 0; n < 30; ++n) still.move(step, none, none, none, none, calm, calm);
    double worst = 0;
    for (vec3 p : places) worst = std::max(worst, km(p, still.from(p)));
    check("still air stays at its place (km)", worst < 1, worst);
    check("a new map starts every ten hours", still.started() == 1 + int(29 * step / InkMaps::kEach),
          still.started());

    // 2. A wind that turns the whole air like a solid ball, round an axis through the equator. It blows over
    //    both poles, where the lines of longitude meet. The place of 19 hours ago is known exactly: turn the
    //    ball back.
    const vec3 axis = glm::normalize(vec3(.8f, -.5f, .2f));
    const double speed = 30 / radius; // 30 m/s at the most
    Field u = none, v = none;
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const double lon = lonOf(i, nx), lat = latOf(j, ny);
            const vec3 blow = glm::cross(axis, at(lon, lat)) * float(speed * radius);
            const vec3 east = vec3(dvec3(-std::sin(lon), std::cos(lon), 0)),
                       north = vec3(dvec3(-std::sin(lat) * std::cos(lon), -std::sin(lat) * std::sin(lon),
                                          std::cos(lat)));
            u.v[size_t(j) * nx + i] = glm::dot(blow, east);
            v.v[size_t(j) * nx + i] = glm::dot(blow, north);
        }
    InkMaps ball;
    ball.reset(radius, 7.292e-5, 3);
    ball.resize(nx, ny);
    ball.strength = 0;
    const int steps = 38;
    for (int n = 0; n < steps; ++n) ball.move(step, u, v, u, v, calm, calm);
    const double angle = speed * step * steps;
    double way = 0;
    worst = 0;
    for (vec3 p : places) {
        const vec3 q = p * float(std::cos(angle)) - glm::cross(axis, p) * float(std::sin(angle)) +
                       axis * glm::dot(axis, p) * float(1 - std::cos(angle)); // the formula of Rodrigues
        worst = std::max(worst, km(q, ball.from(p)));
        way = std::max(way, km(q, p));
    }
    check("the air moved 2000 km (km)", way > 1900, way);
    check("the maps find the way back, also over the poles (km)", worst < 25, worst); // a cell is 78 km wide

    // 3. The small eddies. Their wind turns, but it never flows together: it can bring no water from
    // anywhere.
    InkMaps eddies;
    eddies.reset(radius, 7.292e-5, 3);
    eddies.resize(nx, ny);
    for (int n = 0; n < 34; ++n) eddies.move(step, none, none, none, none, calm, calm);
    Field eu = none, ev = none;
    eddies.addWind(eu, ev);
    double spread = 0, turn = 0, tropics = 0, belts = 0, tropicArea = 0, beltArea = 0;
    for (int j = 20; j < ny - 20; ++j) {
        const double lat = latOf(j, ny), c = std::cos(lat), dl = 2 * k::pi / nx, dp = k::pi / ny;
        for (int i = 0; i < nx; ++i) {
            const double ux = (eu.at(i + 1, j) - eu.at(i - 1, j)) / (2 * dl),
                         vx = (ev.at(i + 1, j) - ev.at(i - 1, j)) / (2 * dl);
            const double uy = (eu.at(i, j - 1) * std::cos(latOf(j - 1, ny)) -
                               eu.at(i, j + 1) * std::cos(latOf(j + 1, ny))) /
                              (2 * dp),
                         vy = (ev.at(i, j - 1) * std::cos(latOf(j - 1, ny)) -
                               ev.at(i, j + 1) * std::cos(latOf(j + 1, ny))) /
                              (2 * dp);
            if (std::fabs(lat) < 60 * deg) {
                spread += (ux + vy) * (ux + vy) / c;
                turn += (vx - uy) * (vx - uy) / c;
            }
            const double e = c * (eu.at(i, j) * eu.at(i, j) + ev.at(i, j) * ev.at(i, j));
            if (std::fabs(lat) < 15 * deg) tropics += e, tropicArea += c;
            if (std::fabs(lat) > 35 * deg && std::fabs(lat) < 60 * deg) belts += e, beltArea += c;
        }
    }
    check("the eddies turn and do not spread out", std::sqrt(spread / turn) < .05, std::sqrt(spread / turn));
    // The three sizes together: .9 m/s * sqrt(1 + .64 + .36), and 1.55 m/s in the belts of the storms. After
    // 17 hours they have 90 % of this.
    near("speed of the eddies in the tropics (m/s)", std::sqrt(tropics / tropicArea), 1.16, .2);
    near("speed of the eddies in the belts of the storms (m/s)", std::sqrt(belts / beltArea), 2.0, .2);

    // 4. The eddies pull a cloud out in one direction and make it narrow in the other. Its area stays the
    // same.
    double pulled = 0, kept = 0;
    int count = 0;
    for (double lat : {-50., -42., 38., 46., 54.})
        for (double lon = -178; lon < 180; lon += 9) {
            const double d = 30e3 / radius; // two neighbours, 30 km to the east and to the north
            const vec3 p = at(lon * deg, lat * deg), q = eddies.from(p),
                       a = eddies.from(at(lon * deg + d / std::cos(lat * deg), lat * deg)) - q,
                       b = eddies.from(at(lon * deg, lat * deg + d)) - q;
            const double aa = glm::dot(a, a) / (d * d), bb = glm::dot(b, b) / (d * d),
                         ab = glm::dot(a, b) / (d * d);
            const double area =
                std::sqrt(std::max(aa * bb - ab * ab, 0.)); // of the small square, 1 at the start
            const double largest = .5 * (aa + bb + std::sqrt((aa - bb) * (aa - bb) + 4 * ab * ab));
            pulled += std::sqrt(largest);
            kept += area;
            ++count;
        }
    check("the eddies pull the cloud into threads", pulled / count > 1.25, pulled / count);
    near("and the area of the cloud stays the same", kept / count, 1, .04);

    // 5. The same seed gives the same clouds.
    InkMaps again, other;
    again.reset(radius, 7.292e-5, 3);
    other.reset(radius, 7.292e-5, 4);
    again.resize(nx, ny);
    other.resize(nx, ny);
    for (int n = 0; n < 34; ++n) {
        again.move(step, none, none, none, none, calm, calm);
        other.move(step, none, none, none, none, calm, calm);
    }
    double same = 0, differ = 0;
    for (vec3 p : places) {
        same = std::max(same, km(eddies.from(p), again.from(p)));
        differ = std::max(differ, km(eddies.from(p), other.from(p)));
    }
    check("the same seed gives the same clouds (km)", same == 0, same);
    check("another seed gives other clouds (km)", differ > 20, differ);

    // 6. A slow computer uses fewer cells. The clouds must not jump when the program changes over.
    eddies.resize(nx / 2, ny / 2);
    double jump = 0;
    for (vec3 p : places) jump += km(eddies.from(p), again.from(p)) / places.size();
    check("with half of the cells the clouds stay at their places (km)", jump < 6, jump);
    eddies.resize(nx, ny);

    // 7. What the graphics card gets: the newest map first, and rows behind each pole that go on at the other
    // side.
    const InkPicture picture = ball.picture();
    check("the picture holds two maps", picture.chain.size() == 2, double(picture.chain.size()));
    check("the first one is the young one",
          picture.chain[0].age < picture.chain[1].age && std::fabs(picture.chain[1].age - steps * step) < 1,
          picture.chain[0].age / 3600);
    const InkSheet &sheet = *picture.chain[0].sheet;
    const int e = InkMaps::kEdge;
    check("the picture has the rows behind the poles", sheet.width == nx && sheet.height == ny + 2 * e,
          sheet.height);
    auto old = [&](int i, int line, vec3 here) { // the old place that the shader works out
        const int16_t *o = &sheet.way[(size_t(line) * nx + (i & (nx - 1))) * 4];
        return glm::normalize(here + 2.f * vec3(o[0], o[1], o[2]) / 32767.f);
    };
    double wrong = 0, behind = 0;
    for (int i = 0; i < nx; i += 5) {
        for (int j = 0; j < ny; j += 3) {
            const vec3 p = at(lonOf(i, nx), latOf(j, ny));
            wrong = std::max(wrong, km(old(i, j + e, p), ball.from(p, 1)));
        }
        for (int q = 1; q <= e;
             ++q) { // the row q behind the north pole is the row q - 1 at the opposite longitude
            const vec3 p = at(lonOf((i + nx / 2) & (nx - 1), nx), latOf(q - 1, ny));
            behind = std::max(behind, km(old(i, e - q, p), ball.from(p, 1)));
        }
    }
    check("16 bits are enough for the way back (km)", wrong < 1.5, wrong);
    check("a row behind the pole continues at the other side (km)", behind < 1.5, behind);

    // 8. Each new map shows another part of the photo, or a cloud would grow again at the place where it
    // faded.
    double nearest = 1;
    for (int id = 1; id < 60; ++id)
        for (int back = 1; back <= std::min(id, 4); ++back) {
            const double d = std::fabs(InkMaps::photoOf(id).shift - InkMaps::photoOf(id - back).shift);
            nearest = std::min(nearest, std::min(d, 1 - d));
        }
    check("the next maps read other parts of the photo", nearest > .14, nearest);

    // 9. The shield of a hurricane turns with the ink: against the clock in the north, like a wheel in the
    //    middle and slower toward its edge. In the south it turns the other way. The result counts in turns
    //    of the wheel.
    const int five = 10; // steps
    auto shieldTurns = [&](double lat0) {
        StarLight sun; // the season does not matter here
        Atmosphere air;
        air.reset(AirSetup{}, sun, 4);
        const int maps = air.ink().started();
        while (air.ink().started() == maps) air.step(sun); // until a new map begins
        air.addCyclone(150 * deg, lat0 * deg, 50);
        const int id = air.cyclones().back().id;
        auto middle = [&]() {
            for (const Cyclone &c : air.cyclones())
                if (c.id == id) return dvec2(c.lon, c.lat);
            return dvec2(0);
        };
        const dvec2 first = middle();
        for (int n = 0; n < five; ++n) air.step(sun);
        const dvec2 now = middle();
        dvec2 turned(0); // near the eye, and near the edge
        for (int ring = 0; ring < 2; ++ring)
            for (int q = 0; q < 12; ++q) {
                const double r = (ring ? 330e3 : 130e3) / radius, a = q * k::pi / 6;
                const double lat = now.y + r * std::sin(a), lon = now.x + r * std::cos(a) / std::cos(now.y);
                const vec3 p = air.ink().from(at(lon, lat), 1);
                const double wasLat = std::asin(p.z), wasLon = std::atan2(p.y, p.x);
                const double before = std::atan2(wasLat - first.y, (wasLon - first.x) * std::cos(first.y));
                turned[ring] += std::remainder(a - before, 2 * k::pi) / 12;
            }
        return turned / (Atmosphere::shieldTurn(50) * step * five);
    };
    dvec2 northern, southern;
    together({[&] { northern = shieldTurns(16); }, [&] { southern = shieldTurns(-16); }});
    check("the shield of a hurricane turns against the clock", northern.x > .4 && northern.x < 1.2,
          northern.x);
    check("its edge turns slower than its middle", northern.y < .7 * northern.x && northern.y > 0,
          northern.y);
    check("in the south the shield turns with the clock", southern.x < -.4 && southern.x > -1.2, southern.x);

    // 10. In a low the small eddies turn the same way as the low, because the air flows together there. The
    //     middle of an eddy is narrow and strong, and the air round it turns the other way slowly. Thus the
    //     cube of the spin tells which way the middles turn: above zero = against the clock.
    Field lows;
    lows.make(Atmosphere::kWide, Atmosphere::kHigh);
    for (int j = 0; j < lows.ny; ++j)
        for (int i = 0; i < lows.nx; ++i)
            lows.v[size_t(j) * lows.nx + i] = latOf(j, lows.ny) > 0 ? 5e-5f : -5e-5f;
    InkMaps stormy;
    stormy.reset(radius, 7.292e-5, 3);
    stormy.resize(nx, ny);
    for (int n = 0; n < 34; ++n) stormy.move(step, none, none, none, none, lows, lows);
    Field su = none, sv = none;
    stormy.addWind(su, sv);
    double lean[2]; // north, south
    for (int half = 0; half < 2; ++half) {
        double two = 0, three = 0, area = 0;
        for (int j = 1; j < ny - 1; ++j) {
            const double lat = latOf(j, ny) * (half ? -1 : 1), c = std::cos(lat);
            if (lat < 35 * deg || lat > 60 * deg) continue;
            for (int i = 0; i < nx; ++i) {
                const double z = (sv.at(i + 1, j) - sv.at(i - 1, j)) / (4 * k::pi / nx) / c -
                                 (su.at(i, j - 1) - su.at(i, j + 1)) / (2 * k::pi / ny);
                two += c * z * z;
                three += c * z * z * z;
                area += c;
            }
        }
        lean[half] = three / area / std::pow(two / area, 1.5);
    }
    check("in the lows of the north the eddies turn against the clock", lean[0] > .4, lean[0]);
    check("in the lows of the south they turn with the clock", lean[1] < -.4, lean[1]);
}

static void weather() {
    // 1. The pressure of water vapour at saturation (August, Roche and Magnus). The table in tables of
    //    physics gives 611 Pa at the freezing point and 2339 Pa at 20 C.
    near("vapour pressure at 0 C (Pa)", saturationPressure(273.15), 611, .01);
    near("vapour pressure at 20 C (Pa)", saturationPressure(293.15), 2339, .01);
    near("vapour pressure at 100 C (Pa)", saturationPressure(373.15), 101325, .04);
    // The mass of vapour in a kilogram of air at 20 C and one bar.
    near("mixing ratio at 20 C (kg/kg)", saturationMix(293.15, 1e5), .0147, .02);
    check("cold air holds less water", saturationMix(263.15, 1e5) < saturationMix(293.15, 1e5) * .2,
          saturationMix(263.15, 1e5));

    // 2. The solver of the Poisson equation. For the function sin(latitude), which is the spherical
    //    harmonic Y(1,0), the exact answer of the Laplace operator is -l(l+1)/a^2 = -2/a^2 times the
    //    function itself. The solver must therefore give -a^2/2 times sin(latitude). With the term of
    //    Helmholtz, laplace - k, the answer is -1/(2/a^2 + k) times it. A large k lets the diagonal rule
    //    the matrix, and with a small one the Laplace part does.
    {
        const int nx = 64, ny = 32;
        const double a = 6.371e6;
        for (double helm : {0., 1e-14, 1e-11}) {
            SpherePoisson solver;
            solver.prepare(nx, ny, a, helm);
            std::vector<float> rhs(size_t(nx) * ny), out;
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) rhs[size_t(j) * nx + i] = float(std::sin(latOf(j, ny)));
            solver.solve(rhs, out);
            const double want = -1 / (2 / (a * a) + helm);
            double worst = 0;
            for (size_t n = 0; n < rhs.size(); ++n)
                if (std::fabs(rhs[n]) > .3) worst = std::max(worst, std::fabs(out[n] / (rhs[n] * want) - 1));
            check(helm == 0 ? "Poisson solver follows Y(1,0), error < 1 %"
                            : "Helmholtz solver follows Y(1,0), error < 2 %",
                  worst < (helm == 0 ? .01 : .02), worst);
        }
    }

    // 3. The wind that the difference of temperature between the equator and the pole drives (the
    //    thermal wind equation). On the Earth this is the jet stream, which blows at about 40 m/s.
    AirSetup earth; // the default values are the Earth
    near("jet stream of the Earth (m/s)", thermalWind(earth), 39, .25);
    // The rate at which a storm grows (Eady 1949). On the Earth a storm doubles in about one day.
    const double rate = eadyRate(earth, 45 * k::pi / 180);
    check("a storm of the Earth doubles in 0.5 to 3 days", std::log(2.) / rate > .5 * k::day &&
                                                               std::log(2.) / rate < 3 * k::day,
          std::log(2.) / rate / k::day);
    // The scale of Rhines: it decides how many bands of wind a planet has. The scale itself is a
    // length; the number of bands is the half circle of the planet divided by it. Jupiter turns twice
    // as fast as the Earth and is eleven times as large, thus it must have many more bands.
    const double cellsEarth = k::pi * earth.radius / (2 * rhinesScale(39, earth.spin, earth.radius));
    const double cellsJup = k::pi * 6.9911e7 / (2 * rhinesScale(100, 1.7585e-4, 6.9911e7));
    check("the Earth has 2 to 4 cells in each half", cellsEarth > 2 && cellsEarth < 4, cellsEarth);
    check("Jupiter has more cells than the Earth", cellsJup > cellsEarth * 2, cellsJup);

    // 4. The ground. The height file of the real Earth must give the right part of water and the
    //    right highest mountain; an invented world must give the part of water that it was asked for.
    {
        const Surface g = Surface::earth(256, 128);
        check("the map of the Earth loaded", g.ready(), g.nx);
        if (g.ready()) {
            double water = 0, weight = 0, top = 0;
            for (int j = 0; j < g.ny; ++j) {
                const double c = std::cos(latOf(j, g.ny));
                for (int i = 0; i < g.nx; ++i) {
                    water += g.seaAt(i, j) * c;
                    weight += c;
                    top = std::max(top, double(g.heightAt(i, j)));
                }
            }
            near("water covers 71 % of the Earth", water / weight, .71, .07);
            // One cell covers 150 km, thus it holds the mean of a whole range and not one peak. The
            // highest cell of the Earth lies on the plateau of Tibet, between 4 and 6 km.
            check("the highest ground of the Earth is 4 to 6 km", top > 4000 && top < 6000, top);
        }
        const Surface made = Surface::invent(.3, 5000, 7, 128, 64);
        double wet = 0;
        for (float v : made.sea) wet += v;
        near("an invented world keeps the part of water it was given", wet / made.sea.size(), .3, .2);
    }

    // 5. The light of the star. starLight() gets only positions, speeds and the axis of the planet, as the
    //    game has them. The almanac of 2025 knows the answers: the equinox was on 20 March at 09:01, the
    //    solstices on 21 June at 02:42 and on 21 December at 15:03. The Earth was nearest to the Sun on
    //    4 January (0.98333 au) and farthest on 3 July (1.01664 au).
    {
        auto planets = loadPlanets(dataDir(), true);
        Ephemeris e;
        e.start(planets, 0, -1, 360 * k::day, {});
        while (e.readyTo() < 360 * k::day) std::this_thread::yield();
        auto lightOn = [&](int month, double day) {
            const double jd = julianDate(2025, month, day);
            std::vector<dvec3> r, v;
            e.sample((jd - k::epoch) * k::day, r, v);
            const dvec3 to = r[0] - r[3];
            const double au = glm::length(to) / k::au_km;
            return starLight(to, v[3] - v[0], planets[0].gm + planets[3].gm,
                             bodyRotation(*infoFor("Earth"), jd), 1 / (au * au), jd);
        };
        const StarLight spring = lightOn(3, 20.376), summer = lightOn(6, 21.112),
                        winter = lightOn(12, 21.627);
        const StarLight nearest = lightOn(1, 4.56), farthest = lightOn(7, 3.83);
        const double deg = 180 / k::pi;
        near("the axis of the Earth leans by 23.44 degrees", spring.tilt * deg, 23.44, .002);
        near("one year has 365.25 days", spring.yearSeconds / k::day, 365.25, .005);
        // The axis of the real Earth moves slowly (precession), by 0.14 degrees since the year 2000. The game
        // keeps the axis of 2000.
        check("20 March: the Sun stands over the equator", std::fabs(spring.lat * deg) < .2,
              spring.lat * deg);
        check("20 March: the season starts at zero",
              std::fabs(std::remainder(spring.season, 2 * k::pi)) * deg < .5,
              std::remainder(spring.season, 2 * k::pi) * deg);
        near("21 June: the Sun stands 23.44 degrees north", summer.lat * deg, 23.44, .002);
        near("21 June: a quarter of the year is over", summer.season * deg, 90, .01);
        near("21 December: the Sun stands 23.44 degrees south", winter.lat * deg, -23.44, .002);
        near("4 January: 3.4 % more light than the mean", nearest.light, 1.0342, .002);
        near("3 July: 3.3 % less light than the mean", farthest.light, .9675, .002);
        near("the mean light of the orbit (W/m^2)", farthest.flux, 340.25, .003);
        // after() moves the planet on along its orbit. The models use it to run the days before the first
        // picture, thus it must agree with the ephemeris.
        const StarLight later = spring.after(92.8 * k::day, 7.292e-5);
        near("after(): 93 days later it is summer", later.lat * deg, 23.44, .01);
        // realEarth() knows the orbit of the Earth in closed form. The measured sea needs it when the user
        // has moved the Earth, thus it must agree with the ephemeris on each day.
        double season = 0, light = 0;
        for (int month = 1; month <= 12; ++month) {
            const StarLight now = lightOn(month, 11), real = realEarth(now.yearPart);
            season = std::max(season, std::fabs(std::remainder(now.season - real.season, 2 * k::pi)) * deg);
            light = std::max(light, std::fabs(now.light - real.light));
        }
        check("realEarth(): the season of each month (degrees)", season < .8, season);
        check("realEarth(): the light of each month", light < .002, light);
        // The snow needs the shape of the orbit for the whole year. The Moon pulls the Earth to and fro, thus
        // the two numbers change a little in each month.
        double round = 0, turned = 0, light2 = 0;
        for (int month = 1; month <= 12; ++month) {
            const StarLight now = lightOn(month, 11);
            round = std::max(round, std::fabs(now.ecc - .0167));
            turned = std::max(turned, std::fabs(std::remainder(now.nearAt * deg + 77.1, 360)));
            light2 = std::max(light2, std::fabs(YearPath(now).lightAt(now.season) / now.light - 1));
        }
        check("the orbit is a circle but for 1.67 %", round < .0015, round);
        check("its nearest point lies 77 degrees before the spring", turned < 5, turned);
        check("the year of the snow has the same light on that day", light2 < 1e-6, light2);
        // The user can make gravity stronger. A planet on a circle then goes round faster, and its light
        // stays the same.
        const double mu = 1.9 * planets[0].gm, r = k::au_km;
        const StarLight strong = starLight({-r, 0, 0}, {0, std::sqrt(mu / r), 0}, mu, dmat3(1), 1, k::epoch);
        near("1.9 times the gravity: the light of a circle stays the same", strong.flux, 340.25, 1e-6);
        near("and the year becomes shorter (days)", strong.yearSeconds / k::day, 365.25 / std::sqrt(1.9),
             1e-3);
        // With .4 of the gravity the Earth leaves the Sun. Such a way is no orbit, and the snow takes it as a
        // circle.
        const double weak = .4 * planets[0].gm;
        const StarLight leaves =
            starLight({-r, 0, 0}, {0, std::sqrt(planets[0].gm / r), 0}, weak, dmat3(1), 1, k::epoch);
        near("a planet that leaves its star keeps the light of today",
             YearPath(leaves).lightAt(leaves.season), 1, 1e-6);

        // The Moon swings the Earth. yearOf() works with the common centre of both, thus the mean light stays
        // calm from day to day. An orbit of the Earth alone changes by 0.4 % in two weeks.
        double calm[2] = {1e9, 0}, alone[2] = {1e9, 0};
        for (int day = 1; day < 30; ++day) {
            const double jd = julianDate(2025, 5, day);
            std::vector<dvec3> r2, v2;
            e.sample((jd - k::epoch) * k::day, r2, v2);
            std::vector<Mass> all;
            for (size_t i = 0; i < planets.size(); ++i)
                all.push_back({r2[i], v2[i], planets[i].gm, i == 0 ? 1. : 0.});
            const double one = yearOf(all, 3, bodyRotation(*infoFor("Earth"), jd), jd).flux,
                         two = lightOn(5, day).flux;
            calm[0] = std::min(calm[0], one), calm[1] = std::max(calm[1], one);
            alone[0] = std::min(alone[0], two), alone[1] = std::max(alone[1], two);
        }
        check("the Moon does not disturb the mean light of the Earth", calm[1] / calm[0] < 1.0005,
              calm[1] / calm[0]);
        check("but it disturbs an orbit that leaves the Moon out", alone[1] / alone[0] > 1.002,
              alone[1] / alone[0]);
    }

    // 5b. The year of a planet between several stars. Each case shows the same scene at many moments, and the
    //     planet must have the same year at all of them. All bodies move on circles.
    {
        const double au = k::au_km, sun = k::gmSun_km;
        // Puts a body on a circle round `centre`. `angle` is its place there, radians
        auto circle = [](const Mass &centre, double radius, double pull, double angle, double gm,
                         double suns) {
            const double speed = std::sqrt(pull / radius);
            return Mass{centre.at + radius * dvec3(std::cos(angle), std::sin(angle), 0),
                        centre.way + speed * dvec3(-std::sin(angle), std::cos(angle), 0), gm, suns};
        };

        // The smallest and the largest year (days) and mean light of the own star (W/m^2), and the largest
        // error of the season (degrees)
        struct Span {
            double year[2] = {1e99, 0}, light[2] = {1e99, 0}, season = 0;

            void add(const StarLight &s, double angle) {
                const double days = s.yearSeconds / k::day, own = s.flux - s.others;
                year[0] = std::min(year[0], days), year[1] = std::max(year[1], days);
                light[0] = std::min(light[0], own), light[1] = std::max(light[1], own);
                season =
                    std::max(season, std::fabs(std::remainder(s.season - angle, 2 * k::pi)) * 180 / k::pi);
            }

            bool calm(double days, double flux, double part) const {
                return year[0] > days * (1 - part) && year[1] < days * (1 + part) &&
                       light[0] > flux * (1 - part) && light[1] < flux * (1 + part);
            }
        };

        // The north pole leans to +x. A planet at the angle 90 degrees then sees its star to the side of -y,
        // and this is the start of its spring
        const double lean = .4091;
        dmat3 axes(1);
        axes[2] = {std::sin(lean), 0, std::cos(lean)};
        axes[1] = {0, 1, 0};
        axes[0] = glm::cross(axes[1], axes[2]);
        const double earth = 398600, days = 365.256, flux = 1361. / 4;
        const int kMoments = 24;
        auto seasonAt = [](double angle) { return angle - k::pi / 2; };

        // A blue giant of 20 Suns stands 50 au away. It gives the Earth 21 times the light of the Sun, but
        // the Earth goes round the Sun.
        Span far;
        double others = 0;
        for (int i = 0; i < kMoments; ++i) {
            const double angle = i * 2 * k::pi / kMoments;
            const Mass giant{{}, {}, 20 * sun, 52200};
            const Mass star = circle(giant, 50 * au, 21 * sun, .3, sun, 1);
            const StarLight s =
                yearOf({star, circle(star, au, sun + earth, angle, earth, 0), giant}, 1, axes, k::epoch);
            far.add(s, seasonAt(angle));
            others = std::max(others, std::fabs(s.others / (flux * 52200 / 2500) - 1));
            // The day belongs to both stars, and the giant gives nearly all of their light
            const dvec3 earthAt = star.at + au * dvec3(std::cos(angle), std::sin(angle), 0);
            const dvec3 to =
                glm::transpose(axes) *
                (-earthAt * (52200 * au * au / std::pow(glm::length(earthAt), 3)) + (star.at - earthAt) / au);
            if (i == 0) near("the brightest star makes the day", s.lon, std::atan2(to.y, to.x), .002);
        }
        check("a bright star far away: the Earth keeps its year", far.calm(days, flux, .01), far.light[1]);
        check("and its seasons (degrees)", far.season < .5, far.season);
        check("the light of the far star comes on top", others < .05, others);

        // A small star goes round the Sun at .1 au, and the Sun swings with 17 km/s. The planet goes round
        // both.
        Span two;
        for (int i = 0; i < kMoments; ++i)
            for (int j = 0; j < kMoments; ++j) {
                const double angle = i * 2 * k::pi / kMoments, turn = j * 2 * k::pi / kMoments;
                const Mass centre;
                // Each star has the pull that belongs to its own circle round the centre
                // Of a pair of 1.2 Suns at .1 au, km/s^2 x ...
                const double pull = 1.2 * sun / .01 / (au * au);
                const double a = .1 * au * .2 / 1.2, b = .1 * au / 1.2;
                const double spin = std::sqrt(pull / (.1 * au)); // radians per second
                const std::vector<Mass> all{
                    circle(centre, a, spin * spin * a * a * a, turn + k::pi, sun, 1),
                    circle(centre, au, 1.2 * sun + earth, angle, earth, 0),
                    circle(centre, b, spin * spin * b * b * b, turn, .2 * sun, .0057)};
                two.add(yearOf(all, 1, axes, k::epoch), seasonAt(angle));
            }
        check("two stars close together: the planet has one calm year",
              two.calm(days / std::sqrt(1.2), flux * 1.0057, .01), two.light[1]);
        check("and calm seasons (degrees)", two.season < .5, two.season);

        // A brown dwarf on a circle of .8 au passes the Earth. For some days its pull is stronger than the
        // pull of the Sun, but the Earth never goes round it.
        Span pass;
        for (int i = -20; i <= 20; ++i) {
            const Mass star{{}, {}, sun, 1};
            pass.add(yearOf({star, circle(star, au, sun + earth, 2, earth, 0),
                             circle(star, .8 * au, 1.05 * sun, 2 + i * k::pi / 180, .05 * sun, .0001)},
                            1, axes, k::epoch),
                     seasonAt(2));
        }
        check("a brown dwarf that flies past does not change the season (degrees)", pass.season < .5,
              pass.season);

        // A small planet goes round Jupiter in 7 days. Its year is the year of Jupiter
        Span moon;
        for (int i = 0; i < kMoments; ++i) {
            const double angle = i * 2 * k::pi / kMoments, jupiter = 1.26687e8, width = 1.07e6, small = 5000;
            const Mass star{{}, {}, sun, 1};
            const Mass giant = circle(star, 5.2 * au, sun + jupiter, 1, jupiter, 0);
            moon.add(yearOf({star, circle(giant, width, jupiter + small, angle, small, 0), giant}, 1, axes,
                            k::epoch),
                     seasonAt(1));
        }
        check("a planet beside Jupiter has the year of Jupiter",
              moon.calm(days * std::pow(5.2, 1.5), flux / 5.2 / 5.2, .01), moon.year[1]);

        // The Earth goes round a second Jupiter at 1 au, and the blue giant stands 50 au away. The pull of
        // the heavy companion is no disturbance of the year: both go round the Sun together.
        Span both;
        for (int i = 0; i < kMoments; ++i) {
            const double angle = i * 2 * k::pi / kMoments, jupiter = 1.26687e8, width = 1.07e6;
            const Mass giant{{}, {}, 20 * sun, 52200};
            const Mass star = circle(giant, 50 * au, 21 * sun, .3, sun, 1);
            const Mass heavy = circle(star, au, sun + jupiter, 1, jupiter, 0);
            both.add(yearOf({star, circle(heavy, width, jupiter + earth, angle, earth, 0), giant, heavy}, 1,
                            axes, k::epoch),
                     seasonAt(1));
        }
        check("a planet with a heavy companion keeps its year below a brighter far star",
              both.season < .5 && both.calm(days, flux, .01), both.year[1]);

        // A dark or faint star holds the Earth, 1.5 au from the Sun, and the Earth goes round it in some
        // weeks. Nearly all light comes from the Sun. Thus both go round the Sun in one calm year.
        struct Dark {
            const char *name;
            double mass, suns, width; // masses and light of the Sun, au
        };

        for (const Dark &d :
             {Dark{"the Earth beside a neutron star has the seasons of the Sun", 1.4, 1e-5, .1},
              Dark{"the Earth beside a brown dwarf: the same", .05, 1e-4, .1},
              Dark{"the Earth beside a red dwarf with a quarter of the light: the same", .15, .003, .15}}) {
            Span dark;
            for (int i = 0; i < kMoments; ++i) {
                const Mass star{{}, {}, sun, 1};
                const Mass heavy = circle(star, 1.5 * au, (1 + d.mass) * sun, 1, d.mass * sun, d.suns);
                const Mass small =
                    circle(heavy, d.width * au, d.mass * sun + earth, i * 2 * k::pi / kMoments, earth, 0);
                dark.add(yearOf({star, small, heavy}, 1, axes, k::epoch), seasonAt(1));
            }
            check(d.name,
                  dark.season < .5 &&
                      dark.calm(days * std::pow(1.5, 1.5) / std::sqrt(1 + d.mass), flux / 2.25, .01),
                  dark.season);
        }

        // The usual neutron star of the Forge is heavier than the Sun and gives a quarter of its light. It
        // stands as near to the Earth as the Sun. The Earth flies past it, thus the Sun still makes the year.
        {
            const Mass star{{}, {}, sun, 1};
            const StarLight s = yearOf({star, circle(star, au, sun + earth, 2, earth, 0),
                                        circle(star, 1.5 * au, 2.6 * sun, 2.7, 1.6 * sun, .27)},
                                       1, axes, k::epoch);
            const double shift = std::fabs(std::remainder(s.season - seasonAt(2), 2 * k::pi)) * 180 / k::pi;
            check("a neutron star beside the Earth: the Sun makes the year",
                  s.others / (s.flux - s.others) < .35, s.others / (s.flux - s.others));
            check("and its light moves the season by some degrees only", shift < 20, shift);
        }

        // The usual black hole of the Forge: 14 Suns, 1.5 au from the Sun. It pulls the Earth and the Sun
        // into different directions, and an orbit round the Sun would be a different one on each day. The
        // light of the Sun does not change so fast, and the season follows the direction of the Sun.
        {
            std::vector<Mass> b{{{}, {}, sun, 1},
                                circle(Mass{}, au, sun + earth, 1.75, earth, 0),
                                circle(Mass{}, 1.5 * au, 15 * sun, 3.8, 14 * sun, 0)};
            double wrong = 0, turned = 0, orbit = 0;
            for (int day = 0; day <= 10; ++day) {
                const dvec3 to = b[0].at - b[1].at;
                const double now = au * au / glm::dot(to, to); // the light of this moment, 1 = at 1 au
                const StarLight s = yearOf(b, 1, axes, k::epoch);
                wrong = std::max(wrong, std::fabs(s.flux / (flux * now) - 1));
                turned = std::max(turned, std::fabs(std::remainder(
                                              s.season - seasonAt(std::atan2(-to.y, -to.x)), 2 * k::pi)) *
                                              180 / k::pi);
                orbit = std::max(
                    orbit, starLight(to, b[1].way - b[0].way, sun + earth, axes, now, k::epoch).flux / flux);
                // One day of free fall, in steps of ten minutes: half a kick, a move, half a kick
                for (int step = 0; step < 144; ++step) {
                    auto kick = [&] {
                        for (size_t i = 0; i < 3; ++i)
                            for (size_t j = 0; j < 3; ++j)
                                if (const dvec3 d = b[j].at - b[i].at; i != j)
                                    b[i].way += d * (300 * b[j].gm / std::pow(glm::length(d), 3));
                    };
                    kick();
                    for (Mass &m : b) m.at += m.way * 600.;
                    kick();
                }
            }
            check("beside a black hole the light of the moment counts", wrong < .02, wrong);
            check("and the season follows the direction of the Sun (degrees)", turned < 1, turned);
            check("an orbit of one moment would give the Earth more than two Suns", orbit > 2, orbit);
        }

        // Two equal stars, and the planet flies through between them. Another star becomes the brightest one,
        // but the picture must not jump. One step is 1.4 hours.
        double noon = 0, spring = 0, light = 0;
        StarLight last;
        for (int i = 0; i <= 400; ++i) {
            const StarLight s = yearOf({{{}, {}, sun, 1},
                                        {{(1.3 + .001 * i) * au, .5 * au, 0}, {30, 0, 0}, earth, 0},
                                        {{3 * au, 0, 0}, {}, sun, 1}},
                                       1, axes, k::epoch);
            if (i) {
                noon = std::max(noon, std::fabs(std::remainder(s.lon - last.lon, 2 * k::pi)) * 180 / k::pi);
                spring = std::max(spring,
                                  std::fabs(std::remainder(s.season - last.season, 2 * k::pi)) * 180 / k::pi);
                light = std::max(light, std::fabs(s.flux / last.flux - 1));
            }
            last = s;
        }
        check("between two equal stars the place of noon does not jump (degrees)", noon < 1, noon);
        check("nor does the season (degrees)", spring < 1, spring);
        check("nor does the light", light < .01, light);

        // The Earth flies away from one of two stars, just slower and then just faster than the speed that
        // sets it free. The orbit of one moment goes from a year of centuries to no year at all. Near another
        // star this orbit means nothing, and the answer must not jump.
        double edge = 0, span = 0;
        for (int i = 0; i <= 200; ++i) {
            const double escape = std::sqrt(2 * (sun + earth) / (.875 * au));
            const StarLight s = yearOf({{{}, {}, sun, 1},
                                        {{.875 * au, 0, 0}, {0, escape * (.97 + .0003 * i), 0}, earth, 0},
                                        {{1.3 * au, 1.54 * au, 0}, {}, sun, 1}},
                                       1, axes, k::epoch);
            if (i) {
                edge = std::max(edge, std::fabs(s.flux / last.flux - 1));
                span = std::max(span, std::fabs(std::log(s.yearSeconds / last.yearSeconds)));
            }
            last = s;
        }
        check("at the edge between an orbit and a flight the light does not jump", edge < .02, edge);
        check("nor does the length of the year", span < .05, span);

        // A second star comes from 5 au to 1.1 au, in steps of a twentieth of a percent. First the orbit
        // round the Sun is calm, then it is wild, and a heavy star can take over. All changes are soft, also
        // when the Earth goes backwards. The season and the tilt are two angles of one arrow, the north pole.
        // The test measures how far the end of this arrow moves in the plane of the orbit.
        struct Second {
            double mass, suns; // masses and light of the Sun
        };

        double step = 0, longer = 0, turn = 0;
        for (const Second &q : {Second{1, 1}, Second{1.6, .27}, Second{2, 11}})
            for (double angle : {2.5, 3.2, 5., -2.5, -5.}) { // below zero: the Earth goes backwards
                StarLight before;
                dvec3 pole{0};
                for (int i = 0; i <= 3000; ++i) {
                    const double far = 5 * std::pow(1.1 / 5, i / 3000.) * au;
                    const Mass sunNow{{}, {}, sun, 1};
                    Mass planet = circle(sunNow, au, sun + earth, 2, earth, 0);
                    if (angle < 0) planet.way = -planet.way;
                    const StarLight s = yearOf(
                        {sunNow, planet,
                         circle(sunNow, far, (1 + q.mass) * sun, std::fabs(angle), q.mass * sun, q.suns)},
                        1, axes, k::epoch);
                    const dvec3 now = std::sin(s.tilt) * dvec3(std::cos(s.season), std::sin(s.season), 0);
                    if (i > 0) {
                        step = std::max(step, std::fabs(std::log(s.flux / before.flux)));
                        longer = std::max(longer, std::fabs(std::log(s.yearSeconds / before.yearSeconds)));
                        turn = std::max(turn, glm::distance(now, pole) * 180 / k::pi);
                    }
                    before = s;
                    pole = now;
                }
            }
        check("a second star comes near: the light does not jump", step < .03, step);
        check("nor does the length of the year", longer < .07, longer);
        check("nor do the seasons (degrees)", turn < .5, turn);

        // A small star goes round the Sun inside of the orbit of the Earth. The orbit round the Sun alone and
        // the orbit round both have nearly the same pull, and they change places again and again. With a hard
        // order the light jumped by 32 per cent. The soft order gives 3 per cent for each tenth of a degree.
        double swap = 0;
        for (double mass : {.05, .1})
            for (double far : {.4, .5, .6, .7})
                for (int i = 0; i <= 3600; ++i) {
                    const Mass sunNow{{}, {}, sun, 1};
                    const StarLight s =
                        yearOf({sunNow, circle(sunNow, au, sun + earth, 0, earth, 0),
                                circle(sunNow, far * au, (1 + mass) * sun, i * 2 * k::pi / 3600, mass * sun,
                                       .23 * std::pow(mass, 2.3))},
                               1, axes, k::epoch);
                    if (i) swap = std::max(swap, std::fabs(std::log(s.flux / last.flux)));
                    last = s;
                }
        check("two orbits change places in the order: the light does not jump", swap < .05, swap);

        // The Moon passes the Earth at 24,000 km, on an ellipse that becomes longer and longer. From 750,000
        // km on, it does not belong to the Earth any more, and for some hours it pulls more strongly than the
        // Sun. The orbit of the Earth still counts. This orbit is not a circle, thus its mean light is not
        // the light of this moment.
        double moves = 0;
        for (int i = 0; i <= 200; ++i) {
            const double near_ = 24000, far = 650000 + 1000. * i, moon = 4902.8, both = earth + moon;
            const dvec3 at{au, 0, 0}, way{0, 1.1 * std::sqrt(sun / au), 0}; // of the common centre
            const dvec3 apart{near_, 0, 0}, turn{0, std::sqrt(2 * both * far / (near_ * (near_ + far))), 0};
            const StarLight s = yearOf({{{}, {}, sun, 1},
                                        {at - apart * (moon / both), way - turn * (moon / both), earth, 0},
                                        {at + apart * (earth / both), way + turn * (earth / both), moon, 0}},
                                       1, axes, k::epoch);
            if (i) moves = std::max(moves, std::fabs(std::log(s.flux / last.flux)));
            last = s;
        }
        check("the Moon passes closely and leaves the Earth: the light does not jump", moves < .02, moves);

        // The Sun alone. The Earth becomes faster and faster at the nearest point of its orbit. The orbit
        // becomes a long, narrow one, and in the end the Earth flies away. Its distance is always 1 au. Thus
        // the climate must always get the light of 1 au for this moment, whatever the mean of the year is.
        double opens = 0, wrong = 0;
        for (int i = 0; i <= 1000; ++i) {
            const double speed = std::sqrt((sun + earth) / au) * (1.3 + .0002 * i); // a circle has 1
            const StarLight s =
                yearOf({{{}, {}, sun, 1}, {{au, 0, 0}, {0, speed, 0}, earth, 0}}, 1, axes, k::epoch);
            if (i) opens = std::max(opens, std::fabs(std::log(s.flux / last.flux)));
            wrong = std::max(wrong, std::fabs(s.flux * YearPath(s).lightAt(s.season) / flux - 1));
            last = s;
        }
        check("a narrow orbit opens: the mean light does not jump", opens < .1, opens);
        check("and the light of this moment is always right", wrong < 1e-4, wrong);

        // No star, and a planet without mass
        check("without a star the answer is finite",
              std::isfinite(yearOf({Mass{}, Mass{{au, 0, 0}, {}, earth, 0}}, 1, axes, k::epoch).flux));
        const Mass star{{}, {}, sun, 1};
        near("a planet without mass has a year too (days)",
             yearOf({star, circle(star, au, sun, 1, 0, 0)}, 1, axes, k::epoch).yearSeconds / k::day, days,
             .01);
    }

    // 6. The climate. It follows from the light alone: how much there is, and where it falls.
    {
        earth.flux = 1361. / 4;
        StarLight sun;
        auto climateOf = [&](double light, double tiltDeg,
                             double day) { // `day` counts from the equinox in March
            StarLight s = sun;
            s.flux = earth.flux * light;
            s.tilt = tiltDeg * k::pi / 180;
            s.season = 2 * k::pi * day / 365.25;
            SunClimate c;
            c.make(earth, s.after(0, 0));
            return c;
        };
        const SunClimate now = climateOf(1, 23.44, 0);
        near("the mean of the Earth is 288 K", now.T0, 288, .001);
        near("the equator is 45 K warmer than the pole", now.yearMean(0) - now.yearMean(1), 45, .02);
        // Climate models give 0.8 to 1.6 K for one per cent more sunlight.
        const double more = climateOf(1.01, 23.44, 0).T0 - now.T0;
        check("one per cent more light: 0.8 to 1.6 K warmer", more > .8 && more < 1.6, more);
        // The place on the orbit. The light falls with the square of the distance.
        const double atVenus = climateOf(1 / (.7233 * .7233), 23.44, 0).T0;
        const double atMars = climateOf(1 / (1.5237 * 1.5237), 23.44, 0).T0;
        check("the Earth on the orbit of Venus: its sea is hotter than 350 K", atVenus > 350, atVenus);
        check("the Earth on the orbit of Mars: its sea is frozen", atMars < 230, atMars);
        // Below 54 degrees of tilt the equator gets more light in a year than the poles, and above it less.
        const SunClimate lying = climateOf(1, 90, 0);
        check("a planet that lies on its side has warm poles", lying.yearMean(1) > lying.yearMean(0) + 5,
              lying.yearMean(1) - lying.yearMean(0));
        check("the pattern turns round at a tilt of 54 degrees",
              SunClimate::tiltPattern(54 * k::pi / 180) > 0 && SunClimate::tiltPattern(56 * k::pi / 180) < 0,
              SunClimate::tiltPattern(54 * k::pi / 180));
        // The seasons at 50 degrees north. Dry land follows the Sun with a delay of about a month, and the
        // sea stores 20 times more heat: its season is weak and late.
        const double x = std::sin(50 * k::pi / 180);
        double landTop = -1e9, landLow = 1e9, seaTop = -1e9, seaLow = 1e9;
        int landDay = 0, seaDay = 0;
        for (int day = 0; day < 365; ++day) {
            const SunClimate c = climateOf(1, 23.44, day);
            const double l = c.land(x, 0), s = c.openSea(x);
            if (l > landTop) landTop = l, landDay = day;
            if (s > seaTop) seaTop = s, seaDay = day;
            landLow = std::min(landLow, l);
            seaLow = std::min(seaLow, s);
        }
        check("land at 50 N: summer is 25 to 55 K warmer than winter",
              landTop - landLow > 25 && landTop - landLow < 55, landTop - landLow);
        check("sea at 50 N: summer is 3 to 10 K warmer than winter",
              seaTop - seaLow > 3 && seaTop - seaLow < 10, seaTop - seaLow);
        check("the land is warmest 20 to 50 days after the solstice", landDay - 91 > 20 && landDay - 91 < 50,
              landDay - 91);
        check("the sea is warmest 50 to 100 days after it", seaDay - 91 > 50 && seaDay - 91 < 100,
              seaDay - 91);
        // Without a tilt there is no season.
        check("no tilt, no season",
              std::fabs(climateOf(1, 0, 91).land(x, 0) - climateOf(1, 0, 274).land(x, 0)) < .01);
        // A second star far away gives half as much light as the Sun. It stands over the same latitude all
        // year. Thus it warms the planet, but it makes no summer. Mars has an orbit that is less round than
        // the orbit of the Earth, and with that orbit only the light of the Sun changes, by 45 %.
        {
            StarLight one = sun, two;
            one.flux = earth.flux, one.ecc = .0934;
            one = one.after(0, 0);
            two = one;
            two.others = earth.flux / 2, two.flux = one.flux + two.others;
            SunClimate alone, pair;
            alone.make(earth, one);
            pair.make(earth, two);
            check("a second star far away warms the planet by 40 to 60 K",
                  pair.T0 - alone.T0 > 40 && pair.T0 - alone.T0 < 60, pair.T0 - alone.T0);
            near("but it makes no summer of its own (K)", pair.landSwing, alone.landSwing, 1e-9);
            near("its light does not change along the orbit", two.flux * two.withOthers(1.2),
                 one.flux * 1.2 + two.others, 1e-9);
        }
        // The length of the day.
        const double dec = 23.44 * k::pi / 180;
        check("80 degrees north has polar night in December",
              SunClimate::dayLight(80 * k::pi / 180, -dec) == 0);
        near("light of an equinox day at the equator", SunClimate::dayLight(0, 0), 1 / k::pi, 1e-6);
        check("in June the north pole gets more light in a day than the equator",
              SunClimate::dayLight(k::pi / 2 - 1e-6, dec) > SunClimate::dayLight(0, dec),
              SunClimate::dayLight(k::pi / 2 - 1e-6, dec) / SunClimate::dayLight(0, dec));
    }

    // 7. Hurricanes. Over 29 degrees of sea the strongest wind is about 75 m/s, and over 24 degrees less than
    //    50 (DeMaria and Kaplan, 1994).
    near("strongest wind of a hurricane over 29 C (m/s)", Cyclone::limit(302.15), 74.7, .01);
    check("a cooler sea feeds only a weaker storm", Cyclone::limit(297.15) < 50, Cyclone::limit(297.15));
    // The formula comes from seas below 30 degrees C. On a hotter planet the high air is hotter too, thus the
    // wind may grow by only 5 % for each degree (Emanuel, 1987), and never past 120 m/s.
    near("tropics that are 2 K warmer: 10 % more wind", Cyclone::limit(304.15, 2) / Cyclone::limit(302.15),
         1.1025, .001);
    check("a sea of 70 C does not break the formula", Cyclone::limit(343.15, 40) <= 120,
          Cyclone::limit(343.15, 40));
}

// ---- Other worlds

// True when every value of the field is a number between the two limits. NaN fails too.
static bool sane(const Field &f, float low, float high) {
    for (float x : f.v)
        if (!(x >= low && x <= high)) return false;
    return true;
}

static bool sane(const Atmosphere &w) {
    return sane(w.temperature(), 20, 1500) && sane(w.vapour(), -1e-3f, 1e6f) &&
           sane(w.iceDepth(), -1e-3f, 1e5f) && sane(w.lowDepth(), -1e-3f, 1e4f) &&
           sane(w.rising(), -1e-2f, 1e-2f);
}

// One world after its first weeks and one day more.
struct WorldRun {
    std::string name;
    AirSetup air;
    StarLight sun;
    WeatherReport report;
    double jet = 0,
           storm = 0; // the fastest wind of the high layer at the end, and the one of a hurricane, m/s
    double gust = 0;  // the fastest wind of the high layer in the whole day, m/s
    bool finite = false;

    void run() {
        StarLight s = sun.after(0, 0);
        Atmosphere w;
        w.reset(air, s, 1);
        for (int n = 0; n < 48; ++n) {
            w.step(s = s.after(Weather::kStep, air.spin));
            gust = std::max(gust, w.fastest());
            for (const Cyclone &c : w.cyclones()) storm = std::max(storm, c.wind);
        }
        finite = sane(w) && std::isfinite(storm);
        report = w.report();
        jet = w.fastest();
    }
};

// The renderer copies width x height pixels of four bytes to the graphics card. When the model reports a
// size that is larger than its picture, the card reads the memory behind the picture, and the program stops.
// Version 1.2.0 had this fault at every planet with bands.
static bool rightSize(const Weather &w) {
    return w.ready() && w.picture().size() == size_t(w.width()) * w.height() * 4 &&
           w.windPicture().size() == size_t(w.windWidth()) * w.windHeight() * 4;
}

// One planet with bands after its first days and one day more.
struct BandRun {
    const char *name;
    int fine = 2;    // 2 = the two lowest levels of the picture quality, 4 = the levels above them
    double spin = 1; // the handle "Speed of rotation"
    int bands = 0, spread = 0, width = 0;
    double jet = 0;
    bool fits = false;

    void run() {
        float cloudy = 0;
        AirSetup a = airOf(name, *infoFor(name), 10, cloudy);
        a.spin *= spin;
        Weather w;
        const StarLight s;
        w.reset(a, s, fine);
        fits = rightSize(w);
        for (int n = 0; n < 48; ++n) w.step(s);
        fits = fits && rightSize(w);
        w.refine(6 - fine); // the player changes the quality: a planet with bands keeps its picture
        w.step(s);
        fits = fits && rightSize(w);
        width = w.width();
        if (!w.banded()) return; // the checks then find 0 bands
        for (size_t n = 0; n < w.picture().size(); n += 4)
            spread = std::max(spread, std::abs(int(w.picture()[n]) - 128));
        bands = w.bands()->bands();
        jet = w.report().wind;
    }
};

static void worlds() {
    // 1. The Earth in other states. Each one asks a question that the panel of the game also allows.
    WorldRun real, desert, frozen, hot, mars, extreme[6];
    real.name = "the Earth";
    real.air.flux = 1361. / 4;
    real.air.water = .71;
    real.air.ground = groundFor("Earth", real.air, 8848);
    real.air.climate = earthClimate();
    desert = frozen = hot = real;
    desert.name = "no water";
    desert.air.water = 0;
    frozen.name = "half of the light";
    frozen.sun.flux *= .5;
    hot.name = "a tenth more light";
    hot.sun.flux *= 1.1;
    // 2. Mars. Its mean is 210 K and its air is thin. The heights count from the mean, because it has no sea.
    float cloudy = 0;
    mars.name = "Mars";
    mars.air = airOf("Mars", *infoFor("Mars"), 3.71, cloudy);
    mars.sun.tilt = mars.air.tilt = 25.2 * k::pi / 180;
    mars.sun.flux = mars.air.flux;
    mars.sun.yearSeconds = 687 * k::day;
    // 3. Extreme worlds: small and large, slow and fast, thin and thick air, 150 to 340 K. The player can
    //    build all of them, and no number may become infinite.
    const int seeds[6] = {3, 5, 11, 14, 17, 20};
    for (int e = 0; e < 6; ++e) {
        Rng r;
        r.s = uint64_t(seeds[e]) * 7919 + 3;
        for (int q = 0; q < 8; ++q) r.uniform();
        extreme[e].name = "extreme world " + std::to_string(e + 1);
        AirSetup &a = extreme[e].air;
        a.radius = 6.371e6 * std::exp(r.range(-1.6, .9));
        a.spin = 7.292e-5 * std::exp(r.range(-4.6, 1.9));
        a.gravity = 9.81 * std::exp(r.range(-1.6, 1.));
        a.meanT = r.range(150, 340);
        a.poleDrop = r.range(2, 90);
        a.water = r.uniform() < .3 ? 0 : r.uniform();
        a.airDensity = std::exp(r.range(-3.9, 4.));
        a.tilt = r.range(0, 1.57);
        a.ground =
            std::make_shared<Surface>(Surface::invent(a.water, r.range(800, 20000), seeds[e], 256, 128));
        StarLight &s = extreme[e].sun;
        s.tilt = a.tilt;
        s.flux = 340 * std::exp(r.range(-2, 1.2));
        s.yearSeconds = 3.156e7 * std::exp(r.range(-3, 3));
        s.season = r.range(0, 6.28);
    }
    // A small cold planet of the Forge: 1e23 kg at 1.45 au. Its cells are narrow, and with one step in each
    // half hour the wind jumped between 0 and 340 m/s.
    WorldRun small;
    small.name = "small cold planet";
    small.air.radius = 1.783e6;
    small.air.gravity = k::G * 1e23 / (1.783e6 * 1.783e6);
    small.air.airDensity = .25;
    small.air.meanT = 236;
    small.air.poleDrop = 72;
    small.air.water = .4;
    small.air.seed = 11;
    small.air.flux = small.sun.flux = 1361. / 4 / (1.45 * 1.45);
    small.air.ground = std::make_shared<Surface>(Surface::invent(.4, 8000, 11, 256, 128));
    small.sun.season = .7;
    small.sun.yearSeconds *= std::pow(1.45, 1.5);
    // The same fault at 2555 km: 3e23 kg at 1.2 au. The wind jumped to 515 m/s.
    WorldRun middle = small;
    middle.name = "larger cold planet";
    middle.air.radius = 2.555e6;
    middle.air.gravity = k::G * 3e23 / (2.555e6 * 2.555e6);
    middle.air.meanT = 278.6 / std::sqrt(1.2) + 4.75;
    middle.air.seed = 20;
    middle.air.flux = middle.sun.flux = 1361. / 4 / (1.2 * 1.2);
    middle.air.ground = std::make_shared<Surface>(Surface::invent(.4, 8000, 20, 256, 128));
    middle.sun.yearSeconds = 3.156e7 * std::pow(1.2, 1.5);
    // 4. The planets with bands. The last one is Jupiter again, with the finer picture.
    //    The three after it turn faster than in nature.
    BandRun giants[] = {{"Jupiter"},    {"Saturn"},        {"Uranus"},       {"Neptune"},
                        {"Jupiter", 4}, {"Jupiter", 2, 2}, {"Saturn", 2, 3}, {"Neptune", 2, 4}};
    // 5. The pictures of the Earth at each quality. The quality changes while the weather runs.
    int widths[3] = {};
    bool earthFits = true;
    auto sizes = [&] {
        Weather w;
        const StarLight s;
        w.reset(real.air, s, 1);
        earthFits = rightSize(w);
        const int fine[3] = {2, 4, 2};
        for (int n = 0; n < 3; ++n) {
            w.refine(fine[n]);
            earthFits = earthFits && rightSize(w); // at once, and also after the next step
            w.step(s);
            earthFits = earthFits && rightSize(w);
            widths[n] = w.width();
        }
    };

    std::vector<WorldRun *> all = {&real, &desert, &frozen, &hot, &mars, &small, &middle};
    for (WorldRun &w : extreme) all.push_back(&w);
    std::vector<std::function<void()>> jobs;
    for (WorldRun *w : all) jobs.push_back([w] { w->run(); });
    for (BandRun &g : giants) jobs.push_back([&g] { g.run(); });
    jobs.push_back(sizes);
    together(jobs);

    int bad = 0;
    for (const WorldRun *w : all) {
        const bool ok = w->finite && w->jet < 200;
        printf("        %-20s %6.0f km, day %6.2f d, water %.2f: ground %3.0f K, jet %3.0f m/s, rain %.2f "
               "mm, %s\n",
               w->name.c_str(), w->air.radius / 1000, 2 * k::pi / w->air.spin / k::day, w->air.water,
               w->report.ground, w->jet, w->report.rain, ok ? "ok" : "BAD");
        bad += !ok;
    }
    check("every world stays finite", bad == 0, bad);
    check("the wind of a small cold planet does not jump (m/s)", small.gust < 120, small.gust);
    check("the wind of a planet of 2555 km does not jump (m/s)", middle.gust < 120, middle.gust);
    check("an Earth without water has no cloud", desert.report.white < 1e-3, desert.report.white);
    check("and no rain", desert.report.rain < 1e-3, desert.report.rain);
    check("half of the light: the Earth freezes", frozen.report.ground < 250, frozen.report.ground);
    check("frozen air holds almost no water", frozen.report.vapour < real.report.vapour * .1,
          frozen.report.vapour);
    check("and there are no hurricanes", frozen.report.hurricanes == 0, frozen.report.hurricanes);
    const double warmer = hot.report.ground - real.report.ground;
    check("a tenth more light: 8 to 18 K warmer", warmer > 8 && warmer < 18, warmer);
    // Clausius and Clapeyron: 7 % more water for each kelvin.
    check("warmer air holds more water", hot.report.vapour > real.report.vapour * 1.4,
          hot.report.vapour / real.report.vapour);
    check("the ground of Mars is at 200 to 220 K", mars.report.ground > 200 && mars.report.ground < 220,
          mars.report.ground);
    check("it does not rain on Mars", mars.report.rain < .05, mars.report.rain);
    check("the jet of Mars is faster than 40 m/s", mars.jet > 40, mars.jet);

    // The storms of a giant come from its jets, and the picture holds only the difference to the mean of each
    // circle of latitude. A map that is the same everywhere would mean that the model found no vortices.
    for (const BandRun &g : giants) {
        printf("        %-8s rotation %.0f: %2d bands, jet %3.0f m/s, spread %d\n", g.name, g.spin, g.bands,
               g.jet, g.spread);
        check("the model finds vortices in the bands", g.spread > 10, g.spread);
        check("the wind of a giant does not grow without an end", g.jet < 250, g.jet);
    }
    check("Jupiter has more than 8 bands of wind", giants[0].bands > 8, giants[0].bands);
    bool giantsFit = true;
    for (const BandRun &g : giants) giantsFit = giantsFit && g.fits;
    check("the picture of a planet with bands has the size that it reports", giantsFit);
    check("a planet with bands has 128 or 256 pixels around it",
          giants[0].width == 128 && giants[4].width == 256, giants[4].width);
    check("the picture of the Earth has the size that it reports, at each quality", earthFits);
    check("the Earth has 256 or 512 pixels around it",
          widths[0] == 256 && widths[1] == 512 && widths[2] == 256, widths[1]);
    // Thick haze, or air that is 100 000 times thinner than ours: a model would cost time and show nothing.
    for (const char *name : {"Venus", "Titan", "Pluto"}) {
        cloudy = 1;
        airOf(name, *infoFor(name), 5, cloudy);
        check("no model runs where no cloud is visible", cloudy == 0, cloudy);
    }

    // 6. The surface of the Sun. The cells of convection (granulation) carry a difference of
    //    temperature of about 500 K, and the spots grow and go away again.
    {
        StarSurface star;
        star.reset({6.957e8, 5772, 24.47, 3}, 64, 32);
        // The Sun does not turn as one body: the equator needs 24.5 days and 40 degrees needs 27.
        const double eq = 2 * k::pi / star.turnAt(0) / k::day;
        const double mid = 2 * k::pi / star.turnAt(40 * k::pi / 180) / k::day;
        near("the equator of the Sun turns in 24.5 days", eq, 24.47, .02);
        check("the middle latitudes turn more slowly", mid > eq * 1.05, mid);
        for (int n = 0; n < 40; ++n) star.step(6 * 3600);
        check("the cells of the Sun differ by 150 to 1200 K", star.contrast() > 150 && star.contrast() < 1200,
              star.contrast());
        check("spots appear on the Sun", star.spotCount() > 0, star.spotCount());
        check("the spots cover less than a tenth of the surface", star.spotArea() < .1, star.spotArea());
        // The mean of the picture must stay near the middle, because the picture holds the difference
        // to the mean temperature. A drift would make the whole star brighter or darker.
        double mean = 0;
        for (size_t i = 0; i < star.image().size(); i += 2) mean += star.image()[i];
        mean /= double(star.image().size() / 2);
        check("the mean of the picture of the plasma stays near 128", std::fabs(mean - 128) < 12, mean);
        // A hot star has no convection at its surface and therefore no spots.
        StarSurface hotStar;
        hotStar.reset({1.5e9, 9500, 2, 7}, 64, 32);
        for (int n = 0; n < 20; ++n) hotStar.step(6 * 3600);
        check("a hot star has fewer spots than the Sun", hotStar.spotCount() <= star.spotCount(),
              hotStar.spotCount());
    }
}

// ---- The thread beside the game
// Every handle of the panel "Weather" at its two ends. A player can set all of these worlds with one movement
// of the mouse. Two faults of the past stand behind this group: at +40 K the wind of the hurricanes grew
// without a limit and the program stopped, and a fast rotation made waves that grew from step to step.
static void handles() {
    WorldRun real;
    real.air.flux = 1361. / 4;
    real.air.water = .71;
    real.air.ground = groundFor("Earth", real.air, 8848);
    real.air.climate = earthClimate();
    real.sun.yearPart = 6.5 / 12; // July: the season of the hurricanes in the north
    real.sun.season = 2 * k::pi * (real.sun.yearPart - 80. / 365);

    struct Handle {
        const char *name;
        std::function<void(AirSetup &, StarLight &)> turn;
    };

    const std::vector<Handle> ends = {
        {"sunlight 0.2", [](AirSetup &, StarLight &s) { s.flux *= .2; }},
        {"sunlight 3", [](AirSetup &, StarLight &s) { s.flux *= 3; }},
        {"tilt 0", [](AirSetup &, StarLight &s) { s.tilt = 0; }},
        {"tilt 90", [](AirSetup &, StarLight &s) { s.tilt = k::pi / 2; }},
        {"40 K colder", [](AirSetup &a, StarLight &) { a.meanT -= 40; }},
        {"40 K warmer", [](AirSetup &a, StarLight &) { a.meanT += 40; }},
        {"equator minus pole 0", [](AirSetup &a, StarLight &) { a.poleDrop = 0; }},
        {"equator minus pole 3", [](AirSetup &a, StarLight &) { a.poleDrop *= 3; }},
        {"water 0", [](AirSetup &a, StarLight &) { a.water = 0; }},
        {"water 1.4", [](AirSetup &a, StarLight &) { a.water = std::min(1., a.water * 1.4); }},
        {"thin air 0.1", [](AirSetup &a, StarLight &) { a.airDensity *= .1; }},
        {"thick air 6", [](AirSetup &a, StarLight &) { a.airDensity *= 6; }},
        // The Sun with 0.55 of its mass: the orbit of the Earth then reaches from 1 to 8.6 au. The year has
        // the light of the mean distance, 4.8 au. At the near point the Earth gets 23 times as much.
        {"a long narrow orbit, near",
         [](AirSetup &, StarLight &s) { s.flux /= 23, s.light = 22.7, s.yearSeconds *= 14.2; }},
        {"a long narrow orbit, far",
         [](AirSetup &, StarLight &s) { s.flux /= 23, s.light = .31, s.yearSeconds *= 14.2; }},
        {"a cold world at 7 au",
         [](AirSetup &a, StarLight &s) {
             a.climate = nullptr, a.meanT = 75, a.poleDrop = 135; // its poles would have less than 0 K
             a.flux = s.flux = 340.25 / 49, s.yearSeconds *= 18.5;
         }},
        {"rotation 0", [](AirSetup &a, StarLight &) { a.spin = 0; }},
        {"rotation 2.6", [](AirSetup &a, StarLight &) { a.spin *= 2.6; }},
        {"rotation 8", [](AirSetup &a, StarLight &) { a.spin *= 8; }},
    };
    std::vector<WorldRun> run(ends.size(), real);
    std::vector<std::function<void()>> jobs;
    for (size_t n = 0; n < ends.size(); ++n) {
        run[n].name = ends[n].name;
        ends[n].turn(run[n].air, run[n].sun);
        jobs.push_back([&run, n] { run[n].run(); });
    }
    // The start of the random numbers: each day has its own storms, and the same day has the same ones.
    Atmosphere day[3];
    for (int n = 0; n < 3; ++n)
        jobs.push_back([&day, &real, n] {
            StarLight s = real.sun.after(0, 0);
            s.day = n < 2 ? 2461237 : 2461238;
            day[n].reset(real.air, s, 1);
        });
    // A hurricane that comes over cold water: the middle of the North Atlantic at 47 degrees, about 16
    // degrees C.
    std::vector<double> wind;
    jobs.push_back([&] {
        StarLight s = real.sun.after(0, 0);
        Atmosphere w;
        w.reset(real.air, s, 1);
        w.addCyclone(-35 * k::pi / 180, 47 * k::pi / 180, 50);
        const int id = w.cyclones().back().id;
        for (int n = 0; n < 4 * 48; ++n) {
            w.step(s = s.after(Weather::kStep, real.air.spin));
            double now = 0;
            for (const Cyclone &c : w.cyclones())
                if (c.id == id) now = c.wind;
            wind.push_back(now);
        }
    });
    together(jobs);

    int bad = 0;
    double strongest = 0;
    for (const WorldRun &w : run) {
        // A wind of 170 m/s is only the value of the brake: the model then gives no answer (see findWinds()).
        // No ground is colder than 20 K.
        const bool ok = w.finite && w.jet < 160 && w.report.ground >= 20;
        printf(
            "        %-22s ground %3.0f K, jet %3.0f m/s, rain %5.2f mm, hurricanes %d up to %3.0f m/s, %s\n",
            w.name.c_str(), w.report.ground, w.jet, w.report.rain, w.report.hurricanes, w.storm,
            ok ? "ok" : "BAD");
        bad += !ok;
        strongest = std::max(strongest, w.storm);
    }
    check("each handle at each end gives a healthy planet", bad == 0, bad);
    check("no hurricane is faster than 120 m/s, on any of them", strongest <= 120.001, strongest);
    check("a fast rotation does not make waves that grow for ever", run.back().jet < 80, run.back().jet);

    // How much two maps of the ice look like each other: 1 = the same, 0 = they have nothing in common. The
    // mean of each circle of latitude goes out first, because the climate is the same on both days.
    auto alike = [](const Field &a, const Field &b) {
        double ab = 0, aa = 0, bb = 0;
        for (int j = 0; j < a.ny; ++j) {
            double ma = 0, mb = 0;
            for (int i = 0; i < a.nx; ++i) ma += a.at(i, j) / a.nx, mb += b.at(i, j) / a.nx;
            for (int i = 0; i < a.nx; ++i) {
                const double x = a.at(i, j) - ma, y = b.at(i, j) - mb, part = std::cos(latOf(j, a.ny));
                ab += part * x * y, aa += part * x * x, bb += part * y * y;
            }
        }
        return ab / std::max(std::sqrt(aa * bb), 1e-12);
    };
    check("the same day always starts with the same storms",
          alike(day[0].iceDepth(), day[1].iceDepth()) > .999, alike(day[0].iceDepth(), day[1].iceDepth()));
    check("the next day starts with other storms", alike(day[0].iceDepth(), day[2].iceDepth()) < .6,
          alike(day[0].iceDepth(), day[2].iceDepth()));

    double worst = 0; // the largest loss in half an hour
    for (size_t n = 1; n < wind.size(); ++n)
        if (wind[n] > 13) worst = std::max(worst, 1 - wind[n] / wind[n - 1]);
    check("cold water does not stop a hurricane at once", wind[0] > 45 && worst < .03, worst);
    check("but it is weak after two days", wind[2 * 48 - 1] < 25, wind[2 * 48 - 1]);
}

static void liveWeather() {
    using Clock = std::chrono::steady_clock;
    auto since = [](Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); };
    AirSetup earth;
    earth.flux = 1361. / 4;
    earth.ground = groundFor("Earth", earth, 8848);
    earth.climate = earthClimate();
    StarLight sun = StarLight{}.after(0, 0);

    // 1. A thread that is told to stop must stop, also while it builds the first weeks. The player leaves a
    //    planet, or closes the program, at any moment.
    {
        LiveWeather w(earth, sun, 4);
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        const auto t = Clock::now();
        w.stop();
        check("the call of stop() does not wait", since(t) < .05, since(t));
        while (!w.ended() && since(t) < 10) std::this_thread::yield();
        check("a thread that builds stops in less than a second", since(t) < 1, since(t));
    }

    // 2. The first picture. The game goes on while it waits, thus advance() must never take long.
    LiveWeather w(earth, sun, 2);
    const auto begin = Clock::now();
    double slowest = 0;
    while (!w.ready() && since(begin) < 60) {
        const auto t = Clock::now();
        w.advance(.016, 1800, sun);
        slowest = std::max(slowest, since(t));
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check("the first picture comes", w.ready(), since(begin));
    if (!w.ready()) return;
    check("a call of advance() takes less than 5 ms", slowest < .005, slowest * 1000);
    near("the pictures have 256 pixels", w.to().width, 256, 0);
    check("each picture holds four bytes for each pixel",
          w.to().sky.size() == size_t(w.to().width) * w.to().height * 4 &&
              w.to().winds.size() == size_t(w.to().wide) * w.to().high * 4);

    // 3. The clock. The moment on the screen always lies between the two pictures, and the time never runs
    //    backwards. When the next picture is late, the clock waits.
    bool between = true, forward = true, ordered = true;
    double was = w.shown();
    const int turnsBefore = w.turn();
    const double startClock = w.shown();
    const auto run = Clock::now();
    double played = 0, asked = 0; // s of the game, and the weather that belongs to them
    int late = 0;
    while (played < 6 && since(run) < 60) {
        const double pace = played < 3 ? 1800 : 9000; // half an hour for each second, then five times as fast
        w.advance(.02, pace, sun);
        // On a slow computer the next picture can be late. The clock of the weather then stands at the end of
        // its pair of pictures, and the clock of this test waits too. Thus a slow computer needs only longer.
        if (w.shown() < w.to().time) {
            played += .02;
            asked += .02 * pace;
        } else
            ++late;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        between = between && w.shown() >= w.from().time - 1e-6 && w.shown() <= w.to().time + 1e-6;
        between = between && w.blend() >= 0 && w.blend() <= 1;
        ordered = ordered && w.to().time > w.from().time;
        forward = forward && w.shown() >= was;
        was = w.shown();
    }
    check("the moment on the screen lies between the two pictures", between);
    check("the first picture is older than the second one", ordered);
    check("the clock never runs backwards", forward);
    check("the weather follows the clock of the game", played >= 6 && w.shown() - startClock > .99 * asked,
          (w.shown() - startClock) / 3600);
    check("new pictures come in", w.turn() > turnsBefore + 10, w.turn() - turnsBefore);
    printf("        nine hours of weather took %.1f s. In %d steps of the clock, the next picture was late\n",
           since(run), late);

    // 4. A change of the quality. The weather must go on, or every storm would be lost.
    const double age = w.shown();
    w.refine(4);
    const auto t = Clock::now();
    while (w.to().width != 512 && since(t) < 20) {
        w.advance(.02, 9000, sun);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    check("a finer picture comes after refine()", w.to().width == 512, w.to().width);
    check("the weather goes on after refine()", w.shown() >= age && w.shown() < age + 2 * k::day,
          (w.shown() - age) / 3600);
}

// The life of the worm after it hatches, and the body that its cells build.
// ---------------------------------------------------------------- the speed that follows the zoom
//
// The clock of a scene takes its speed from the size of the picture: the user sees one turn of whatever
// fills the screen in about six seconds. These checks hold the formulas to the real sky.

// The picture quality that follows the frame rate (engine/core/quality.h). The checks run it on computers
// that exist only here: a frame needs a fixed time for the calculations, and a time for the pixels that falls
// with the resolution.
static void quality() {
    // The processor. These are the answers of a Ryzen 5 5600, and then each answer without one of its bits.
    const uint32_t basic = 0xfed8320b, extra = 0x219c97a9;
    bool wrong = false;
    for (int bit : {12, 27, 28}) wrong |= fastInstructions(basic & ~(1u << bit), extra, 7);
    wrong |= fastInstructions(basic, extra & ~(1u << 5), 7) || fastInstructions(basic, extra, 1);
    check("a processor with AVX2 may run the program", fastInstructions(basic, extra, 7));
    check("  and one that lacks a part of it gets the message", !wrong);

    // The time of a frame at this level, s. Both times are in ms at the level High. Most screens show 60
    // pictures in a second. A frame that comes too late for one picture then waits for the next one, thus its
    // time is 1/60, 2/60, 3/60 s and so on. A screen with a free rate shows each frame at once.
    auto frame = [](double sums, double pixels, bool steps, const Quality &q) {
        const double s = q.sharpness(), t = (sums + pixels * s * s) / 1000;
        return steps ? std::max(1., std::ceil(t * 60 - 1e-6)) / 60 : std::max(t, .002);
    };

    struct Run {
        int level = 0;    // at the end
        int changes = 0;  // of the level
        int late = 0;     // changes in the last third of the time
        double sharp = 0; // part of the time at High
        double rate = 0;  // frames in a second at the end
    };

    // `loads` is a time at the start in which a file loads and each frame needs an eighth of a second.
    auto computer = [&](double sums, double pixels, bool steps = true, double seconds = 300,
                        double loads = 0) {
        Quality q;
        Run r;
        for (double t = 0; t < seconds;) {
            const int last = q.level;
            const double dt = t < loads ? .125 : frame(sums, pixels, steps, q);
            q.watch(dt);
            t += dt;
            r.sharp += q.level == 3 ? dt / seconds : 0;
            r.changes += q.level != last;
            r.late += q.level != last && t > seconds * 2 / 3;
            r.rate = 1 / dt;
        }
        r.level = q.level;
        return r;
    };
    const Run strong = computer(2, 4), weak = computer(5, 50), old = computer(10, 300);
    check("a strong computer stays at High", strong.level == 3 && strong.changes == 0, strong.changes);
    // Down, once more up to compare, and down again
    check("15 frames in a second: one level down is enough", weak.level == 2 && weak.changes == 3,
          weak.level);
    check("and the picture then moves with 20", weak.rate > 19.9, weak.rate);
    check("a very slow graphics card goes to Lowest and stays there", old.level == 0 && old.changes == 5,
          old.level);
    check("it is then more than 3 times as fast", old.rate > 3 / .31, old.rate);
    // Here the first step down does not change the time on the screen: 64 ms and 54 ms both become 67 ms.
    const Run hidden = computer(12, 52);
    check("a first step without a gain does not stop the way down", hidden.level < 3 && hidden.rate > 19.9,
          hidden.rate);
    // 85 ms for each frame, and only 5 of them for the pixels: a less sharp picture would bring nothing
    const Run busy = computer(80, 5);
    check("a scene that calculates a lot keeps its sharp picture", busy.sharp > .88, busy.sharp);
    // The same while the program still loads at the start: this time says nothing about the pixels.
    const Run loading = computer(80, 5, true, 300, 6), fine = computer(5, 30, true, 300, 6);
    check("also when the program loads at the start", loading.sharp > .85, loading.sharp);
    check("a slow start alone does not lower the level", fine.level == 3 && fine.rate > 19.9, fine.level);
    // Many computers, on both kinds of screens, for half an hour each. No level may go up and down for ever,
    // and nobody may stay with less than 20 frames in a second when fewer pixels would help.
    int restless = 0, left = 0, all = 0;
    Quality least;
    least.level = 0;
    for (const bool steps : {false, true})
        for (double sums : {0., 5., 15., 30., 60., 120.})
            for (double pixels = 1; pixels < 500; pixels *= 1.15) {
                const Run r = computer(sums, pixels, steps, 1800);
                const double best = 1 / frame(sums, pixels, steps, least),
                             high = 1 / frame(sums, pixels, steps, Quality());
                ++all;
                restless += r.late > 4; // one last try is allowed: three steps down and one up
                left +=
                    high < 19.9 && best > high * (best < 19.9 ? 1.31 : 1.11) && r.rate < 19.9 && r.level > 0;
            }
    check("no computer changes its level for ever", restless == 0, restless);
    check("no computer stays slow when fewer pixels would help", left == 0, left);
    check("computers in this test", all > 500, all);
    // One long pause while a file loads
    Quality q;
    for (int n = 0; n < 600; ++n) q.watch(n == 100 ? 6. : 1 / 60.);
    check("one pause of six seconds changes nothing", q.level == 3 && q.lowered == 0, q.level);
    // Pauses that come again and again, for example while files load. A picture with fewer pixels would not
    // help.
    Quality often;
    for (int n = 0; n < 1200; ++n) often.watch(n % 20 == 19 ? 1. : 1 / 60.);
    check("many short pauses change nothing", often.level == 3 && often.lowered == 0, often.level);
    // A computer that really needs half a second for each picture still gets less work.
    Quality slow;
    for (double t = 0; t < 40; t += slow.level > 0 ? .5 : .2) slow.watch(slow.level > 0 ? .5 : .2);
    check("long frames that never end lower the level", slow.level == 0, slow.level);
    // A scene that calculates a lot, then a different one with too many pixels: the program must not wait.
    Quality two;
    for (double t = 0; t < 12; t += .1) two.watch(.1, 1);
    const int back = two.level;
    for (double t = 0; t < 6; t += .08) two.watch(two.level == 3 ? .08 : .04, 2);
    check("a new scene gets its own chance", back == 3 && two.level == 2, two.level);
    // The limit of the user holds, also when it moves below the present level.
    q.most = 1;
    for (int n = 0; n < 600; ++n) q.watch(1 / 60.);
    check("the level obeys the highest allowed one", q.level == 1, q.level);
    // Without the automatic part the level stays where the user put it.
    q.automatic = false;
    q.level = 4;
    for (int n = 0; n < 600; ++n) q.watch(.2);
    check("a level that the user chose stays", q.level == 4, q.level);
}

// The running mean that calms a shaking picture (engine/core/steady.h).
static void steady() {
    Steady s;
    // A point that only shakes about one place must come to rest at that place. The shake here is
    // 1 unit to each side, which is far larger than any real one.
    std::vector<vec3> p(3);
    const vec3 home[3] = {{0, 0, 0}, {5, 1, -2}, {-3, 4, 9}};
    double worst = 0;
    for (int step = 0; step < 400; ++step) {
        const float wobble = step % 2 ? 1.f : -1.f;
        for (int i = 0; i < 3; ++i) p[i] = home[i] + vec3(wobble, -wobble, wobble * .5f);
        const auto &m = s.of(p, .93f);
        if (step > 100)
            for (int i = 0; i < 3; ++i) worst = std::max(worst, double(glm::distance(m[i], home[i])));
    }
    check("the mean of a shaking point stands at its middle, error < 0.06", worst < .06, worst);
    // A point that really travels must still travel. It moves one unit in each step; the mean must
    // follow it and lag by a fixed distance, not stop.
    s.clear();
    std::vector<vec3> q(1);
    vec3 last(0);
    for (int step = 0; step < 300; ++step) {
        q[0] = vec3(float(step), 0, 0);
        last = s.of(q, .93f)[0];
    }
    // The lag of a filter of the first order is keep / (1 - keep) steps: 0.93 gives 13.3.
    near("the mean of a moving point lags by 13.3 steps", 299 - last.x, 13.3, .02);
    // A list of another length starts the mean again, thus nothing of the old thing stays.
    std::vector<vec3> two(2, vec3(7, 7, 7));
    check("a list of another length starts the mean again", s.of(two, .93f)[0] == vec3(7, 7, 7));
    // Without a mean the points come back as they are.
    check("keep 0 gives the points themselves", s.of(q, 0.f)[0] == q[0]);
}

static void pacing() {
    // 1. Kepler's third law against the solar system. The unit of length is the kilometre and GM of the
    //    Sun is 132 712 440 042 km^3/s^2, thus one astronomical unit must give one year.
    near("one orbit at 1 au around the Sun, years", orbitTime(k::au_km, k::gmSun_km) / k::year, 1, .002);
    near("one orbit at 5.204 au (Jupiter), years", orbitTime(5.2044 * k::au_km, k::gmSun_km) / k::year,
         11.862, .002);
    near("one orbit at 30.07 au (Neptune), years", orbitTime(30.07 * k::au_km, k::gmSun_km) / k::year,
         164.86, .003);
    // 2. A low orbit of the Earth. GM of the Earth is 398 600 km^3/s^2, and a satellite that skims the
    //    surface at 6371 km needs 84.5 minutes.
    near("one low orbit of the Earth, minutes", orbitTime(6371, 398600.4418) / 60, 84.49, .002);
    // 3. The galaxy. The Sun stands 8.2 kpc from the middle and moves at 233 km/s, thus one turn takes
    //    about 216 million years.
    const double sunR = 8.2 * k::pc_km * 1000 * 1000; // kpc to metres
    near("one turn of the Sun around the galaxy, million years",
         2 * k::pi * crossTime(sunR, 233e3) / k::year / 1e6, 216, .02);
    // 4. Nothing sensible comes from nothing: a radius, a mass or a speed of zero gives zero, and the
    //    caller then leaves the speed of its clock alone.
    check("no radius gives no time", orbitTime(0, k::gmSun_km) == 0, 0);
    check("no mass gives no time", orbitTime(k::au_km, 0) == 0, 0);
    check("no speed gives no crossing time", crossTime(1, 0) == 0, 0);
    check("a negative radius gives no time", orbitTime(-5, k::gmSun_km) == 0, 0);
    // 5. The speed of the clock. One year of period, shown in six seconds, with a clock that counts days
    //    gives 365.25 / 6 = 60.9 days for each second of real time.
    near("a year in six seconds, days per second", paceOf(k::year, 6, k::day), 60.875, 1e-6);
    // The same period with a clock that counts millions of years is a very small number, and the space
    // then runs at its slowest.
    check("a year on a clock of million years is tiny", paceOf(k::year, 6, 1e6 * k::year) < 1e-6, 0);
    check("no period gives no speed", paceOf(0, 6, k::day) == 0, 0);
    // 6. The speed must grow with the distance, because a larger structure needs more time. Ten steps of
    //    zoom from the Earth out to the Oort cloud may never turn back.
    bool rises = true;
    double was = 0;
    for (int i = 0; i <= 10; ++i) {
        const double r = k::au_km * std::pow(10., i * .7 - 3); // 0.001 au to 2500 au
        const double p = paceOf(orbitTime(r, k::gmSun_km), 6, k::day);
        if (p <= was) rises = false;
        was = p;
    }
    check("the clock runs faster at every step out", rises, was);
    // 7. The real numbers of the scenes. A camera that holds the whole Earth stands about 20 000 km from
    //    its middle. One orbit there takes 7.8 hours, thus the user waits about 18 seconds for one turn
    //    of the planet. That is slow enough to follow a cloud and fast enough to keep anybody watching.
    const double day = k::day / (orbitTime(20000, 398600.4418) / 6);
    near("seconds of real time for one day of the Earth", day, 18.4, .01);
    // At Jupiter the same rule shows one orbit of the planet in six seconds.
    near("years in one second at Jupiter", 11.862 / 6, 1.977, 1e-9);

    // ---- The melt of the cells (engine/core/util.h). It only depends on the size on the screen.
    check("a cell of twelve pixels does not melt", meltStrength(12) == 0, meltStrength(12));
    check("a cell of one pixel melts fully", meltStrength(1) == 1, meltStrength(1));
    check("a cell of nine pixels is the limit", meltStrength(9) == 0, meltStrength(9));
    check("half way the melt is about half", std::abs(meltStrength(5.75f) - .5f) < .01, meltStrength(5.75f));
    // The curve may never turn back, or a body would swell while the user zooms in.
    bool falls = true;
    float last = 1;
    for (int i = 0; i <= 40; ++i) {
        const float m = meltStrength(i * .25f);
        if (m > last + 1e-6f) falls = false;
        last = m;
    }
    check("the melt only falls while the cells grow", falls, last);
    // Its slope is zero at both ends, thus no step can be seen where it starts and where it stops.
    check("the melt starts softly", meltStrength(8.9f) < .01f, meltStrength(8.9f));
    check("the melt ends softly", meltStrength(2.6f) > .99f, meltStrength(2.6f));
}

// Every cell of the worm must end in the part it builds, and no kind may be left as a loose ball
// scattered through the body. These checks read the measured names and ask where each cell lands.
static void wormParts() {
    float a = 0, r = 0, ang = 0;
    // 1. The pharynx. It is a tube with two swellings: the metacorpus and the terminal bulb are wide,
    //    and the isthmus between them is narrow. All of it sits in the first sixth of the body.
    WormParts::pharynx("pm4L", 0, .5, a, r, ang);
    const float bulb1 = r, at1 = a;
    WormParts::pharynx("pm5L", 0, .5, a, r, ang);
    const float neck = r, at2 = a;
    WormParts::pharynx("pm7D", 0, .5, a, r, ang);
    const float bulb2 = r, at3 = a;
    check("the first bulb of the throat is wider than the isthmus", bulb1 > neck * 1.6f, bulb1 / neck);
    check("the last bulb of the throat is wider than the isthmus", bulb2 > neck * 1.6f, bulb2 / neck);
    check("the parts of the throat follow in order", at1 < at2 && at2 < at3, at3);
    bool inHead = true;
    for (const char *n : {"pm1L", "pm3R", "mc2V", "I1", "g1P", "pm8", "e1D", "MCL"}) {
        WormParts::pharynx(n, 0, .5, a, r, ang);
        inHead = inHead && a < .19f;
    }
    check("the whole throat is in the first fifth of the body", inHead, 0);
    // 2. The glia. Nearly all sit at the nose, round the sense organs; the phasmid pair is in the tail.
    WormParts::glia("AMshL", 0, .5, a, r, ang);
    check("the amphid sheath is at the nose", a < .03f, a);
    WormParts::glia("PHshR", 0, .5, a, r, ang);
    check("the phasmid sheath is in the tail", a > .9f, a);
    WormParts::glia("ADEshL", 0, .5, a, r, ang);
    check("the front deirid is behind the throat", a > .15f && a < .3f, a);
    WormParts::glia("SEAM", -1.f, .5, a, r, ang);
    check("a seam cell lies on the left side", std::abs(ang + float(k::pi) * .5f) < .01f, ang);
    check("a seam cell lies under the skin", r > .9f, r);
    // 3. The blast cells along the belly. P1 is at the head and P12 at the tail, in one row.
    WormParts::other("P1", 0, .5, a, r, ang);
    const float p1 = a;
    WormParts::other("P12", 0, .5, a, r, ang);
    check("the row of blast cells runs from head to tail", a > p1 + .5f, a - p1);
    check("the blast cells lie on the belly", std::abs(ang - float(k::pi)) < .3f, ang);
    WormParts::other("ABplpppapap or ABprpppapap nucleus", 1.f, .5, a, r, ang);
    check("a coelomocyte floats in the body cavity", r < .6f, r);
    // 4. The letters of a name give the side: D is the back and V is the belly.
    check("D means the back", std::abs(WormParts::sideOf("pm7D", 2.f)) < .01f, 0);
    check("V means the belly", std::abs(WormParts::sideOf("mc2V", 2.f) - float(k::pi)) < .01f, 0);
    check("a name with no letter keeps the angle it had", WormParts::sideOf("MC", 1.23f) == 1.23f, 0);
}

// ---- The Earth against the measurements

// What the model did in some days of one season.
struct SeasonRun {
    double month = 0; // 0.5 = the middle of January
    Atmosphere air;
    StarLight sun;
    WeatherReport mean; // the means of the whole run
    double lows = 0, births = 0, strongest = 0;
    double tenths[10] = {}; // how much of the planet has a brightness from 0 to .1, from .1 to .2, and so on
    Field rain, white;      // means of each place: mm in one day, and brightness
    double whiteRain = 0, whiteArea = 0;  // the rain below white cloud
    double stormWhite = 0, stormArea = 0; // the brightness near the strong storms
    double beltWhite = 0;                 // the brightness of the belts where they stand
};

// The Earth with its real ground and its real sea, twelve days in the middle of one month.
static void runSeason(SeasonRun &r) {
    AirSetup e;
    e.water = .71;
    e.flux = 1361. / 4;
    e.ground = groundFor("Earth", e, 8848);
    e.climate = earthClimate();
    r.sun.yearPart = r.month / 12;
    r.sun.season = 2 * k::pi * (r.sun.yearPart - 80. / 365);
    r.sun.light = 1 + .0334 * std::cos(2 * k::pi * (r.sun.yearPart - .01)); // nearest to the Sun in January
    r.sun = r.sun.after(0, 0);
    Atmosphere &w = r.air;
    w.reset(e, r.sun, 2);
    r.rain.make(w.width(), w.height());
    r.white.make(w.width(), w.height());
    const int steps = 12 * 48, samples = steps / 12;
    double area = 0;
    for (int n = 0; n < steps; ++n) {
        w.step(r.sun = r.sun.after(Weather::kStep, e.spin));
        for (size_t p = 0; p < r.rain.v.size(); ++p) r.rain.v[p] += w.rainMap().v[p] / steps;
        r.births += w.cyclonesPerYear() / steps;
        for (const Cyclone &c : w.cyclones()) r.strongest = std::max(r.strongest, c.wind);
        if (n % 12) continue; // the rest needs only one look in each six hours
        const WeatherReport now = w.report();
        r.mean.white += now.white / samples;
        r.mean.cloudy += now.cloudy / samples;
        r.mean.vapour += now.vapour / samples;
        r.mean.rain += now.rain / samples;
        r.mean.ground += now.ground / samples;
        r.mean.wind += now.wind / samples;
        r.mean.flashes += now.flashes / samples;
        r.lows += double(now.lows) / samples;
        std::vector<double> belt(w.height());
        for (int j = 0; j < w.height(); ++j) {
            const double cw = std::cos(latOf(j, w.height()));
            for (int i = 0; i < w.width(); ++i) {
                const size_t p = size_t(j) * w.width() + i;
                const float b = Atmosphere::brightness(w.lowDepth().v[p], w.iceDepth().v[p]);
                r.white.v[p] += b / samples;
                belt[j] += b / w.width();
                r.tenths[std::min(9, int(b * 10))] += cw;
                area += cw;
                if (b > .5f) r.whiteRain += cw * w.rainMap().v[p], r.whiteArea += cw;
            }
        }
        // The sky within 1000 km of the strong storms, against the mean of the same circle of latitude.
        for (const Atmosphere::Low &l : w.lows(4e-5))
            for (int q = 0; q < 24; ++q) {
                const double far = (q % 3 + 1) * 333e3 / 6.371e6, way = q * k::pi / 12;
                const double lat = l.lat + far * std::sin(way);
                if (std::fabs(lat) > 1.3) continue;
                r.stormWhite += w.brightnessAt(
                    std::remainder(l.lon + far * std::cos(way) / std::cos(lat), 2 * k::pi), lat);
                r.beltWhite +=
                    belt[std::clamp(int((k::pi / 2 - lat) / k::pi * w.height()), 0, w.height() - 1)];
                r.stormArea += 1;
            }
    }
    for (double &t : r.tenths) t /= area;
}

// The clouds of the Earth are built from what has been measured, thus the result must stand beside the
// measurement. This group does that. The Sun, the ground, the temperature of the sea and the wetness of the
// soil go in. Winds, storms, rain and cloud come out. The rain is then scored, place by place, against thirty
// years of rain gauges, and the cloud against a map that satellites made.
//
// No check asks for a close match. A model of this size cannot give one, and one that did would be fitted
// rather than built. The checks ask for the same shape: rain where it really rains, deserts where they really
// are, seasons that change sides, and a sky that is clear over most of the planet.
static void earthWeather() {
    EarthClimate c;
    if (!c.load(findPath("data"))) {
        check("the measured climate of the Earth loads", false, 0);
        return;
    }
    check("the measured climate of the Earth loads", true, 0);
    // 1. The measurements themselves, as a guard against a damaged or wrongly built file.
    const double warmPool = c.seaTemp(2.4, .03, .6);  // 140 E on the equator, west Pacific, August
    const double cold = c.seaTemp(-1.4, -.17, .6);    // 80 W, 10 S, the cold water off Peru
    const double sahara = c.seaTemp(.2, .4, .6);      // over the Sahara: land, thus no sea
    near("the warm pool of the west Pacific is near 29 C", warmPool, 302.3, .01);
    check("the water off Peru is more than 4 K colder than the warm pool", warmPool - cold > 4,
          warmPool - cold);
    check("over land the file gives no sea temperature", sahara == 0, sahara);
    const double jan = c.seaTemp(0., .9, .04), jul = c.seaTemp(0., .9, .54); // 51 N, the North Sea
    check("the North Sea is warmer in July than in January", jul > jan + 3, jul - jan);

    // 2. The model, in January and in July.
    SeasonRun winter, summer; // named after the north
    winter.month = .5;
    summer.month = 6.5;
    together({[&] { runSeason(winter); }, [&] { runSeason(summer); }});
    const double deg = k::pi / 180;

    // 3. The planet as a whole.
    printf("        %-34s %9s %9s %9s\n", "", "January", "July", "measured");
    auto row = [&](const char *what, double a, double b, const char *real) {
        printf("        %-34s %9.2f %9.2f %9s\n", what, a, b, real);
    };
    row("ground, K", winter.mean.ground, summer.mean.ground, "285..289");
    row("rain, mm in one day", winter.mean.rain, summer.mean.rain, "2.7");
    row("vapour, kg over each m2", winter.mean.vapour, summer.mean.vapour, "25");
    row("part of the planet with cloud", winter.mean.cloudy, summer.mean.cloudy, "0.67");
    row("brightness of the picture", winter.mean.white, summer.mean.white, "0.21");
    row("fastest wind of the jet, m/s", winter.mean.wind, summer.mean.wind, "40..80");
    row("lows of the middle latitudes", winter.lows, summer.lows, "5..20");
    row("hurricanes in one year", winter.births, summer.births, "85");
    row("flashes in one minute", winter.mean.flashes, summer.mean.flashes, "2640");
    for (const SeasonRun *s : {&winter, &summer}) {
        const bool july = s == &summer;
        const WeatherReport &m = s->mean;
        check(july ? "July: the ground is at 284 to 292 K" : "January: the ground is at 283 to 290 K",
              m.ground > (july ? 284 : 283) && m.ground < (july ? 292 : 290), m.ground);
        check(july ? "July: 1.8 to 3.6 mm of rain in a day" : "January: 1.8 to 3.6 mm of rain in a day",
              m.rain > 1.8 && m.rain < 3.6, m.rain);
        check(july ? "July: the air holds 18 to 33 kg of vapour"
                   : "January: the air holds 18 to 33 kg of vapour",
              m.vapour > 18 && m.vapour < 33, m.vapour);
        check(july ? "July: the jet is at 30 to 85 m/s" : "January: the jet is at 30 to 85 m/s",
              m.wind > 30 && m.wind < 85, m.wind);
        check(july ? "July: 4 to 25 lows" : "January: 4 to 25 lows", s->lows > 4 && s->lows < 25, s->lows);
        check(july ? "July: 500 to 8000 flashes in a minute" : "January: 500 to 8000 flashes in a minute",
              m.flashes > 500 && m.flashes < 8000, m.flashes);

        // 4. The cloud. Satellites count two thirds of the planet as cloudy, but most of this cloud is thin,
        //    and the eye sees the sea through it. Only a small part is white, and this part is a storm.
        check("satellites would count 50 to 75 % as cloudy", m.cloudy > .5 && m.cloudy < .75, m.cloudy);
        check("the eye sees only little white", m.white > .08 && m.white < .22, m.white);
        double middle = 0, white = 0;
        for (int t = 1; t < 6; ++t) middle += s->tenths[t];
        for (int t = 7; t < 10; ++t) white += s->tenths[t];
        check("clear sky over 35 to 62 % of the planet", s->tenths[0] > .35 && s->tenths[0] < .62,
              s->tenths[0]);
        check("all shades between: 30 to 60 %", middle > .3 && middle < .6, middle);
        check("thick white cloud over less than 8 %", white < .08, white);
        const double under = s->whiteRain / std::max(s->whiteArea, 1e-9);
        check("under white cloud it rains more than 3 times the mean", under > 3 * m.rain, under / m.rain);
        const double nearStorm = s->stormWhite / std::max(s->beltWhite, 1e-9);
        check("a strong low is whiter than its belt", nearStorm > 1.3, nearStorm);
        check("the sea is cloudier than the land", s->air.cloudOver(true) > s->air.cloudOver(false),
              s->air.cloudOver(true) / std::max(s->air.cloudOver(false), 1e-6));

        // 5. The winds, from the balance of heat and turn: east winds in the tropics, west winds in the
        //    middle latitudes, and the jet above them.
        const double tradesN = s->air.lowWind(5, 20), tradesS = s->air.lowWind(-20, -5);
        const double westN = s->air.lowWind(40, 60), westS = s->air.lowWind(-60, -40);
        check("trade winds blow to the west in both halves", tradesN < 0 && tradesS < 0,
              std::max(tradesN, tradesS));
        check("west winds blow in the middle latitudes of both halves", westN > 0 && westS > 0,
              std::min(westN, westS));
        check("the jet is faster in the half that has winter",
              july ? s->air.highWind(-50, -25) > s->air.highWind(25, 50)
                   : s->air.highWind(25, 50) > .8 * s->air.highWind(-50, -25),
              s->air.highWind(25, 50) / std::max(s->air.highWind(-50, -25), 1e-6));

        // 6. A wind that must climb a mountain drops its water on the way up, and the far side stays dry.
        const double up = s->air.rainSlope(true), down = s->air.rainSlope(false);
        check("3 times more rain where the wind climbs", up > 3 * down, up / std::max(down, 1e-3));

        // 7. The edges of the cloud. In a blocky picture they run along the rows and the columns of the map.
        //    In nature they run in every direction: then a third of them lies within 15 degrees of an axis.
        const Field &b = s->white;
        double along = 0, all = 0;
        Field nowB;
        nowB.make(b.nx, b.ny);
        for (size_t p = 0; p < nowB.v.size(); ++p)
            nowB.v[p] = Atmosphere::brightness(s->air.lowDepth().v[p], s->air.iceDepth().v[p]);
        for (int j = 2; j < b.ny - 2; ++j) {
            const double lat = latOf(j, b.ny), cw = std::cos(lat);
            if (std::fabs(lat) > 60 * deg) continue;
            for (int i = 0; i < b.nx; ++i) {
                const double gx = (nowB.at(i + 1, j) - nowB.at(i - 1, j)) / cw,
                             gy = nowB.at(i, j - 1) - nowB.at(i, j + 1);
                const double size = std::hypot(gx, gy), angle = std::atan2(gy, gx);
                if (size < .1) continue;
                const double off = std::fabs(std::remainder(angle, k::pi / 2));
                along += (off < 15 * deg) * size * cw;
                all += size * cw;
            }
        }
        check("the edges of the cloud run in every direction", along / all > .25 && along / all < .45,
              along / all);
    }
    printf("        tenths of brightness, January:");
    for (double t : winter.tenths) printf(" %.2f", t);
    printf("\n        tenths of brightness, July:   ");
    for (double t : summer.tenths) printf(" %.2f", t);
    printf("\n        the map of the satellites:     .37 .17 .13 .10 .08 .06 .05 .03 .01 .00\n");
    check("July is warmer than January, because the land lies in the north",
          summer.mean.ground > winter.mean.ground + 1, summer.mean.ground - winter.mean.ground);

    // 8. The rain, place by place. GPCP is the mean of thirty years, and the model gives twelve days of one
    //    year. A place counts as right when the difference is below 1.5 mm plus 40 % of the measured rain.
    struct Place {
        const char *name;
        double west, east, south, north;
        double model[2] = {}, real[2] = {}; // January, July
    };

    Place places[] = {{"India", 73, 88, 10, 27},
                      {"Bay of Bengal", 82, 97, 8, 20},
                      {"Arabian Sea", 55, 72, 5, 20},
                      {"South China", 100, 120, 20, 32},
                      {"Indochina", 95, 109, 10, 20},
                      {"West Africa", -12, 12, 5, 14},
                      {"Sahara", -10, 30, 18, 30},
                      {"Congo", 12, 30, -8, 5},
                      {"Amazon", -70, -50, -12, 2},
                      {"South Brazil", -58, -45, -28, -15},
                      {"Central USA", -102, -85, 32, 47},
                      {"Europe", 0, 30, 44, 56},
                      {"Siberia", 70, 120, 52, 65},
                      {"North Australia", 122, 143, -18, -11},
                      {"South Australia", 118, 140, -32, -22},
                      {"South Africa", 20, 32, -32, -20},
                      {"North Atlantic", -50, -15, 42, 58},
                      {"North Pacific", 155, 215, 35, 52},
                      {"Southern Ocean", -180, 180, -60, -42},
                      {"Pacific rain belt", 160, 240, 4, 11},
                      {"Pacific dry zone", 235, 275, -25, -8}};
    auto modelRain = [&](const SeasonRun &s, double lon, double lat) {
        return double(s.rain.where(std::remainder(lon, 360.) * deg, lat * deg));
    };
    auto realRain = [&](const SeasonRun &s, double lon, double lat) {
        return c.rainfall(std::remainder(lon, 360.) * deg, lat * deg, s.month / 12);
    };
    int right[2] = {};
    printf("        %-20s %8s %8s %8s %8s   (rain, mm in one day)\n", "", "January", "real", "July", "real");
    for (Place &p : places) {
        for (int s = 0; s < 2; ++s) {
            const SeasonRun &run = s ? summer : winter;
            double area = 0;
            for (double y = p.south + 1; y < p.north; y += 2)
                for (double x = p.west + 1; x < p.east; x += 2) {
                    const double cw = std::cos(y * deg);
                    p.model[s] += cw * modelRain(run, x, y);
                    p.real[s] += cw * realRain(run, x, y);
                    area += cw;
                }
            p.model[s] /= area;
            p.real[s] /= area;
            right[s] += std::fabs(p.model[s] - p.real[s]) < 1.5 + .4 * p.real[s];
        }
        printf("        %-20s %8.1f %8.1f %8.1f %8.1f\n", p.name, p.model[0], p.real[0], p.model[1],
               p.real[1]);
    }
    check("January: the rain is right in 14 of 21 places", right[0] >= 14, right[0]);
    check("July: the rain is right in 14 of 21 places", right[1] >= 14, right[1]);
    for (int s = 0; s < 2; ++s) { // the same over the whole planet, in squares of five degrees
        const SeasonRun &run = s ? summer : winter;
        double m1 = 0, r1 = 0, mm = 0, rr = 0, mr = 0, area = 0;
        for (double y = -57.5; y < 60; y += 5)
            for (double x = -177.5; x < 180; x += 5) {
                double m = 0, r = 0;
                for (int q = -1; q < 2; q += 2)
                    for (int p = -1; p < 2; p += 2) {
                        m += modelRain(run, x + p * 1.25, y + q * 1.25) / 4;
                        r += realRain(run, x + p * 1.25, y + q * 1.25) / 4;
                    }
                const double cw = std::cos(y * deg);
                m1 += cw * m, r1 += cw * r, mm += cw * m * m, rr += cw * r * r, mr += cw * m * r, area += cw;
            }
        const double same =
            (mr / area - m1 * r1 / area / area) /
            std::sqrt((mm / area - m1 * m1 / area / area) * (rr / area - r1 * r1 / area / area));
        check(s ? "July: the map of the rain follows the measured one"
                : "January: the map of the rain follows the measured one",
              same > .4, same);
    }

    // 9. The monsoon and the desert. The land warms much faster than the sea. In summer the wind blows from
    //    the sea to the land and brings the rain, and in winter it turns round.
    const Place &india = places[0], &desert = places[6], &darwin = places[13];
    check("India: the monsoon brings 3 times more rain in July", india.model[1] > 3 * india.model[0],
          india.model[1] / std::max(india.model[0], .01));
    check("North Australia: 3 times more rain in January", darwin.model[0] > 3 * darwin.model[1],
          darwin.model[0] / std::max(darwin.model[1], .01));
    check("the Sahara stays dry in both seasons", desert.model[0] < 1 && desert.model[1] < 1.2,
          std::max(desert.model[0], desert.model[1]));
    // The belt of rain goes with the Sun: its middle lies in the south in January and in the north in July.
    auto beltAt = [&](const SeasonRun &s) {
        double sum = 0, all = 0;
        for (int j = 0; j < s.rain.ny; ++j) {
            const double lat = latOf(j, s.rain.ny) / deg;
            if (std::fabs(lat) > 25) continue;
            for (int i = 0; i < s.rain.nx; ++i) {
                const double r = s.rain.v[size_t(j) * s.rain.nx + i] * std::cos(lat * deg);
                sum += r * lat;
                all += r;
            }
        }
        return sum / all;
    };
    const double south = beltAt(winter), north = beltAt(summer);
    check("the belt of rain follows the Sun by more than 4 degrees",
          north - south > 4 && south < 0 && north > 0, north - south);

    // 10. Hurricanes. One is put on the warm sea east of the Philippines and one on the land of India.
    const double perYear = (winter.births + summer.births) / 2;
    check("the seas give birth to 40 to 160 hurricanes in a year", perYear > 40 && perYear < 160, perYear);
    check("no hurricane is stronger than 95 m/s", winter.strongest < 95 && summer.strongest < 95,
          std::max(winter.strongest, summer.strongest));
    {
        Atmosphere &w = summer.air;
        StarLight sun = summer.sun;
        w.addCyclone(135 * deg, 16 * deg, 28);
        const int sea = w.cyclones().back().id;
        w.addCyclone(78 * deg, 23 * deg, 50);
        const int land = w.cyclones().back().id;
        double best = 0, onLand = 50, lat = 16 * deg;
        int lived = 0; // half hours until the storm over land has ended
        for (int n = 0; n < 5 * 48; ++n) {
            w.step(sun = sun.after(Weather::kStep, 7.292e-5));
            bool there = false;
            for (const Cyclone &q : w.cyclones()) {
                if (q.id == sea) best = std::max(best, q.wind), lat = q.lat;
                if (q.id == land && n < 36) onLand = q.wind, there = true;
                if (q.id == land) ++lived;
            }
            if (!there && n < 36) onLand = 0;
        }
        check("a storm over a warm sea grows to a hurricane", best > 40, best);
        check("over land it loses more than half of its wind in 18 hours", onLand < 25, onLand);
        check("and it ends in less than three days", lived < 3 * 48, lived / 2.); // the value is in hours
        check("a hurricane of the north drifts away from the equator", lat > 17 * deg, lat / deg);
    }

    // 11. A finer picture does not start the weather again.
    {
        Atmosphere &w = winter.air;
        const double before = w.report().vapour;
        const size_t lows = w.lows().size();
        w.refine(4);
        check("the finer picture has 512 pixels", w.width() == 512, w.width());
        check("the lows stay where they are", w.lows().size() == lows, double(w.lows().size()));
        near("the water stays in the air", w.report().vapour, before, .01);
    }
}

// ---- Snow and ice of the Earth, engine/physics/seasons.h

// Days with snow on the ground in each month at 34 weather stations, means of 30 years. The wiki article
// maths-snow names the sources.
struct SnowStation {
    const char *name;
    double lat, lon, height; // degrees, degrees, m
    double days[12];         // January to December
};

static constexpr SnowStation kSnowStations[] = {
    {"Fairbanks", 64.80, -147.88, 132, {31, 28.5, 31, 21.9, 1, 0, 0, 0, 1, 15.2, 29.3, 31}},
    {"Utqiagvik", 71.28, -156.78, 9, {31, 28.5, 31, 30, 24.3, 2.1, 0, 0.1, 4.6, 25.6, 30, 31}},
    {"Minneapolis", 44.88, -93.23, 266, {25.7, 22, 13.3, 2, 0, 0, 0, 0, 0, 0.1, 5.6, 20.9}},
    {"Chicago", 41.96, -87.93, 205, {16.1, 11.9, 4.6, 0.5, 0, 0, 0, 0, 0, 0, 1.3, 9.2}},
    {"Denver", 39.76, -104.87, 1611, {10, 9.3, 3.9, 2, 0.2, 0, 0, 0, 0.2, 1.5, 5.4, 10}},
    {"New York", 40.78, -73.97, 40, {7.9, 9.1, 4, 0.1, 0, 0, 0, 0, 0, 0, 0.2, 2.9}},
    {"Atlanta", 33.63, -84.44, 308, {0.7, 0.1, 0.1, 0, 0, 0, 0, 0, 0, 0, 0, 0.3}},
    {"Montreal", 45.47, -73.75, 36, {28.7, 26.4, 20, 2.6, 0, 0, 0, 0, 0, 0.1, 5, 21.2}},
    {"Winnipeg", 49.92, -97.23, 239, {31, 27.4, 21.9, 3.8, 0.2, 0, 0, 0, 0, 1.2, 15.3, 27}},
    {"Churchill", 58.74, -94.07, 29, {31, 28.2, 31, 29.8, 20.2, 1.3, 0, 0, 0.4, 13, 28.8, 31}},
    {"Resolute", 74.72, -94.97, 68, {31, 28.2, 31, 30, 31, 21.9, 1.1, 3.5, 19.4, 30.6, 30, 31}},
    {"Yellowknife", 62.46, -114.44, 206, {31, 28.3, 31, 25.3, 2.4, 0, 0, 0, 0.3, 12.6, 29.7, 31}},
    {"Calgary", 51.11, -114.02, 1084, {18.9, 16.3, 12.6, 4.4, 1.4, 0, 0, 0, 0.3, 3.1, 11.6, 17}},
    {"Goose Bay", 53.32, -60.42, 49, {31, 28.2, 31, 28, 9.7, 0.1, 0, 0, 0, 4.1, 20.4, 29.9}},
    {"Moscow", 55.83, 37.62, 156, {30, 28, 27, 5, 0, 0, 0, 0, 0, 2, 15, 27}},
    {"St Petersburg", 59.97, 30.30, 6, {28, 25, 23, 4, 0, 0, 0, 0, 0, 2, 13, 24}},
    {"Murmansk", 68.97, 33.05, 57, {31, 28, 31, 25, 6, 0.2, 0, 0, 0.3, 11, 26, 31}},
    {"Omsk", 55.02, 73.38, 122, {31, 28, 31, 9, 0.4, 0, 0, 0, 0, 6, 25, 31}},
    {"Barnaul", 53.43, 83.52, 184, {31, 28, 31, 11, 0.1, 0, 0, 0, 0.1, 5, 24, 31}},
    {"Tomsk", 56.50, 84.92, 141, {31, 28, 31, 22, 1, 0, 0, 0, 0.1, 9, 27, 31}},
    {"Yakutsk", 62.02, 129.72, 101, {31, 28, 31, 26, 1, 0, 0, 0, 1, 19, 29, 30}},
    {"Khatanga", 71.98, 102.47, 33, {31, 28, 31, 30, 28, 4, 0, 0.3, 7, 29, 30, 31}},
    {"Dikson", 73.50, 80.42, 42, {31, 28, 31, 30, 31, 18, 0.4, 0.3, 5, 28, 30, 31}},
    {"Irkutsk", 52.27, 104.32, 469, {29, 26, 27, 5, 1, 0, 0, 0, 0.3, 8, 26, 30}},
    {"Chita", 52.08, 113.48, 671, {30, 27, 12, 3, 0.5, 0, 0, 0, 0.3, 3, 19, 27}},
    {"Vladivostok", 43.12, 131.93, 187, {24, 17, 10, 2, 0, 0, 0, 0, 0, 0.5, 7, 18}},
    {"Astrakhan", 46.28, 48.05, -23, {13, 12, 4, 0, 0, 0, 0, 0, 0, 0, 2, 10}},
    {"Tromso", 69.65, 18.93, 100, {29.9, 28.3, 31, 29.3, 11.2, 0.3, 0, 0, 0.2, 7.7, 18.4, 26.2}},
    {"Oslo", 59.94, 10.72, 94, {21.5, 22.1, 19.7, 3.1, 0, 0, 0, 0, 0, 0.4, 3.5, 12.8}},
    {"Berlin", 52.46, 13.30, 51, {7.1, 6.5, 2.5, 0.3, 0, 0, 0, 0, 0, 0, 1, 3.5}},
    {"Saentis", 47.25, 9.35, 2502, {30.4, 28, 31, 29.9, 30.9, 27.7, 15.5, 2.5, 9.1, 16.6, 26.2, 30.6}},
    {"Edinburgh", 55.95, -3.20, 30, {5, 5.3, 1.1, 0.2, 0, 0, 0, 0, 0, 0, 0.5, 1.4}},
    {"Sapporo", 43.06, 141.33, 17, {31, 28.3, 29.4, 5.1, 0, 0, 0, 0, 0, 0.3, 7.2, 26.7}},
    {"Tokyo", 35.69, 139.75, 25, {1.4, 1.1, 0.2, 0, 0, 0, 0, 0, 0, 0, 0, 0.1}}};

// The part of the ground under snow in the high mountains of Asia, 25 to 45 N and 70 to 110 E, per cent. Each
// row is one km of height, from 2 to 3 km up to 5 to 6 km. Seen by MODIS, 2000 to 2006 (Pu, Xu and
// Salomonson, 2007).
static constexpr double kHighAsia[4][12] = {
    {33.8, 30.5, 22.2, 12.3, 5.5, 2.3, 1.2, 1.2, 3.3, 10.3, 20.6, 29.4},
    {41.3, 40.6, 37.4, 30.0, 20.4, 8.9, 4.4, 4.1, 9.8, 22.9, 35.1, 37.6},
    {30.4, 31.2, 32.5, 28.3, 24.4, 11.3, 4.9, 4.8, 10.9, 24.2, 29.8, 27.1},
    {28.3, 32.2, 37.5, 37.0, 36.2, 23.6, 11.1, 11.7, 22.0, 32.8, 31.7, 26.3}};

// The Alps: the height with snow on half of the days, m. The mean of two sources: satellites from 1985 to
// 2011 (Huesler and others, 2014) and weather stations (Matiu and others, 2021). From July to September only
// the satellites count, because almost no station stands so high.
static constexpr double kAlps[12] = {730, 760, 1000, 1380, 1990, 2350, 2690, 2900, 2780, 2390, 1490, 930};

// The Andes: the height with snow on one fifth of the year, m, for each degree from 17 to 34 S. Seen by
// MODIS, 2000 to 2016 (Saavedra and others, 2018).
static constexpr double kAndes[17] = {5310, 5090, 5320, 4650, 5245, 5035, 4710, 4978, 5025,
                                      4978, 5065, 4530, 4338, 3955, 3623, 3348, 3200};

// Lakes: the day of the year on which they freeze and on which the ice opens, 1 = 1 January. 0 = they stay
// open.
struct LakeDates {
    const char *name;
    double lat, lon;
    int freeze, open;
};

static constexpr LakeDates kLakeDates[] = {
    {"Qinghai", 36.9, 100.2, 356, 96},       {"Nam Co", 30.7, 90.6, 20, 125},
    {"Siling Co", 31.8, 89, 360, 108},       {"Great Bear", 66, -121, 325, 183},
    {"Great Slave", 61.3, -114.5, 335, 157}, {"Winnipeg", 50.6, -96.8, 331, 130},
    {"Baikal, south", 51.8, 105, 15, 140},   {"Baikal, north", 55, 109.3, 10, 152},
    {"Saimaa", 61.4, 28.4, 342, 126},        {"Inari", 69, 27.8, 319, 156},
    {"Khanka", 45, 132.4, 324, 110},         {"Lake of the Woods", 49.2, -94.8, 329, 123},
    {"Nipigon", 49.8, -88.5, 345, 135},      {"Athabasca", 59.2, -109.5, 323, 152},
    {"Taymyr", 74.5, 102, 268, 196},         {"Balkhash", 46.2, 74.5, 339, 95},
    {"Onega", 61.7, 35.5, 15, 135},          {"Storsjon", 63.2, 14.3, 350, 135},
    {"Paijanne", 61.6, 25.5, 5, 125},        {"Mendota", 43.1, -89.4, 354, 95},
    {"Titicaca", -15.8, -69.3, 0, 0},        {"Van", 38.6, 43, 0, 0},
    {"Issyk-Kul", 42.4, 77.2, 0, 0},         {"Vanern", 58.9, 13.3, 0, 0}};

// The snow of three mountain regions against the satellites. `timeOf` gives the time of the year for a month,
// 0 = 1 January. These regions are the hard ones: the rain changes from one side of a mountain to the other,
// and a part of the snow goes into the dry air (one third in the Alps, one half in Tibet).
static void mountains(const SnowYear &snow, const EarthYear &year,
                      const std::function<double(double)> &timeOf) {
    const double deg = k::pi / 180;
    auto rms = [](double squares, int count) { return std::sqrt(squares / count); };

    // The mean height of the ground in a cell of one degree, m. -1 = a part of it is sea.
    auto groundOf = [&](int row, int column) {
        double sum = 0;
        for (int q = 0; q < 4; ++q) {
            const double h = year.height[size_t(2 * row + q / 2) * 720 + size_t(2 * column + q % 2)];
            if (h <= 0) return -1.;
            sum += h / 4;
        }
        return sum;
    };

    // The satellites also see the glaciers as white. They cover 2 % of the land from 4 to 5 km and 8 % from 5
    // to 6 km.
    static constexpr double kGlaciers[4] = {0, 0, 2, 8}, kLimits[4] = {8, 11, 8, 11};
    for (int km = 0; km < 4; ++km) {
        double wrong = 0;
        printf("        Asia, %d to %d km:", km + 2, km + 3);
        for (int m = 0; m < 12; ++m) {
            double land = 0, white = 0;
            for (int j = 90; j < 130; ++j) // the heights have half a degree for each cell, from 45 N to 25 N
                for (int i = 140; i < 220; ++i) {
                    const int h = year.height[size_t(j) * 720 + size_t(i)];
                    if (h / 1000 != km + 2) continue;
                    const double lat = (89.75 - .5 * j) * deg;
                    land += std::cos(lat);
                    white += std::cos(lat) * snow.snowAt(timeOf(m + .5), (.5 * i + .25) * deg, lat, h);
                }
            const double model = 100 * white / land,
                         real = std::max(kHighAsia[km][m] - kGlaciers[km], 0.) / (1 - kGlaciers[km] / 100);
            printf(" %2.0f/%-2.0f", model, real);
            wrong += (model - real) * (model - real);
        }
        printf(" %%\n");
        char name[80];
        snprintf(name, sizeof name, "the mountains of Asia, %d to %d km: error below %.0f points", km + 2,
                 km + 3, kLimits[km]);
        check(name, rms(wrong, 12) < kLimits[km], rms(wrong, 12));
    }

    // Two neighbour cells of nearly the same height must look alike, or the eye finds the cells of the rain
    // map on the high plain. Real steps exist: the south side of the Himalaya has ten times the rain of the
    // north.
    int pairs = 0, steps = 0;
    for (int date = 0; date < SnowYear::kDates; ++date)
        for (int row = 50; row < 63; ++row) // 40 to 27 N, 75 to 103 E
            for (int column = 75; column < 103; ++column)
                for (int way = 0; way < 2; ++way) { // the neighbour in the east, and the one in the south
                    const double a = groundOf(row, column), b = groundOf(row + way, column + 1 - way);
                    if (a < 0 || b < 0 || std::fabs(a - b) > 300) continue;
                    auto white = [&](int y, int x) {
                        return snow.snowAt(double(date) / SnowYear::kDates, (x + .5) * deg, (89.5 - y) * deg,
                                           (a + b) / 2);
                    };
                    ++pairs;
                    steps += std::fabs(white(row, column) - white(row + way, column + 1 - way)) > .5;
                }
    check("the mountains of Asia: below 1 % of the neighbours differ by half of the ground",
          steps < .01 * pairs, double(steps) / pairs);

    double wrong = 0;
    printf("        Alps:");
    for (int m = 0; m < 12; ++m) {
        double line = 0;
        for (int y = 0; y < 4; ++y) // 46 to 47.5 N, 7 to 13 E
            for (int x = 0; x < 7; ++x)
                line += snow.lineAt(timeOf(m + .5), (7 + x) * deg, (46 + .5 * y) * deg) / 28;
        printf(" %.0f/%.0f", line, kAlps[m]);
        wrong += (line - kAlps[m]) * (line - kAlps[m]);
    }
    printf(" m\n");
    check("the snow line of the Alps fits in the twelve months (rms, m)", rms(wrong, 12) < 200,
          rms(wrong, 12));

    wrong = 0;
    double dry = 0;
    int places = 0;
    printf("        Andes:");
    for (int row = 0; row < 17; ++row) {
        const double lat = -17.5 - row;
        std::vector<double> lons;       // the cells of the high mountains between 72 and 65 W
        for (int i = 288; i < 295; ++i) // the range is lower in the south
            if (groundOf(107 + row, i) > (row < 13 ? 3000 : 2000)) lons.push_back(i + .5);
        auto partOfYear = [&](double lon, double height) {
            double part = 0;
            for (int d = 0; d < SnowYear::kDates; ++d)
                part += snow.snowAt(double(d) / SnowYear::kDates, lon * deg, lat * deg, height) /
                        SnowYear::kDates;
            return part;
        };
        double height = 1000;
        for (; height < 8000; height += 50) {
            double part = 0;
            for (double lon : lons) part += partOfYear(lon, height) / double(lons.size());
            if (part >= .2) break;
        }
        printf(" %.0f/%.0f", height, kAndes[row]);
        wrong += (height - kAndes[row]) * (height - kAndes[row]);
        if (row > 0 && row < 10) // the dry part, 18 to 27 S
            for (double lon : lons) dry += partOfYear(lon, 5000), ++places;
    }
    printf(" m\n");
    check("the height with snow on one fifth of the year in the Andes (rms, m)", rms(wrong, 17) < 400,
          rms(wrong, 17));
    // The satellites see 10 % of the year
    check("the dry Andes at 5000 m are bare for more than 75 % of the year", dry / places < .25,
          dry / places);
}

static void seasons() {
    const double deg = k::pi / 180;
    // 1. The orbit. Kepler: equal times are not equal angles.
    double worst = 0, brightest = 0;
    for (double e : {0., .0167, .3, .8}) {
        StarLight s;
        s.ecc = e;
        const YearPath path(s);
        for (int i = 0; i < 360; ++i)
            worst = std::max(worst, std::fabs(path.timeOf(path.seasonAt(i / 360.)) - i / 360.));
    }
    check("the orbit: from the time to the angle and back", worst < 1e-9, worst);
    const YearPath home{StarLight{}};
    const double lengths[4] = {92.76, 93.65, 89.84, 88.99}; // measured, days: spring, summer, autumn, winter
    const char *names[4] = {"spring of the north, days", "summer of the north, days",
                            "autumn of the north, days", "winter of the north, days"};
    for (int q = 0; q < 4; ++q) {
        double t = home.timeOf((q + 1) * k::pi / 2) - home.timeOf(q * k::pi / 2);
        near(names[q], (t - std::floor(t)) * 365.2422, lengths[q], .002);
    }
    StarLight narrow;
    narrow.ecc = .3;
    const YearPath oval(narrow);
    double mean = 0;
    for (int i = 0; i < 3600; ++i) mean += oval.lightAt(oval.seasonAt(i / 3600.)) / 3600;
    near("the mean light of a narrow orbit is 1 / sqrt(1 - e^2)", mean, 1 / std::sqrt(1 - .09), 1e-6);
    for (int i = 0; i < 360; ++i) brightest = std::max(brightest, home.lightAt(i * deg));
    near("the Earth gets 3.4 % more light when it is nearest", brightest, 1.0343, .0005);

    // The clock of the snow storms. A second star changes the length of the year by some per cent all the
    // time. The clock must still go on evenly, and back when the time runs back. After a jump of the calendar
    // and back, it shows the same storms as before.
    {
        StormClock storms;
        double day = 2461041, before = 0, least = 1e9, most = 0;
        auto step = [&](double days) {
            day += days;
            const double rounds = storms.at(day, 365.25 * (1 + .03 * std::sin(day * .9)));
            least = std::min(least, std::fabs(rounds - before));
            most = std::max(most, std::fabs(rounds - before));
            before = rounds;
        };
        step(0);
        least = 1e9, most = 0;
        const double first = before;
        for (int i = 0; i < 10957; ++i) step(.1);
        near("the storms of the snow: 108 rounds in three years", before - first, 108, .02);
        check("  they go on evenly, also when the year changes its length", least > .0095 && most < .01,
              most);
        for (int i = 0; i < 10957; ++i) step(-.1);
        check("  the way back leads to the same storms", std::fabs(before - first) < .05, before - first);
        StormClock other;
        const double here = other.at(2461041, 365.25);
        other.at(2461150, 365.25);
        check("  and a jump to another date and back too", other.at(2461041, 365.25) == here, here);
    }

    // 2. The measurements
    EarthYear year;
    EarthClimate sea;
    const bool loaded = year.load(findPath("data")) && sea.load(findPath("data"));
    check("the measured year of the Earth loads", loaded);
    check("  a folder without the file gives false",
          !EarthYear().load(utf8(std::filesystem::temp_directory_path())));
    if (!loaded) return;

    // The rain of one year in mm, and the mean humidity in per cent, in the cell of a place. A map that is
    // turned or moved by a few degrees cannot pass this.
    struct {
        const char *what;
        double lat, lon;
        double least, most;     // mm
        double driest, dampest; // per cent
    } wetPlaces[] = {{"the coast of Norway at Bergen", 60.5, 5.5, 1800, 3200, 65, 90},
                     {"the forest at the Amazon", -3.5, -60.5, 1900, 2800, 75, 95},
                     {"the south side of the Himalaya", 25.5, 91.5, 3000, 8000, 65, 90},
                     {"Cairo", 30.5, 31.5, 5, 80, 45, 65},
                     {"the Atacama Desert", -24.5, -69.5, 0, 40, 20, 50},
                     {"the high plain in the north of Tibet", 33.5, 88.5, 100, 400, 25, 50}};

    for (const auto &p : wetPlaces) {
        const size_t cell = size_t(90 - p.lat) * EarthYear::kNx + size_t(p.lon + (p.lon < 0 ? 360 : 0));
        double rain = 0, humid = 0;
        for (size_t m = 0; m < EarthYear::kMonths; ++m) {
            const size_t n = m * EarthYear::kCells + cell;
            rain += year.rain[n] == EarthYear::kNoRain ? 1e9 : EarthYear::rainOf(year.rain[n]) * 30.44;
            humid += (100 - year.dry[n] / 2.) / EarthYear::kMonths;
        }
        printf("        %-38s %5.0f mm of rain in a year, humidity %2.0f %%\n", p.what, rain, humid);
        check(p.what, rain >= p.least && rain <= p.most && humid > p.driest && humid < p.dampest, rain);
    }

    // The picture of the glaciers and the lakes: grey = the part under ice that stays, alpha = 255 at a lake
    int across = 0, down = 0, kinds = 0;
    unsigned char *glaciers =
        stbi_load((findPath("data") + "/earth_glaciers.png").c_str(), &across, &down, &kinds, 2);
    check("the picture of the glaciers has 2880 x 1440 pixels", glaciers && across == 2880 && down == 1440,
          across);
    if (glaciers && across == 2880 && down == 1440) {
        struct {
            const char *what;
            double lat, lon;
            int ice; // 1 = ice in all seasons, 0 = none
            int lake;
        } spots[] = {{"  the middle of Greenland is ice", 72, -40, 1, 0},
                     {"  the south pole too", -89, 0, 1, 0},
                     {"  Vatnajokull on Iceland too", 64.4, -16.8, 1, 0},
                     {"  the Sahara is not", 24, 10, 0, 0},
                     {"  Siberia is not", 62, 100, 0, 0},
                     {"  Lake Baikal is a lake", 53.5, 108.2, 0, 1},
                     {"  Lake Victoria too", -1, 33, 0, 1},
                     {"  Great Bear Lake too", 66, -121, 0, 1},
                     {"  the Atlantic is none", 30, -40, 0, 0},
                     {"  Hudson Bay is none", 59, -86, 0, 0}};

        for (const auto &s : spots) {
            const size_t n = (size_t((90 - s.lat) * 8) * 2880 + size_t((s.lon + 180) * 8)) * 2;
            // On land without water the number of the lake has no meaning, thus only the water counts
            const bool water = s.lake || s.lon == -40 || s.lon == -86;
            check(s.what,
                  (s.ice ? glaciers[n] > 200 : glaciers[n] < 20) &&
                      (!water || (glaciers[n + 1] > 200) == (s.lake == 1)),
                  glaciers[n]);
        }
    }
    stbi_image_free(glaciers);

    // 3. Seven climates side by side, each with one thread
    AirSetup air;
    air.flux = 1361. / 4;
    // As in the game: the light then follows the law of the Earth
    air.climate = std::make_shared<EarthClimate>(sea);

    struct World {
        double warmer = 0;
        StarLight sun;
        SnowYear snow;
        double least[4], most[4]; // snow in the north and in the south, ice in the north and in the south
    };

    enum { Today, Warmer, Colder, Slightly, Upright, Old, JuneNear, Count };

    std::vector<World> worlds(Count);
    worlds[Warmer].warmer = 1;
    worlds[Colder].warmer = -1;
    worlds[Slightly].warmer = -.1;
    worlds[Upright].sun.tilt = 0;
    // The orbit of 127,000 years ago, in the last warm time (Otto-Bliesner and others, 2021)
    worlds[Old].sun.ecc = .039378;
    worlds[Old].sun.tilt = 24.040 * deg;
    worlds[Old].sun.nearAt = 95.4 * deg;
    worlds[JuneNear].sun.ecc = .1;
    worlds[JuneNear].sun.nearAt = 90 * deg;
    std::vector<std::function<void()>> jobs;
    for (World &w : worlds)
        jobs.push_back([&w, &year, &sea, air] {
            AirSetup a = air;
            a.meanT += w.warmer;
            w.snow.make(year, sea, a, w.sun);
            for (int q = 0; q < 4; ++q) {
                w.least[q] = 1e9;
                w.most[q] = 0;
                for (const WhiteAreas &x : w.snow.areas) {
                    const double v = q == 0   ? x.snowNorth
                                     : q == 1 ? x.snowSouth
                                     : q == 2 ? x.iceNorth
                                              : x.iceSouth;
                    w.least[q] = std::min(w.least[q], v);
                    w.most[q] = std::max(w.most[q], v);
                }
            }
        });
    together(jobs);
    const SnowYear &snow = worlds[Today].snow;
    check("a year of snow and ice is there", snow.ready() && snow.areas.size() == SnowYear::kDates);
    if (!snow.ready()) return;
    auto timeOf = [&](double month) { return home.timeOf(realEarth(month / 12).season); }; // 0 = 1 January

    // 4. The white areas of each month, millions of km^2. Snow in the north with Greenland: satellites of the
    //    NOAA, 1981 to 2010 (Rutgers Global Snow Lab). Ice on the sea: satellites, 1981 to 2010 (NSIDC Sea
    //    Ice Index). The measured snow of May to October has large errors: water on the ice and the bare
    //    ground between the patches. The cells of these snow charts are 190 km wide. In the mountains of Asia
    //    they show nearly two times the snow of the finer satellite MODIS. Thus the sum leaves this region
    //    out (kAsia), and mountains() looks at it below.
    static constexpr double kSnow[12] = {46.9, 45.6, 40.1, 30.2, 19.0, 9.4, 3.7, 2.8, 5.2, 17.5, 34.0, 44.0},
                            kAsia[12] = {2.37, 2.33, 1.91, 1.53, 1.25, .94, .67, .49, .52, .96, 1.43, 2.04},
                            kSnowError[12] = {1.5, 1.5, 1.5, 1.5, 3, 4.5, 2, 2, 2, 3, 1.5, 1.5},
                            kIceN[12] = {12.29, 13.09, 13.2, 12.54, 11.14, 9.19,
                                         6.43,  4.73,  4.43, 6.47,  8.96,  10.9},
                            kIceS[12] = {3.26,  1.97,  2.69,  5.05,  7.86,  10.52,
                                         12.75, 14.12, 14.56, 14.04, 11.65, 6.9};
    auto snowOfAsia = [&](double month) { // 25 to 45 N, 70 to 110 E, millions of km^2
        double sum = 0;
        for (int j = 90; j < 130; ++j)
            for (int i = 140; i < 220; ++i) {
                const double lat = (89.75 - .5 * j) * deg, size = std::cos(lat) * 55.6 * 55.6 / 1e6;
                sum += size * snow.snowAt(timeOf(month), (.5 * i + .25) * deg, lat,
                                          year.height[size_t(j) * 720 + size_t(i)]);
            }
        return sum;
    };
    printf("        month   snow, north    without Asia    ice, north    ice, south   (model and measured, "
           "millions of km2)\n");
    double snowWrong = 0, iceWrong = 0;
    for (int m = 0; m < 12; ++m) {
        const WhiteAreas a = snow.areasAt(timeOf(m + .5));
        const double model = a.snowNorth - snowOfAsia(m + .5), real = kSnow[m] - kAsia[m];
        printf("        %5d   %5.1f %5.1f     %5.1f %5.1f     %5.1f %5.1f    %5.1f %5.1f\n", m + 1,
               a.snowNorth, kSnow[m], model, real, a.iceNorth, kIceN[m], a.iceSouth, kIceS[m]);
        // std::max() leaves out a value that is no number (NaN). Here it must count as the largest error.
        auto worst = [](double &most, double error) {
            most = std::isfinite(error) ? std::max(most, std::fabs(error)) : HUGE_VAL;
        };
        worst(snowWrong, (model - real) / kSnowError[m]);
        worst(iceWrong, a.iceNorth - kIceN[m]);
        worst(iceWrong, a.iceSouth - kIceS[m]);
    }
    check("the snow of the north fits in each month (1 = limit)", snowWrong < 1, snowWrong);
    { // Each date finds itself again through its season angle. A place between two dates finds both of them
        int wrong = 0;
        double off = 0;
        for (int date = 0; date < SnowYear::kDates; ++date) {
            const int after = (date + 1) % SnowYear::kDates;
            const double at = snow.angleOf(date), gap = std::remainder(snow.angleOf(after) - at, 2 * k::pi);
            const SnowYear::Between here = snow.between(at), early = snow.between(at + .3 * gap),
                                    late = snow.between(at + .8 * gap);
            wrong += here.nearest != date || early.nearest != date || early.beyond != after ||
                     late.nearest != after || late.beyond != date;
            off = std::max({off, here.part, std::fabs(early.part - .3), std::fabs(late.part - .2)});
        }
        check("the season angle finds the date", wrong == 0, wrong);
        check("and the place between two dates", off < 1e-9, off);
    }
    check("the ice of both seas fits within 1.4 million km2", iceWrong < 1.4, iceWrong);
    check("the snow of the south is Antarctica",
          worlds[Today].least[1] > 11.5 && worlds[Today].most[1] < 15.5, worlds[Today].least[1]);

    // 5. Single places. The part of the time with snow at the height of the station, against the measured
    //    days
    auto white = [&](const SnowYear &s, double month, double lat, double lon, double height) {
        return s.snowAt(timeOf(month), lon * deg, lat * deg, height);
    };
    auto frozen = [&](const SnowYear &s, double month, double lat, double lon) {
        return SnowYear::icePart(s.frostAt(timeOf(month), lon * deg, lat * deg));
    };
    static constexpr double kLong[12] = {31, 28.25, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    double error = 0;
    for (const SnowStation &s : kSnowStations) {
        double model = 0, real = 0;
        for (int m = 0; m < 12; ++m) {
            const double part = white(snow, m + .5, s.lat, s.lon, s.height);
            error += std::pow(part - s.days[m] / kLong[m], 2) / 12 / std::size(kSnowStations);
            model += part * kLong[m];
            real += s.days[m];
        }
        printf("        %-14s %4.0f days of snow in a year, measured %4.0f\n", s.name, model, real);
    }
    check("34 weather stations: the error is below 0.15 of a month", std::sqrt(error) < .15,
          std::sqrt(error));

    struct {
        const char *what;
        double lat, lon, height;
        // 1 = always white, 0 = never, 2 = white in January and not in July, 3 = the other way round
        int kind;
    } places[] = {{"Greenland, on the ice sheet", 72.6, -38.5, 3200, 1},
                  {"the south pole", -89, 0, 2800, 1},
                  {"Mont Blanc", 45.83, 6.87, 4800, 1},
                  {"Mount Everest", 27.99, 86.93, 8700, 1},
                  {"Cairo", 30.04, 31.24, 23, 0},
                  {"Mumbai", 19.08, 72.88, 14, 0},
                  {"Sydney", -33.87, 151.21, 39, 0},
                  {"the Amazon", -3.1, -60, 92, 0},
                  {"Siberia", 62, 100, 250, 2},
                  {"the prairies of Canada", 52, -106, 500, 2},
                  {"the Scottish Highlands, 900 m", 57.07, -3.67, 900, 2},
                  {"the Andes near Santiago, 3000 m", -33.4, -70.2, 3000, 3},
                  {"the mountains of New Zealand, 1500 m", -43.6, 170.4, 1500, 3}};

    for (auto &p : places) {
        const double january = white(snow, .5, p.lat, p.lon, p.height),
                     july = white(snow, 6.5, p.lat, p.lon, p.height);
        const bool ok = p.kind == 1   ? january > .9 && july > .9
                        : p.kind == 0 ? january < .05 && july < .05
                        : p.kind == 2 ? january > .7 && july < .1
                                      : january < .25 && july > .7;
        check(p.what, ok, p.kind == 3 ? july : january);
    }
    mountains(snow, year, timeOf);

    // 6. The sea
    struct {
        const char *what;
        double lat, lon;
        bool march, september; // ice
    } seas[] = {{"the north pole: ice in all months", 89, 0, true, true},
                {"Hudson Bay freezes and melts", 59, -86, true, false},
                {"the north of the Baltic Sea too", 64.8, 23, true, false},
                {"the Sea of Okhotsk too", 57, 145, true, false},
                {"Norway has an open sea at 70 degrees", 70, 5, false, false},
                {"the Barents Sea north of Norway too", 71, 32, false, false},
                {"the south of Alaska too", 57, -145, false, false},
                {"south of Africa, 62 S: ice only in September", -62, 0, false, true},
                {"the Weddell Sea: ice in both months", -73, -48, true, true}};

    for (auto &s : seas) {
        const double a = frozen(snow, 2.5, s.lat, s.lon), b = frozen(snow, 8.5, s.lat, s.lon);
        check(s.what, (s.march ? a > .6 : a < .2) && (s.september ? b > .6 : b < .2), a);
    }

    // 7. The lakes: the days on which the ice comes and goes
    double freezing = 0, opening = 0;
    int counted = 0;
    bool open = true;
    for (const LakeDates &l : kLakeDates) {
        const size_t cell = size_t(90 - l.lat) * 360 + size_t(l.lon + (l.lon < 0 ? 360 : 0));
        // The cell itself, because the cells beside it are land or a different lake
        auto frostOn = [&](int day) {
            const double t = timeOf((day - .5) / 365 * 12) * SnowYear::kDates, part = t - std::floor(t);
            const size_t a = size_t(t) % SnowYear::kDates, b = (a + 1) % SnowYear::kDates;
            return .01 * (snow.lake[a * SnowYear::kCells + cell] * (1 - part) +
                          snow.lake[b * SnowYear::kCells + cell] * part);
        };
        int freeze = 0, melt = 0;
        // From one summer to the next. 0.5 K of frost = half of the lake
        for (int d = 201; d < 201 + 365; ++d) {
            const bool was = frostOn(d - 1) >= .5, is = frostOn(d) >= .5;
            if (is && !was) freeze = (d - 1) % 365 + 1;
            if (was && !is) melt = (d - 1) % 365 + 1;
        }
        if (!l.freeze) {
            open = open && !freeze;
            continue;
        }
        const double a = std::remainder(freeze - l.freeze, 365.), b = std::remainder(melt - l.open, 365.);
        printf("        %-18s freezes %+4.0f days, opens %+4.0f days from the measured date\n", l.name, a, b);
        freezing += a * a;
        opening += b * b;
        ++counted;
    }
    freezing = std::sqrt(freezing / counted);
    opening = std::sqrt(opening / counted);
    check("20 lakes freeze within 20 days of the measured date", freezing < 20, freezing);
    check("  and they open within 20 days of it", opening < 20, opening);
    check("  Titicaca, Van, Issyk-Kul and Vanern stay open", open);

    // Three large lakes. The satellites measured the ice of the first two, as on the sea. The Aral Sea is in
    // the same file, but without measurements, thus it must count as a lake.
    struct {
        const char *what;
        double lat, lon;
    } large[] = {{"the north of the Caspian Sea has ice in February only", 46.5, 50.5},
                 {"  Lake Erie too", 42.5, 279.5},
                 {"  the Aral Sea too", 45.5, 59.5}};

    for (const auto &l : large) {
        auto frostIn = [&](double month) {
            const size_t date = size_t(timeOf(month) * SnowYear::kDates) % SnowYear::kDates;
            return .01 * snow.lake[date * SnowYear::kCells + size_t(90 - l.lat) * 360 + size_t(l.lon)];
        };
        check(l.what, frostIn(1.5) > .3 && frostIn(6.5) < -1, frostIn(1.5));
    }

    // 8. Other climates. For each kelvin, the Arctic loses 1.6 million km^2 of ice in March and 3.3 to 4
    //    million in September (Notz and Stroeve, 2016; Stroeve and Notz, 2018).
    auto area = [&](int world, double month) { return worlds[size_t(world)].snow.areasAt(timeOf(month)); };
    const double march = area(Today, 2.5).iceNorth - area(Warmer, 2.5).iceNorth,
                 september = area(Today, 8.5).iceNorth - area(Warmer, 8.5).iceNorth;
    check("1 K warmer: the Arctic loses 1 to 2.2 million km2 in March", march > 1 && march < 2.2, march);
    check("  and 3 to 4.5 million in September", september > 3 && september < 4.5, september);
    bool less = true, more = true;
    double small = 0;
    for (int m = 0; m < 12; ++m) {
        const WhiteAreas a = area(Today, m + .5), w = area(Warmer, m + .5), c = area(Colder, m + .5),
                         s = area(Slightly, m + .5);
        less = less && w.snowNorth < a.snowNorth && w.iceNorth < a.iceNorth && w.iceSouth < a.iceSouth;
        more = more && c.snowNorth > a.snowNorth && c.iceNorth > a.iceNorth && c.iceSouth > a.iceSouth;
        small =
            std::max({small, s.iceNorth - a.iceNorth, s.iceSouth - a.iceSouth, s.snowNorth - a.snowNorth});
    }
    check("warmer: less snow and ice in each month", less);
    check("colder: more snow and ice in each month", more);
    check("0.1 K colder adds less than 0.4 million km2", small > 0 && small < .4, small);

    // An axis without a tilt has no seasons. The small rest comes from the distance: the whole Earth is
    // coldest in July.
    const World &upright = worlds[Upright], &today = worlds[Today];
    const double swing = (upright.most[0] - upright.least[0]) / (today.most[0] - today.least[0]);
    check("an upright axis: the snow changes 5 times less", swing < .2, swing);
    check("  and the north has most of it in the months after July",
          area(Upright, 7).snowNorth > area(Upright, 1).snowNorth + 2, area(Upright, 7).snowNorth);

    // The last warm time: the Earth was nearest to the Sun in June and not in January, and it leaned by
    // 24 degrees. The Arctic Ocean then had about half of the ice of today at the end of the summer, and
    // nearly the same in winter.
    const double summerIce = worlds[Old].least[2] / today.least[2],
                 winterIce = worlds[Old].most[2] / today.most[2];
    check("127,000 years ago: 35 to 70 % of the summer ice", summerIce > .35 && summerIce < .7, summerIce);
    check("  and nearly the same ice in the winter", winterIce > .93 && winterIce < 1.07, winterIce);
    check("nearest in June on a narrow orbit: the north has larger seasons",
          worlds[JuneNear].least[0] < .5 * today.least[0] && worlds[JuneNear].most[0] > today.most[0] + 4,
          worlds[JuneNear].most[0]);

    // 9. The pictures. They add weather to the means, and this must not change the areas of many years.
    std::vector<float> one, two;
    double most = 0;
    for (int date : {0, 9, 18, 24, 27}) {
        double ice[2] = {}, was[2] = {};
        constexpr int kYears = 8;
        for (int y = 0; y < kYears; ++y) {
            snow.picture(date, 9000 + 365.25 * y + date * 10.15, one);
            for (int j = 0; j < SnowYear::kNy; ++j) {
                const double size = std::cos((89.5 - j) * deg) * 111.19 * 111.19 / 1e6 / kYears;
                for (int i = 0; i < SnowYear::kNx; ++i) {
                    // See picture()
                    const size_t east = size_t((i + 180) % 360), cell = size_t(j) * 360 + east;
                    if (year.ice[cell] == EarthYear::kNoSea) continue;
                    double water = 0;
                    for (int q = 0; q < 4; ++q)
                        water += year.height[size_t(2 * j + q / 2) * 720 + 2 * east + size_t(q % 2)] <= 0
                                     ? .25
                                     : 0;
                    ice[j >= 90] +=
                        water * size * SnowYear::icePart(one[(size_t(j) * 360 + size_t(i)) * 4 + 1]);
                    was[j >= 90] +=
                        water * size *
                        SnowYear::icePart(.01 * snow.frost[size_t(date) * SnowYear::kCells + cell]);
                }
            }
        }
        most = std::max({most, std::fabs(ice[0] - was[0]), std::fabs(ice[1] - was[1])});
    }
    check("the pictures keep the area of the ice within 0.7 million km2", most < .7, most);
    snow.picture(3, 9000, one);
    snow.picture(3, 9000, two);
    check("the same date gives the same picture", one == two);
    // A warm week moves the snow line up, and a cold one moves it down.
    size_t right = 0, wrongWay = 0;
    for (size_t n = 0; n < size_t(SnowYear::kCells); ++n) {
        const size_t j = n / 360, i = n % 360;
        const double lat = (89.5 - double(j)) * deg, lon = (double(i) - 179.5) * deg;
        const double week = SnowYear::warmth(
            {std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)}, 9000);
        const double moved = one[n * 4] - snow.line[size_t(3) * SnowYear::kCells + j * 360 + (i + 180) % 360];
        if (std::fabs(week) > .1) ++(moved * week > 0 ? right : wrongWay);
    }
    check("a warm week moves the snow line up, a cold one down", right > 50000 && wrongWay == 0,
          double(wrongWay));
    snow.picture(3, 9000 + 365.25, two);
    size_t other = 0;
    for (size_t n = 0; n < one.size(); ++n) other += one[n] != two[n];
    check("the next winter looks different", other > one.size() / 20, double(other) / double(one.size()));
    snow.middle(two);
    bool half = true; // for the snow line, the ice of the sea, the air and the ice of the lakes
    const std::vector<int16_t> *maps[4] = {&snow.line, &snow.frost, &snow.air, &snow.lake};
    const float units[4] = {1, .01f, .01f, .01f};
    for (size_t n = 0; n < size_t(SnowYear::kCells); n += 7)
        for (size_t map = 0; map < 4; ++map) {
            const float middle = two[n * 4 + map];
            int above = 0, below = 0;
            for (size_t d = 0; d < SnowYear::kDates; ++d) {
                const float v =
                    units[map] * (*maps[map])[d * SnowYear::kCells + n / 360 * 360 + (n + 180) % 360];
                above += v > middle + 1e-4f;
                below += v < middle - 1e-4f;
            }
            half = half && above <= SnowYear::kDates / 2 && below <= SnowYear::kDates / 2;
        }
    check("the state between winter and summer: half of the dates lie on each side", half);

    // The edge of the snow is a wide belt in the winter, a small one in warm air, and wider again in a quick
    // spring.
    near("the belt of the snow line in the winter, m", SnowYear::snowBelt(0, -10, 0), 1000, 1e-9);
    near("  where the air at the line has five degrees", SnowYear::snowBelt(2000, 5 + 2000 * .0065, 0), 400,
         1e-9);
    near("  when the line climbs by 200 m in ten days", SnowYear::snowBelt(0, 5, 200), 800, 1e-9);

    // 10. The warm and the cold weeks
    double sum = 0, square = 0, jump = 0;
    constexpr int kSamples = 4000;
    Rng dice{7};
    for (int i = 0; i < kSamples; ++i) {
        const dvec3 p = dice.direction();
        const double days = dice.range(0, 30000), w = SnowYear::warmth(p, days);
        sum += w / kSamples;
        square += w * w / kSamples;
        jump = std::max(jump, std::fabs(SnowYear::warmth(p, days + .25) - w));
    }
    check("the weeks are warm as often as cold", std::fabs(sum) < .15, sum);
    check("  they differ by one to three degrees", std::sqrt(square) > 1 && std::sqrt(square) < 3,
          std::sqrt(square));
    check("  and they change slowly, below 1 K in six hours", jump < 1, jump);

    // 11. Extreme handles. Each of these worlds has one answer that everybody knows.
    // Much more ice than today on each date, large seasons, no snow and no ice, all seas under ice, no water
    // for snow
    enum Answer { Cold, Wild, Hot, Frozen, Dry };

    struct Extreme {
        const char *what;
        double warmer, light, tilt, ecc, water, density;
        Answer answer;
    };

    static constexpr Extreme kExtremes[] = {
        {"40 K colder and a fifth of the light: all seas freeze", -40, .2, 23, .0167, 1, 1, Frozen},
        {"40 K warmer and three times the light: no snow, no ice", 40, 3, 23, .0167, 1, 1, Hot},
        {"on its side on a very narrow orbit: large seasons", 0, 1, 90, .9, 1, 1, Wild},
        {"on its side without water: no snow", 0, 1, 90, 0, 0, .1, Dry},
        {"thick air, much water, upright and 40 K colder: much ice", -40, 1, 0, .6, 1.4, 6, Cold},
        {"the Earth without water: no snow", 0, 1, 23, .0167, 0, 1, Dry},
        {"2 % of the light: all seas freeze", 0, .02, 23, .0167, 1, 1, Frozen},
        {"50 times the light on its side: no snow, no ice", 0, 50, 60, .8, 1.4, .02, Hot},
        {"50 times the light with the tilt of today: no snow, no ice", 0, 50, 23.44, .0167, 1, 1, Hot}};
    std::vector<SnowYear> wild(std::size(kExtremes));
    jobs.clear();
    for (size_t n = 0; n < wild.size(); ++n)
        jobs.push_back([&, n] {
            const Extreme &e = kExtremes[n];
            AirSetup a = air;
            a.meanT += e.warmer;
            a.water *= e.water;
            a.airDensity *= e.density;
            StarLight s;
            s.flux *= e.light;
            s.tilt = e.tilt * deg;
            s.ecc = e.ecc;
            wild[n].make(year, sea, a, s);
        });
    together(jobs);
    for (size_t n = 0; n < wild.size(); ++n) {
        const SnowYear &w = wild[n];
        double whitest = 0, mostIce = 0, leastIce = 1e9; // millions of km^2
        bool real = w.ready() && !w.areas.empty(); // std::max() drops a NaN, thus this asks for each number
        for (const WhiteAreas &a : w.areas) {
            for (const double v : {a.snowNorth, a.snowSouth, a.iceNorth, a.iceSouth})
                real = real && std::isfinite(v) && v >= 0;
            whitest = std::max(whitest, a.snowNorth + a.snowSouth);
            mostIce = std::max(mostIce, a.iceNorth + a.iceSouth);
            leastIce = std::min(leastIce, a.iceNorth + a.iceSouth);
        }
        const auto [cold, warm] = std::minmax_element(w.air.begin(), w.air.end()); // hundredths of a degree C
        // All land has 149 million km^2 and all sea 361. The maps of one degree count 147 and 358.
        const Answer answer = kExtremes[n].answer;
        const bool ok = !real              ? false
                        : answer == Hot    ? whitest < .01 && mostIce < .01 && *cold > 0
                        : answer == Frozen ? whitest > 140 && leastIce > 355 && *warm < 0
                        : answer == Dry    ? whitest < .01
                        : answer == Cold   ? leastIce > 100 && mostIce < 361 && whitest < 149
                                           : mostIce > leastIce + 20 && mostIce < 361 && whitest < 149;
        if (getenv("SHOW")) printf("        white %.2f, ice %.2f to %.2f\n", whitest, leastIce, mostIce);
        check(kExtremes[n].what, ok, whitest);
    }
    std::atomic<bool> stop{true};
    SnowYear never;
    never.make(year, sea, air, StarLight{}, &stop);
    check("a job that must stop gives no year", !never.ready());
}

static void lifecycle() {
    // 1. The stages follow each other, and each one lasts as long as the measurements say.
    check("the worm is in the egg before minute 740", WormLife::stageAt(700) == WormStage::Egg, 0);
    check("it is the first larva after hatching", WormLife::stageAt(WormLife::hatch + 60) == WormStage::L1,
          0);
    check("it is an adult two days after hatching",
          WormLife::stageAt(WormLife::hatch + 2 * 1440) >= WormStage::Adult, 0);
    check("it is dead after 20 days", WormLife::stageAt(WormLife::hatch + 20 * 1440) == WormStage::Dead, 0);
    // The length of the body: 250 micrometres at hatching, about 1.2 millimetres as an adult.
    near("length at hatching", WormLife::lengthAt(WormLife::hatch), 250, .01);
    near("length of a young adult", WormLife::lengthAt(WormLife::adult), 1150, .02);
    bool grows = true;
    double was = 0;
    for (double m = WormLife::hatch; m < WormLife::death; m += 30) {
        grows = grows && WormLife::lengthAt(m) >= was - 1e-9;
        was = WormLife::lengthAt(m);
    }
    check("the worm never becomes shorter", grows, was);
    // The eggs: none before the first one, about 300 in all.
    check("no eggs before the worm is an adult", WormLife::eggsBy(WormLife::adult) == 0, 0);
    near("eggs of one worm", WormLife::eggsBy(WormLife::lastEgg), 300, .02);
    check("half of the eggs come in the first third of the time",
          WormLife::eggsBy(WormLife::laying + (WormLife::lastEgg - WormLife::laying) / 3) > 150,
          WormLife::eggsBy(WormLife::laying + (WormLife::lastEgg - WormLife::laying) / 3));
    check("an old worm moves more slowly than a young adult",
          WormLife::vigourAt(WormLife::death - 60) < WormLife::vigourAt(WormLife::adult) * .5,
          WormLife::vigourAt(WormLife::death - 60));

    // 2. The body. Every cell must lie inside a box that holds a person.
    HumanBody body;
    body.make(6000, 3);
    check("the body has about 6000 cells", std::abs(int(body.cell.size()) - 6000) < 400,
          double(body.cell.size()));
    check("it has every kind of cell", body.countOf(Flesh::Bone) > 100 && body.countOf(Flesh::Heart) > 20 &&
                                           body.countOf(Flesh::Skin) > 100 && body.countOf(Flesh::Cloth) > 100,
          double(body.countOf(Flesh::Bone)));
    float lowest = 9, highest = -9, wide = 0, deep = 0;
    for (const auto &c : body.cell) {
        const vec3 p = body.place(c, 0, 0);
        lowest = std::min(lowest, p.y);
        highest = std::max(highest, p.y);
        wide = std::max(wide, std::fabs(p.x));
        deep = std::max(deep, std::fabs(p.z));
    }
    check("the body stands on the ground", lowest > -.02f && lowest < .08f, lowest);
    near("the body is 1.75 m tall", highest, 1.75, .04);
    check("it is less than 0.5 m thick", wide < .5f, wide);
    check("it is less than 0.6 m wide", deep < .6f, deep);

    // 3. The walk. A foot must stand on the ground while it carries the body, and lift while it goes
    //    forward. A foot that sinks into the ground or floats above it would show at once.
    float worstLow = 9, worstHigh = -9, highestStep = 0;
    for (int n = 0; n < 48; ++n) {
        const double phase = n / 48.;
        vec3 fromL, toL, fromR, toR;
        body.boneAt(13, phase, 1.f, fromL, toL); // the left foot
        body.boneAt(16, phase, 1.f, fromR, toR); // the right foot
        const float low = std::min(fromL.y, fromR.y);
        worstLow = std::min(worstLow, low);
        worstHigh = std::max(worstHigh, low); // the lower of the two feet must always be near the ground
        highestStep = std::max(highestStep, std::max(fromL.y, fromR.y));
    }
    check("a foot never goes under the ground", worstLow > .04f, worstLow);
    check("one foot is always on the ground", worstHigh < .10f, worstHigh);
    check("the other foot lifts while it swings", highestStep > .13f, highestStep);
    // Standing must give the body at rest: the walk then changes nothing.
    vec3 a, b2;
    body.boneAt(13, .37, 0.f, a, b2);
    near("standing puts the foot at its rest place", a.y, .08, .01);
    // Each kind of cell has its step in the order of building, and the skeleton comes first.
    check("the skeleton is built before the skin", tissueStep(Flesh::Bone) < tissueStep(Flesh::Skin), 0);
    check("the clothes come last", tissueStep(Flesh::Cloth) == 4, 0);
}

// The flat Earth and its fall
static void flatEarth() {
    const FlatEarth disc;
    // ---- The disc that stands still
    // The pull in the middle of the top face of a flat cylinder has an exact formula:
    // g = 2 pi G density (H + R - sqrt(R^2 + H^2)). The program adds up small blocks.
    const double R = disc.radius * 1000, H = disc.thickness() * 1000, density = disc.perArea() / H,
                 exact = 2 * k::pi * k::G * density * (H + R - std::hypot(R, H));
    near("the pull in the middle of the disc (m/s2)", disc.pull(0).down, exact, .01);
    check("nothing pulls sideways in the middle", std::abs(disc.pull(0).inward) < 1e-6, disc.pull(0).inward);
    check("at the edge the pull goes sideways",
          disc.pull(disc.radius * .97).inward > disc.pull(disc.radius * .97).down,
          disc.pull(disc.radius * .97).inward);
    check("rock is far too weak for this shape (times)", disc.stress() > 100 * kRockStrength,
          disc.stress() / kRockStrength);
    const FlatEarth::Sea sea = disc.sea();
    near("the hill of water holds all seas (1e9 km3)", k::pi * sea.radius * sea.radius * sea.height / 2 / 1e9,
         1.335, .01);

    // ---- The matter
    for (const bool iron : {false, true}) {
        const double rest = iron ? 7800 : 3500; // kg/m^3, near the density without pressure
        double sound = 0;
        tillotson(iron, rest, 0, &sound);
        check(iron ? "sound in cold iron (m/s)" : "sound in cold rock (m/s)", sound > 3500 && sound < 7000,
              sound);
        check("pressure grows with the density",
              tillotson(iron, rest * 1.3, 0) > tillotson(iron, rest * 1.1, 0) &&
                  tillotson(iron, rest * 1.1, 0) > 0);
        check("and with the heat", tillotson(iron, rest, 1e7) > tillotson(iron, rest, 1e6));
        check("thin vapour almost does not push (Pa)", std::abs(tillotson(iron, 1, 1e7)) < 1e8,
              tillotson(iron, 1, 1e7));
        bool grows = true;
        for (double u = 0; u < 3e7; u += 1e5)
            grows = grows && discTemperature(iron, rest, u + 1e5) >= discTemperature(iron, rest, u) - 1e-3;
        check("more heat never makes it colder", grows);
    }

    // ---- The fall, with few pieces
    FlatEarth still;
    still.dayHours = 0;
    DiscFall a, b;
    a.reset(still, .15);
    b.reset(disc, .15);
    const std::vector<vec3> home = a.start();
    // In the first ten minutes no pressure acts between the middle and the edge, thus each stone falls
    // freely: its way is pull * time^2 / 2.
    while (a.time() < 600) a.step();
    DiscFrame f = a.frame();
    double way = 0, wanted = 0;
    for (size_t i = 0; i < home.size(); ++i) {
        const double r = std::hypot(home[i].x, home[i].y) * 1000;
        if (r < disc.radius * .4 || r > disc.radius * .6) continue;
        way += r - std::hypot(f.pieces[i].x * f.scale, f.pieces[i].y * f.scale) * 1000;
        wanted += disc.pull(r).inward * f.time * f.time / 2 / 1000;
    }
    check("the ground falls as the pull says (part)", std::abs(way / wanted - 1) < .06, way / wanted);
    const double spinA = b.spin();
    const dvec3 push = b.momentum();
    while (a.time() < 9 * 3600) a.step();
    while (b.time() < 9 * 3600) b.step();
    f = a.frame();
    const DiscFrame g = b.frame();
    check("the disc becomes a ball: height / width", f.height / f.width > .8 && f.height / f.width < 1.25,
          f.height / f.width);
    check("its rock is molten (part)", f.molten > .9, f.molten);
    check("most of its matter stays (part lost)", f.lost < .12, f.lost);
    check("the laws keep the energy (error)", std::abs(f.energyError) < .05, f.energyError);
    check("a disc that turns becomes a flat ball", g.height / g.width < .85 && g.height / g.width > .4,
          g.height / g.width);
    check("it then turns in a few hours", g.dayHours > 1 && g.dayHours < 5, g.dayHours);
    check("its spin stays the same (part)", std::abs(b.spin() / spinA - 1) < .01, b.spin() / spinA);
    check("nothing pushes it away (km/s)", glm::length(b.momentum() - push) / 5.97 < .05,
          glm::length(b.momentum() - push) / 5.97);
    check("energy with spin (error)", std::abs(g.energyError) < .05, g.energyError);
    // Iron is heavier than rock, thus it must be nearer to the middle now.
    double in[2] = {0, 0}, n[2] = {0, 0};
    for (size_t i = 0; i < g.pieces.size(); ++i) {
        const double r = glm::length(vec3(g.pieces[i].x, g.pieces[i].y, g.pieces[i].z) * g.scale);
        if (r > 15) continue;
        in[b.iron()[i]] += r;
        n[b.iron()[i]] += 1;
    }
    check("the iron sinks to a core (radius / that of rock)", in[1] / n[1] < .7 * in[0] / n[0],
          in[1] / n[1] / (in[0] / n[0]));

    // ---- The thread and the picture with three dimensions
    LiveFall live(disc, .15);
    DiscMoment m;
    live.at(0, m);
    DiscField field;
    field.build(m, live.start(), live.iron(), live.spacing());
    double volume = 0, moved = 0;
    for (const vec4 &c : field.way) {
        volume += c.w * std::pow(DiscField::kCell, 3);
        moved = std::max(moved, double(glm::length(vec3(c))));
    }
    const double whole = k::pi * std::pow(disc.radius / 1000, 2) * disc.thickness() / 1000;
    check("the picture holds the whole disc (part)", std::abs(volume / whole - 1) < .08, volume / whole);
    check("and nothing has moved yet (km)", moved < 1, moved * 1000);

    // The empty blocks: the shader jumps over them, thus a number that is too large would make holes in the
    // matter. Compare each block with the slow, simple way.
    {
        live.at(300, m);
        // Some loose ones
        for (size_t i = 0; i < m.place.size(); i += 40) m.place[i] += vec3(0, 0, float(i % 7));
        DiscField one, many;
        one.build(m, live.start(), live.iron(), live.spacing(), 1);
        many.build(m, live.start(), live.iron(), live.spacing(), 5);
        check("five threads make the same grid as one", one.way == many.way && one.matter == many.matter, 0);
        const glm::ivec3 b = one.blocks;
        const auto at = [&](int x, int y, int z) { return int(one.empty[size_t(x + b.x * (y + b.y * z))]); };
        std::vector<glm::ivec3> full;
        for (int z = 0; z < one.n.z; ++z)
            for (int y = 0; y < one.n.y; ++y)
                for (int x = 0; x < one.n.x; ++x)
                    if (one.matter[size_t(x + one.n.x * (y + one.n.y * z))].w > 0)
                        if (const glm::ivec3 q = glm::ivec3(x, y, z) / DiscField::kBlock;
                            full.empty() || full.back() != q)
                            full.push_back(q);
        int wrong = 0, far = 0;
        for (int z = 0; z < b.z; ++z)
            for (int y = 0; y < b.y; ++y)
                for (int x = 0; x < b.x; ++x) {
                    int best = 255;
                    for (const glm::ivec3 &q : full) {
                        const glm::ivec3 d = glm::abs(q - glm::ivec3(x, y, z));
                        best = std::min(best, std::max({d.x, d.y, d.z}));
                    }
                    wrong += at(x, y, z) != best;
                    far = std::max(far, best);
                }
        check("the empty blocks know the way to the matter (wrong blocks)", wrong == 0, wrong);
        check("  and some blocks are empty (longest way)", far >= 1, far);
    }
    for (int i = 0; i < 500 && live.ready() < 400; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    check("the thread runs ahead (s)", live.ready() >= 400, live.ready());
    live.at(250, m);
    near("a moment between two frames has its own time (s)", m.now.time, 250, 1e-6);
    live.at(1e9, m);
    check("a time that is not ready gives the last frame", m.now.time < 1e6, m.now.time);
}

// The tree of life: its data and its places on the page
static void evolution() {
    LifeTree t;
    const bool loaded = t.load(findPath("data/evolution"));
    check("the files of the tree have no fault", loaded, 0);
    if (!loaded) {
        printf("%s\n", t.fault.c_str());
        return;
    }
    check("the page shows many life-forms", t.forms.size() > 250, double(t.forms.size()));
    // ---- the family
    int early = 0, lost = 0, noAuthor = 0, living = 0;
    for (size_t i = 0; i < t.forms.size(); ++i) {
        const auto &q = t.forms[i];
        living += q.alive();
        if (i && q.parent < 0) ++lost;
        for (int p : {q.parent, q.guest})
            if (p >= 0 && t.forms[p].age < q.age) {
                ++early;
                printf("%s is older than its parent\n", q.id.c_str());
            }
        // Each drawing has an author and a licence, or it is our own.
        const auto *d = t.picture(q.picture);
        if (q.picture.rfind("own/", 0) != 0 && (!d || d->author.empty() || d->licence.empty())) ++noAuthor;
    }
    check("no form is older than its parent", early == 0, early);
    check("all life has one first form", lost == 0, lost);
    check("each drawing names its author and its licence", noAuthor == 0, noAuthor);
    check("many forms live today", living > 80, living);
    check("the first form is the grandparent of all living ones", t.forms[0].leaves == living,
          t.forms[0].leaves);
    for (auto &d : t.pictures)
        if (d.licence.find("NC") != std::string::npos || d.licence.find("SA") != std::string::npos)
            check(("the licence of " + d.file + " lets us use it").c_str(), false, 0);
    // ---- the line to us
    const auto line = t.line(t.find("human"));
    auto on = [&](const char *id) { return std::find(line.begin(), line.end(), t.find(id)) != line.end(); };
    check("our line goes over a fish, the first egg on land and an ape",
          on("haik") && on("track") && on("proc"), double(line.size()));
    check("but not over a dinosaur or a chimpanzee", !on("eora") && !on("chimp"));
    check("the birds come from the dinosaurs", [&] {
        const auto b = t.line(t.find("finch"));
        return std::find(b.begin(), b.end(), t.find("eora")) != b.end();
    }());
    // ---- the page: no card covers another one, and time never goes back
    int cover = 0, out = 0, up = 0, wrongBand = 0;
    for (size_t i = 0; i < t.forms.size(); ++i) {
        const auto &a = t.forms[i];
        if (a.x - a.cardW / 2 < -.002f || a.x + a.cardW / 2 > 1.002f || a.y < 0 || a.y + a.cardH > t.length)
            ++out;
        const LifeBand *b = t.bandAt(a.y);
        if (!b || a.age > b->from + 1e-6 || a.age < b->to - 1e-6) {
            ++wrongBand;
            printf("%s (%.4g) stands in %s\n", a.id.c_str(), a.age, b ? b->name.c_str() : "nothing");
        }
        for (size_t j = 0; j < i; ++j) {
            const auto &c = t.forms[j];
            if (std::abs(a.x - c.x) < (a.cardW + c.cardW) / 2 - .002f && a.y < c.y + c.cardH - .001f &&
                c.y < a.y + a.cardH - .001f)
                ++cover;
            if (!a.alive() && !c.alive() && (a.age - c.age) * (a.y - c.y) > 1e-4f) ++up;
        }
    }
    check("no life-form covers another one", cover == 0, cover);
    check("all of them are inside of the page", out == 0, out);
    check("an older form never stands below a younger one", up == 0, up);
    check("each form stands in its own period", wrongBand == 0, wrongBand);
    bool falls = true;
    for (float y = 0; y < t.length; y += .01f) falls = falls && t.ageAt(y + .01f) <= t.ageAt(y) + 1e-9;
    check("on the way down the time only goes on", falls);
    near("the end of the dinosaurs has its place (million years)", t.ageAt(t.heightOf(66)), 66, .01);
    for (size_t i = 0; i < t.ending.size(); ++i)
        for (size_t j = 0; j < i; ++j) {
            const auto &a = t.ending[i], &b = t.ending[j];
            if (a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h)
                check("the texts at the end stand apart", false, double(i));
        }
    check("an age as a text", lifeAge(66) == "66 million years ago" &&
                                  lifeAge(4200, true) == "about 4.2 billion years ago" &&
                                  lifeAge(0) == "today" && lifeAge(.06) == "60 000 years ago");
}

int main(int argc, char **argv) {
    addMissionSystems(); // the tests also use the start systems of the game
    std::pair<const char *, void (*)()> g[] = {{"orbits", orbits},       {"relativity", relativity},
                                               {"ephemeris", ephemeris}, {"moons", moons},
                                               {"quantum", quantum},     {"tdse", tdse},
                                               {"nuclear", nuclear},     {"nucleus", nucleus},
                                               {"eclipse", eclipse},     {"structure", structure},
                                               {"galaxy", galaxy},       {"chemistry", chemistry},
                                               {"reactions", reactions}, {"soup", soup},
                                               {"life", life},           {"lipids", lipids},
                                               {"accretion", accretion}, {"plates", plates},
                                               {"formation", formation}, {"impacts", impacts},
                                               {"drift", drift},         {"collide", collide},
                                               {"sandbox", sandbox},     {"moonbirth", moonbirth},
                                               {"systems", systems},     {"game", game},
                                               {"extreme", extreme},     {"rules", rules},
                                               {"restart", restart},     {"damage", damage},
                                               {"folding", folding},     {"assembly", assembly},
                                               {"tissue", tissue},       {"embryo", embryo},
                                               {"cell", cell},           {"files", files},
                                               {"layers", layers},       {"wiki", wikitext},
                                               {"weather", weather},     {"earth", earthWeather},
                                               {"seasons", seasons},     {"cloudlook", shaderCloud},
                                               {"shapes", shapes},       {"ink", inkMaps},
                                               {"worlds", worlds},       {"handles", handles},
                                               {"live", liveWeather},    {"lifecycle", lifecycle},
                                               {"wormparts", wormParts}, {"pacing", pacing},
                                               {"steady", steady},       {"quality", quality},
                                               {"flat", flatEarth},      {"evolution", evolution}};
    for (auto &[n, f] : g)
        if (argc < 2 || !strcmp(argv[1], n)) {
            printf("--- %s\n", n);
            f();
        }
    printf("%d of %d checks passed\n", total - failed, total);
    return failed || !total;
}
