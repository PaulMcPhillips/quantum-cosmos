// Planet formation, method 2: the average growth of planets in millions of years. See formation.h.
#include "formation.h"
#include "collision.h"
#include "../core/constants.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace qc {
namespace {
constexpr double suns = k::Mearth / k::Msun;          // one Earth mass in solar masses
constexpr double au_m = k::au_km * 1000;              // one au in metres
constexpr double gram = 10 * au_m * au_m / k::Mearth; // 1 g/cm^2 in Earth masses for each square au
constexpr double density = 2000;                      // of the rocks, kg/m^3 (a mix of stone and ice)
constexpr double oneAu = 2 * k::pi;                   // speed of the Earth on its orbit, au/year
// How strongly the gas flows to the star and how strongly it whirls ("alpha" in Ida and others 2018)
constexpr double flow = 3e-3, calm = 3e-4;

// ln(1 + x) / x. For a very small x, the result is 1. Without this function, the program would divide 0 by 0.
double logPart(double x) { return x < 1e-8 ? 1 : std::log1p(x) / x; }

// How fast a planet disturbs the orbits of the rocks near it (Ohtsuki, Stewart & Ida 2002; Fortier and others
// 2013, equations 44 to 47). e and i are the eccentricity and the inclination divided by the Hill radius.
struct Stirring {
    double e, i;
};

// The result is the growth of e^2 and i^2. All constants are fits to calculations of many orbits.
Stirring stirring(double e, double i) {
    e = std::max(e, 1e-3);
    i = std::max(i, 1e-3);
    const double b = std::min(1., i / e), L2 = std::pow(i * (e * e + i * i) / 12, 2),
                 near = 72 / (k::pi * e * i) * std::log1p(L2),
                 pe = (b - .36251) / (.061547 + .16112 * b + .054473 * b * b),
                 pi_ = (.71946 - b) / (.21239 + .49764 * b + .14369 * b * b);
    return {73 * logPart(10 * L2 / (e * e)) + near * pe,
            (4 * i * i + .2 * i * e * e * e) * logPart(10 * L2 * e) + near * pi_};
}

// How many rocks hit a planet (Inaba and others 2001; Fortier and others 2013, equations 23 to 28). r is the
// radius of the planet divided by its Hill radius. Slow rocks fall in from a large area, because gravity
// bends their way. Fast rocks must come directly to the planet.
double hits(double e, double i, double r) {
    e = std::max(e, 1e-3);
    i = std::max(i, 1e-3);
    const double b = std::min(1., i / e), F = (1 + .95925 * b + .77251 * b * b) / (b * (.13142 + .12295 * b)),
                 G = (1 + .3996 * b) / (b * (.0369 + .048333 * b + .006874 * b * b)),
                 fast = r * r / (2 * k::pi) * (F + 6 * G / (r * e * e)),
                 middle = r * r / (4 * k::pi * i) * (17.3 + 232 / r), slow = 11.3 * std::sqrt(r);
    return std::min(middle, 1 / std::sqrt(1 / (fast * fast) + 1 / (slow * slow)));
}

// Which part of the interval lo..hi (a ring) lies in the interval from..to (a zone)? 0 = nothing, 1 = all
double overlap(double lo, double hi, double from, double to) {
    return std::clamp((std::min(hi, to) - std::max(lo, from)) / (hi - lo), 0., 1.);
}
} // namespace

// ------------------------------------------------------------------ The disc

double PlanetaryDisc::uniform() { return double(hash64(s.random++) >> 11) * 0x1.0p-53; }

// Speed on a circular orbit, au/year, and the time for one orbit, years (third law of Kepler)
double PlanetaryDisc::keplerSpeed(double a) const { return oneAu * std::sqrt(starMass / a); }

double PlanetaryDisc::period(double a) const { return std::sqrt(a * a * a / starMass); }

double PlanetaryDisc::snowLine() const { return 2.7 * starMass * starMass; }

double PlanetaryDisc::rockMass() const { return density * k::pi / 6 * std::pow(rockSize * 1000, 3); }

// The temperature of the gas gives its height: 280 K at 1 au. (Hayashi 1981)
double PlanetaryDisc::thickness(double a) const { return .0335 * std::pow(a, .25); }

double PlanetaryDisc::hill(double mass) const { return std::cbrt(mass * suns / (3 * starMass)); }

// Rock everywhere, and outside of the snow line also ice. Then there is 4.2 times more solid material.
double PlanetaryDisc::solidStart(double a) const {
    if (a < inner || a > outer) return 0;
    const double snow = snowLine(), cold = .5 + .5 * std::tanh((a - snow) / (.1 * snow));
    return 7.1 * solids * std::pow(a, -slope) * (1 + 3.2 * cold);
}

double PlanetaryDisc::solidNow(double a) const {
    if (a < inner || a > outer) return 0;
    const int j = ringAt(a);
    return s.mass[j] / (area[j] * gram);
}

// The gas flows slowly to the star. At the end of the lifetime, the light of the star makes a hole in the
// disc. The hole becomes larger from the inside to the outside, and then the gas is gone.
double PlanetaryDisc::gasNow(double a) const {
    const double end = lifetime * 1e6, late = (s.time - end) / (.08 * end);
    if (late > 1.2) return 0;
    double g = 1700 * gas * std::pow(a, -slope) * std::exp(-2.5 * s.time / end);
    if (late > 0) g /= 1 + std::pow(.15 * std::exp(6.5 * late) / a, 6);
    return g;
}

double PlanetaryDisc::gasLeft() const {
    double now = 0, start = 0;
    for (int j = 0; j < 40; ++j) {
        const double a = inner * std::pow(outer / inner, (j + .5) / 40), g = std::pow(a, 2 - slope);
        start += g;
        now += g * gasNow(a) / (1700 * gas * std::pow(a, -slope));
    }
    return now / start;
}

int PlanetaryDisc::ringAt(double a) const {
    if (a <= inner) return 0; // also for a <= 0, which has no logarithm
    return std::clamp(int(ringCount * std::log(a / inner) / std::log(outer / inner)), 0, ringCount - 1);
}

double PlanetaryDisc::left(int ring) const { return s.mass[ring] / first[ring]; }

double PlanetaryDisc::isolationMass(double a) const {
    // Kokubo & Ida (2002): the planet eats a zone of 10 Hill radii. M = 2 pi a (10 a h) * density. Here h is
    // the Hill radius / a for the planet and its neighbour together.
    const double all = 2 * k::pi * a * a * 10 * solidStart(a) * gram;
    return std::pow(all, 1.5) * std::sqrt(2 * suns / (3 * starMass));
}

double PlanetaryDisc::growthTime(double a, double mass) const {
    return 3.5e5 * std::cbrt(mass) /
           (solidStart(a) / 10 * std::pow(1700 * gas * std::pow(a, -slope) / 2400, .4) *
            std::pow(rockMass() / 1e15, -2. / 15) * std::pow(a, -.6) * std::pow(starMass, 1. / 6));
}

// Makes a new disc. `seed` selects the random places of the first bodies.
void PlanetaryDisc::reset(uint64_t seed) {
    s = {};
    s.random = seed * 1000003 + 17;
    outer = std::max(outer, inner * 2);
    at.resize(ringCount);
    width.resize(ringCount);
    area.resize(ringCount);
    first.resize(ringCount);
    air.resize(ringCount);
    s.mass.resize(ringCount);
    s.water.resize(ringCount);
    // Each ring is a little wider than the ring inside of it. Thus inner and outer planets get the same
    // number of rings.
    const double q = std::pow(outer / inner, 1. / ringCount);
    for (int j = 0; j < ringCount; ++j) {
        const double lo = inner * std::pow(q, j), hi = lo * q;
        at[j] = std::sqrt(lo * hi);
        width[j] = hi - lo;
        area[j] = k::pi * (hi * hi - lo * lo);
        const double sigma = solidStart(at[j]), stone = 7.1 * solids * std::pow(at[j], -slope);
        s.mass[j] = first[j] = sigma * gram * area[j];
        s.water[j] = s.mass[j] * (1 - stone / sigma);
    }
    s.e2.assign(ringCount, 1e-6);
    s.i2.assign(ringCount, 2.5e-7);
    // The first bodies: in each zone, one rock grows faster than all others ("runaway growth"). It takes the
    // time growthTime() until it has the size of a dwarf planet. The distance to the next one is 10 Hill
    // radii.
    seeds.clear();
    for (double a = inner * 1.01; a < outer * .99;) {
        double t = growthTime(a, firstMass) * (.8 + .4 * uniform());
        const double end = lifetime * 1e6;
        if (t > end) t = end + (t - end) * 5; // without gas, the rocks are fast and the growth is slow
        seeds.push_back({a, t});
        a *= 1 + 10 * hill(2 * firstMass) * (.7 + .6 * uniform());
    }
    std::sort(seeds.begin(), seeds.end(), [](const Seed &a, const Seed &b) { return a.time < b.time; });
}

double PlanetaryDisc::totalSolids() const {
    double m = s.toStar + s.thrown + s.dust + s.vapour;
    for (double x : s.mass) m += x;
    for (auto &p : s.planets) m += p.rock + p.ice;
    return m;
}

int PlanetaryDisc::count(double minMass) const {
    return int(std::count_if(s.planets.begin(), s.planets.end(),
                             [&](const Planet &p) { return p.mass() >= minMass; }));
}

// ------------------------------------------------------------------ The planets

// Radius in Earth radii. Stone and ice become denser when the planet is heavy. The thick air of a planet with
// a little gas follows Lopez & Fortney (2014, equation 3), for an old planet with as much light as the Earth
// gets. A gas giant is as large as Jupiter.
double PlanetaryDisc::radius(const Planet &p) {
    const double m = p.mass(), solid = std::max(p.rock + p.ice, 1e-12), wet = p.ice / solid;
    double rho = (3300 * (1 - wet) + 1300 * wet) * (1 + .67 * std::min(1., solid));
    if (solid > 1) rho *= std::pow(solid, .19);
    double r = std::cbrt(3 * solid * k::Mearth / (4 * k::pi * rho)) / k::Rearth;
    if (p.gas > 0) {
        const double part = p.gas / m, giant = 11.2 * std::min(1., std::pow(m / 318, .15)),
                     thin = r + 2.06 * std::pow(m, -.21) * std::pow(part / .05, .59),
                     x = std::clamp((part - .4) / .4, 0., 1.);
        r = std::min(thin, 11.2) * (1 - x) + giant * x;
    }
    return r;
}

// A young planet has thick air, because it sits in the gas disc. The air slows a rock down, and the rock
// falls to the planet although it does not come directly to the surface. For heavy planets and small rocks,
// the area becomes much larger. (Inaba & Ikoma 2003, in the form of Kobayashi and others 2011, equations 6
// to 8.) `e` is the eccentricity of the rocks divided by the Hill radius.
double PlanetaryDisc::catchRadius(const Planet &p, double e) const {
    const double surface = radius(p);
    if (p.mass() < .01 || gasNow(p.a) < 1) return surface;
    const double GM = k::G * p.mass() * k::Mearth, H = hill(p.mass()) * p.a * au_m;
    // The rocks that fall in heat the air. This light (W) must go through the air to the outside.
    const double light = GM * std::max(p.feeding, 1e-10) * k::Mearth / k::year / (surface * k::Rearth);
    const double opacity = .01; // m^2/kg
    // The density of the air at some distance is this value / distance^3.
    const double air = k::pi * k::sigmaSB / (12 * opacity * light) * std::pow(GM * 2.34 * k::mp / k::kB, 4);
    // The air must have this density to catch a rock.
    const double need = rockSize * 500 * density * (6 + e * e) / (9 * H);
    // Farther away than 0.3 Hill radii, the star pulls the air away. The surface always catches a rock.
    return std::max(surface, std::min(std::cbrt(air / need), .3 * H) / k::Rearth);
}

// A large planet throws more rocks out of the system than it eats. The two speeds decide this: the speed at
// its surface and the speed that a rock needs to leave the star. (Ida & Lin 2004, section 2.4)
double PlanetaryDisc::capture(const Planet &p) const {
    const double leave2 = 2 * k::G * k::Msun * starMass / (p.a * au_m),
                 surface2 = k::G * p.mass() * k::Mearth / (radius(p) * k::Rearth),
                 f = std::pow(leave2 / surface2, 2);
    return f / (1 + f);
}

// The gap ends where the gas has half of its normal density (Kanagawa and others 2016, equation 4).
double PlanetaryDisc::gapWidth(const Planet &p) const {
    return .41 * std::sqrt(p.mass() * suns / starMass) * std::pow(thickness(p.a), -.75) *
           std::pow(calm, -.25);
}

double PlanetaryDisc::gapDepth(const Planet &p) const {
    const double q = p.mass() * suns / starMass;
    return 1 / (1 + .04 * q * q * std::pow(thickness(p.a), -5) / calm);
}

// Zhou, Lin & Sun (2007), in the form of Ida & Lin (2010), equations 15 and 16
double PlanetaryDisc::crossingTime(const Planet &p, const Planet &q) const {
    const double a = std::sqrt(p.a * q.a), b = std::max(std::abs(p.a - q.a), 1e-9 * a),
                 h = hill(p.mass() + q.mass()) * a,
                 mu = std::log10((p.mass() + q.mass()) / 2 * suns / starMass), e0 = (p.e + q.e) * a / (2 * b),
                 A = -2 + e0 - .27 * mu, B = 18.7 + 1.1 * mu - (16.8 + 1.2 * mu) * e0;
    return period(a) * std::pow(10., std::clamp(A + B * std::log10(b / (2.3 * h)), 0., 20.));
}

// The gas makes an orbit circular (Tanaka & Ward 2004). Many small rocks do the same, because a heavy body
// gives energy to them (dynamical friction, formula of Chandrasekhar). Its factor is 4 pi ln(L), and L is the
// largest distance at which a rock has an effect / the smallest one. ln(L) is about 8 here: this gives 100.
double PlanetaryDisc::damping(const Planet &p) const {
    const double m = p.mass() * suns / starMass, turn = 2 * k::pi / period(p.a),
                 sigma = gasNow(p.a) * gram * suns * p.a * p.a / starMass;
    double rate = .78 * m * sigma * std::pow(thickness(p.a), -4) * turn;
    if (p.mass() > 5) rate *= gapDepth(p);
    if (p.a > inner && p.a < outer) {
        const int j = ringAt(p.a);
        const double e2 = std::max(1e-6, s.e2[j] + p.e * p.e);
        rate += 100 * m * s.mass[j] / area[j] * suns * p.a * p.a / starMass / (e2 * e2) * turn;
    }
    return 1 / std::max(rate, 1e-20);
}

// ------------------------------------------------------------------ One step

void PlanetaryDisc::step() {
    const double dt = s.next;
    for (int j = 0; j < ringCount; ++j) air[j] = gasNow(at[j]);
    sow();
    stir(dt);
    double fastest = feed(dt); // the fastest growth decides how long the next step can be
    fastest = std::max(fastest, drink(dt));
    drift(dt);
    melt(dt);
    grind(dt);
    settle(dt);
    meet(dt);
    s.time += dt;
    s.next = std::clamp(.2 / std::max(fastest, 1e-12), 100., std::clamp(s.time / 1000, 1000., 5e6));
}

// New bodies appear when their runaway growth is complete.
void PlanetaryDisc::sow() {
    for (; s.sown < seeds.size() && seeds[s.sown].time <= s.time; ++s.sown) {
        const double a = seeds[s.sown].a;
        auto next = std::lower_bound(s.planets.begin(), s.planets.end(), a,
                                     [](const Planet &p, double x) { return p.a < x; });
        // A larger planet near this place has eaten the rocks already.
        auto near = [&](const Planet &p) { return std::abs(p.a - a) < 5 * hill(p.mass() + firstMass) * a; };
        const int j = ringAt(a);
        if ((next != s.planets.end() && near(*next)) || (next != s.planets.begin() && near(*(next - 1))) ||
            left(j) < .3 || s.mass[j] < firstMass)
            continue;
        Planet p;
        p.id = ++s.names;
        p.a = a;
        p.e = hill(firstMass) * std::sqrt(-2 * std::log(1 - uniform())) * .8;
        p.i = p.e / 2;
        p.peri = uniform() * 2 * k::pi;
        p.node = uniform() * 2 * k::pi;
        p.phase = uniform() * 2 * k::pi;
        p.ice = firstMass * s.water[j] / s.mass[j];
        p.rock = firstMass - p.ice;
        p.born = s.time;
        s.water[j] -= p.ice;
        s.mass[j] -= firstMass;
        s.planets.insert(next, p);
    }
}

// The orbits of the rocks. The planets and the rocks themselves make them more elliptic, and the gas makes
// them circular again. After some time, there is a balance.
void PlanetaryDisc::stir(double dt) {
    double up[ringCount] = {}, tilt[ringCount] = {}; // growth of e^2 and i^2 for each year
    for (auto &p : s.planets) {
        const double h = hill(p.mass()), e2 = p.e * p.e, i2 = p.i * p.i,
                     reach = p.a * std::max(5 * h, std::sqrt(s.e2[ringAt(p.a)] + e2)),
                     rate = p.mass() * suns / (3 * (2 * reach / (h * p.a)) * starMass * period(p.a));
        for (int j = ringAt(p.a - std::min(2.5 * reach, .9 * p.a)), last = ringAt(p.a + 2.5 * reach);
             j <= last; ++j) {
            if (s.mass[j] <= 0) continue;
            const double far = std::max(0., std::abs(at[j] - p.a) - width[j] / 2) / reach,
                         part = std::min(1., 2 * reach / width[j]) / (1 + std::pow(far, 5));
            const Stirring w = stirring(std::sqrt(s.e2[j] + e2) / h, std::sqrt(s.i2[j] + i2) / h);
            up[j] += rate * part * w.e;
            tilt[j] += rate * part * w.i;
        }
    }
    const double own = std::cbrt(2 * rockMass() / k::Msun / (3 * starMass)), z2 = 1.211 * 1.211;
    for (int j = 0; j < ringCount; ++j) {
        if (s.mass[j] <= 0) continue;
        const double a = at[j], e2 = s.e2[j], i2 = s.i2[j];
        // The rocks disturb each other (Fortier and others 2013, equations 51 to 53).
        const Stirring w = stirring(2 * std::sqrt(e2) / own, 2 * std::sqrt(i2) / own);
        const double each = oneAu * std::sqrt(a / starMass) * s.mass[j] / area[j] * suns * own / 6;
        up[j] += each * w.e;
        tilt[j] += each * w.i;
        // The drag of the gas (Adachi and others 1976; Fortier and others 2013, equations 34 to 37).
        // `lag`: the gas is a little slower than the rocks, because its pressure carries a part of its
        // weight.
        const double h = thickness(a), lag = .5 * h * h * (slope + 1.75), slow = drag(j, air[j]),
                     de = 2 * slow * std::sqrt(2.25 * lag * lag + 9 / (4 * k::pi) * z2 * e2 + i2 / k::pi),
                     di = slow * std::sqrt(lag * lag + z2 / k::pi * e2 + 4 / k::pi * i2);
        // The balance can come much faster than one step. An implicit step also works then: it uses the
        // slopes of both effects at the present value, thus it stops at the balance and does not jump over
        // it.
        auto change = [dt](double x, double grow, double damp) {
            if (grow < 0) damp -= grow / x, grow = 0;
            return std::clamp(x + (grow - damp * x) * dt / (1 + (grow / x + 1.5 * damp) * dt), 1e-10, .25);
        };
        s.e2[j] = change(e2, up[j], de);
        s.i2[j] = std::min(change(i2, tilt[j], di), s.e2[j]);
    }
}

// The planets eat the rocks of their zones. The result is the fastest growth: part of the mass / year.
double PlanetaryDisc::feed(double dt) {
    bites.clear();
    for (int n = 0; n < int(s.planets.size()); ++n) {
        const Planet &p = s.planets[n];
        const double h = hill(p.mass()),
                     reach = p.a * std::max(5 * h, std::sqrt(s.e2[ringAt(p.a)] + p.e * p.e)),
                     lo = std::max(p.a - reach, .05 * p.a), hi = p.a + reach;
        if (hi < inner || lo > outer) continue;
        // The mean values of its zone
        const int from = ringAt(lo), to = ringAt(hi);
        double mass = 0, space = 0, e2 = 0, i2 = 0;
        for (int j = from; j <= to; ++j) {
            const double o = overlap(at[j] - width[j] / 2, at[j] + width[j] / 2, lo, hi), m = o * s.mass[j];
            space += o * area[j];
            if (m <= 0) continue;
            mass += m;
            e2 += m * s.e2[j];
            i2 += m * s.i2[j];
        }
        if (mass > 1e-14) {
            const double e = std::sqrt(e2 / mass + p.e * p.e) / h, i = std::sqrt(i2 / mass + p.i * p.i) / h,
                         size = catchRadius(p, e) * k::Rearth / au_m / (h * p.a),
                         rate = 2 * k::pi * h * h * p.a * p.a * hits(e, i, size) / (space * period(p.a));
            for (int j = from; j <= to; ++j)
                if (const double o = overlap(at[j] - width[j] / 2, at[j] + width[j] / 2, lo, hi); o > 0)
                    bites.push_back({n, j, rate * o, 1});
        }
        // A planet with more than about 3 Earth masses makes the zone around its orbit empty. (Morrison &
        // Malhotra 2015, equations 6 and 8)
        const double q = p.mass() * suns / starMass;
        if (q > 1e-5) {
            const double in = p.a * (1 - 1.2 * std::pow(q, .28)), out = p.a * (1 + 1.7 * std::pow(q, .31)),
                         rate = std::log(2.) / (.024 * std::pow(q, -1.5) * period(p.a)), eaten = capture(p);
            for (int j = ringAt(in), last = ringAt(out); j <= last; ++j)
                if (const double o = overlap(at[j] - width[j] / 2, at[j] + width[j] / 2, in, out); o > 0)
                    bites.push_back({n, j, rate * o, eaten});
        }
    }
    // catchRadius() above used the values of the last step. A planet without rocks in its zone gets no new
    // value.
    for (auto &p : s.planets) p.feeding = 0;
    const double one = rockMass() / k::Mearth;
    double loss[ringCount] = {}, gone[ringCount], got = 0, fastest = 0;
    for (auto &b : bites) loss[b.ring] += b.rate;
    // Two planets can eat from the same ring. Both get their part, and the ring cannot lose more than it has.
    for (int j = 0; j < ringCount; ++j) gone[j] = loss[j] > 0 ? -std::expm1(-loss[j] * dt) / loss[j] : 0;
    for (size_t n = 0; n < bites.size(); ++n) {
        const Bite &b = bites[n];
        Planet &p = s.planets[b.planet];
        const double part = b.rate * gone[b.ring], m = part * s.mass[b.ring], w = part * s.water[b.ring];
        p.rock += (m - w) * b.eaten;
        p.ice += w * b.eaten;
        s.thrown += m * (1 - b.eaten);
        got += m * b.eaten;
        if (n + 1 == bites.size() || bites[n + 1].planet != b.planet) {
            fastest = std::max(fastest, got / dt / p.mass());
            p.feeding = got / dt;
            got = 0;
        }
    }
    for (int j = 0; j < ringCount; ++j) {
        s.mass[j] *= 1 - loss[j] * gone[j];
        s.water[j] *= 1 - loss[j] * gone[j];
        // Less than one rock is left: this ring is empty now.
        if (s.mass[j] < one) s.dust += std::exchange(s.mass[j], 0), s.water[j] = 0;
    }
    return fastest;
}

// A heavy core collects gas. The rocks that fall in keep the core hot, and the hot air of the core holds more
// gas away. When fewer rocks come, the air becomes cold and shrinks, and new gas follows. From about 30 Earth
// masses, this goes faster and faster, until the disc cannot bring more. (Ida & Lin 2004, equations 29 to 34;
// Ida and others 2018, equations 9 to 22)
double PlanetaryDisc::drink(double dt) {
    double fastest = 0, rest = 1; // the part of the gas flow that the planets outside have left
    for (size_t n = s.planets.size(); n-- > 0;) {
        Planet &p = s.planets[n];
        const double m = p.mass(), sigma = m > .5 ? gasNow(p.a) : 0;
        if (sigma < 1e-3 || m < 10 * std::pow(p.feeding / 1e-6, .25)) continue;
        const double h = thickness(p.a), q = m * suns / starMass, turn = 2 * k::pi / period(p.a);
        // The gas that flows through the disc to the star, Earth masses / year
        const double stream = 3 * k::pi * flow * h * h * p.a * p.a * turn * sigma * gram;
        // First limit: the air must become cold. It shrinks in 10^9 years / m^3.
        const double cooling = m * m * m * m / 1e9;
        // Second limit: only the gas near the orbit can fall in, and a gap holds it back.
        const double near =
            .29 / (3 * k::pi) * std::pow(h, -4) * std::pow(q, 4. / 3) / flow * gapDepth(p) * stream;
        const double take = std::min({cooling, stream * rest, near * rest});
        rest = std::max(0., rest - take / stream);
        p.gas += take * dt;
        fastest = std::max(fastest, take / m);
    }
    return fastest;
}

// The drag of the gas on the rocks of a ring. A rock with the speed v relative to the gas loses the part
// drag * v / (speed of a circular orbit) of its speed in each year. sigma = density of the gas, g/cm^2.
double PlanetaryDisc::drag(int ring, double sigma) const {
    const double a = at[ring], h = thickness(a), r = rockSize / 2 / k::au_km,
                 heavy = density * au_m * au_m * au_m / k::Mearth; // density of a rock, Earth masses / au^3
    // Rocks on tilted orbits are above or below the gas layer for a part of the time. `inside` is the mean
    // value of exp(-z^2 / 2h^2) for all rocks of the ring.
    const double inside = 1 / std::sqrt(1 + s.i2[ring] / (2 * h * h));
    // The mean density of the gas around the rocks, same unit
    const double thick = sigma * gram / (std::sqrt(2 * k::pi) * h * a) * inside;
    return 3 * thick * keplerSpeed(a) / (8 * heavy * r);
}

// The gas slows the rocks down, and they come slowly nearer to the star. The result is the mean speed of the
// rocks in a ring, au/year. (Adachi and others 1976, in the corrected form of Kobayashi 2015, equation 11)
double PlanetaryDisc::driftSpeed(int ring, double sigma) const {
    // The gas is slower than the rocks by the part `lag`.
    const double a = at[ring], h = thickness(a), lag = .5 * h * h * (slope + 1.75), e = std::sqrt(s.e2[ring]);
    // The formula is for one rock. The rocks of a ring have different values of e. These factors contain the
    // mean values: <e> = 0.886 e and <e^3> = 1.329 e^3.
    const double x = .861 * e * lag + (.2153 * (slope + 1.25) + .4594) * e * e * e;
    return 2 * a * drag(ring, sigma) * std::sqrt(lag * lag * (lag * lag + .405 * s.i2[ring]) + x * x);
}

// Moves the rocks from ring to ring to the star. They take their orbits with them. The loop starts outside:
// each ring first gets the rocks that arrive, and then a part of all its rocks goes on. Thus fast rocks can
// go through many rings in one step. (This is an implicit step, as in stir(). It is stable for each length.)
void PlanetaryDisc::drift(double dt) {
    const double one = rockMass() / k::Mearth;
    double m = 0, w = 0, e2 = 0, i2 = 0; // the rocks between two rings: mass, ice, orbits
    for (int j = ringCount - 1; j >= 0; --j) {
        const double sum = s.mass[j] + m;
        if (sum <= 0) continue; // an empty ring has no mean orbit
        s.e2[j] = (s.e2[j] * s.mass[j] + e2 * m) / sum;
        s.i2[j] = (s.i2[j] * s.mass[j] + i2 * m) / sum;
        s.water[j] += w;
        const double rings = driftSpeed(j, air[j]) * dt / width[j], part = rings / (1 + rings);
        m = sum * part;
        w = s.water[j] * part;
        if (m < one) m = w = 0; // less than one rock stays in its ring
        e2 = s.e2[j];
        i2 = s.i2[j];
        s.mass[j] = sum - m;
        s.water[j] -= w;
    }
    s.toStar += m;
}

// Inside of the snow line, the ice of the rocks becomes vapour. The light of the star at 1 au has enough
// energy for some metres of ice in each year. The value of 1 m is for the places a little nearer than the
// snow line. Thus the inner planets become dry.
void PlanetaryDisc::melt(double dt) {
    const double snow = snowLine(), speed = 1 / (rockSize * 500);
    for (int j = 0; j < ringCount && at[j] < snow; ++j) {
        if (s.water[j] <= 0) continue;
        double part = -std::expm1(-speed * std::min(1., (1 - at[j] / snow) / .2) * dt);
        if (s.water[j] < 1e-12 * s.mass[j]) part = 1; // the last rest. Extremely small numbers are slow
        const double w = s.water[j] * part;
        s.mass[j] -= w;
        s.water[j] -= w;
        s.vapour += w;
    }
}

// Two equal rocks break into pieces when they hit each other with this speed (m/s). Small rocks are strong
// because the material holds them together, and large ones because their gravity does it. The values are for
// basalt (Benz & Asphaug 1999, table 3).
double PlanetaryDisc::breakSpeed() const {
    // Radius in cm, energy in erg for each gram
    const double r = rockSize / 2 * 1e5,
                 energy = 9e7 * std::pow(r, -.36) + .5 * density / 1000 * std::pow(r, 1.36);
    return std::sqrt(2 * energy) / 100;
}

// The rocks also hit each other. When the gas is gone, they are fast, and a hit makes dust. The light of the
// star blows the dust away. Many rocks have many collisions, thus a dense ring disappears faster.
void PlanetaryDisc::grind(double dt) {
    const double r = rockSize / 2 * 1e5, limit = breakSpeed() * breakSpeed(); // cm, (m/s)^2
    for (int j = 0; j < ringCount; ++j) {
        if (s.mass[j] <= 0) continue;
        // clear = 1: the gas is gone. While there is much gas, clear = 0. The speed is in m/s.
        const double a = at[j], clear = 1 - std::min(1., air[j] / (17 * gas * std::pow(a, -slope))),
                     speed = std::sqrt(s.e2[j]) * keplerSpeed(a) * 4740,
                     breaks = speed * speed / (speed * speed + limit), sigma = s.mass[j] / (area[j] * gram);
        if (clear <= 0) continue;
        // The time between two collisions is about density * radius / (3 * surface density * angular speed)
        const double rate = 3 * sigma * 2 * k::pi / period(a) / (density / 1000 * r) * breaks * clear,
                     stay = 1 / (1 + rate * dt);
        s.dust += s.mass[j] * (1 - stay);
        s.mass[j] *= stay;
        s.water[j] *= stay;
    }
}

// Gas and rocks make the orbits of the planets circular. The gas can also move a planet to the star.
void PlanetaryDisc::settle(double dt) {
    for (auto &p : s.planets) {
        const double low = hill(p.mass()), stay = std::exp(-dt / damping(p));
        if (p.e > low) p.e = low + (p.e - low) * stay;
        if (p.i > low / 2) p.i = low / 2 + (p.i - low / 2) * stay;
        if (migration > 0) {
            // Tanaka and others (2002) for small planets. Behind a gap, there is less gas (Ida and others
            // 2018).
            const double m = p.mass() * suns / starMass, h = thickness(p.a),
                         sigma = gasNow(p.a) * gram * suns * p.a * p.a / starMass,
                         rate = (2.7 + 1.1 * slope) * m * sigma / (h * h) * 2 * k::pi / period(p.a) *
                                gapDepth(p);
            // Near the star, its magnetic field stops the gas. The planets stop there too.
            p.a = std::max(std::min(p.a, inner / 3), p.a * std::exp(-migration * rate * dt));
        }
    }
    if (migration > 0) order();
}

// ------------------------------------------------------------------ Two planets meet

void PlanetaryDisc::remove(size_t k) { s.planets.erase(s.planets.begin() + k); }

// Sorts the planets by their distance from the star. sow() and meet() need this order.
void PlanetaryDisc::order() {
    std::sort(s.planets.begin(), s.planets.end(), [](const Planet &p, const Planet &q) { return p.a < q.a; });
}

// Keeps the last large events for the list in the menu and for the flashes in the picture.
void PlanetaryDisc::note(const Event &e) {
    if (e.small < .01) return;
    if (s.events.size() >= 40) s.events.erase(s.events.begin());
    s.events.push_back(e);
}

// Which planets come too near to each other in this step? Each pair of neighbours has a mean time until this
// happens. The method of Gillespie (1977) finds the random time of the next event from the sum of all rates,
// and then the pair.
void PlanetaryDisc::meet(double dt) {
    std::vector<double> rate, quiet;
    std::vector<size_t> together; // pairs of neighbours with crossing orbits
    for (int round = 0; round < 200; ++round) {
        const size_t n = s.planets.size();
        if (n < 2) return;
        rate.assign(n - 1, 0);
        quiet.resize(n);
        together.clear();
        for (size_t k = 0; k < n; ++k) quiet[k] = damping(s.planets[k]);
        double sum = 0;
        for (size_t k = 0; k + 1 < n; ++k) {
            const Planet &p = s.planets[k], &q = s.planets[k + 1];
            const double a = std::sqrt(p.a * q.a), T = period(a),
                         b = (q.a - p.a) / (hill(p.mass() + q.mass()) * a),
                         calmTime = std::min(quiet[k], quiet[k + 1]);
            const bool cross = p.a * (1 + p.e) > q.a * (1 - q.e);
            double time;
            if (cross || (calmTime >= 1e5 * T && b < 5)) {
                // Ida & Lin (2010): 10^5.5 to 10^6.5 orbits until two planets of a group hit each other. Many
                // orbits can cross at the same time, but the time is for the complete group.
                time = 1.7e6 * T;
                together.push_back(k);
            } else if (calmTime < 1e5 * T) {
                // The gas or many rocks make the orbits circular again and again. Only planets that are very
                // near to each other can meet. The factor 30 gives the distance of 10 Hill radii between the
                // planets that Kokubo & Ida (1998) found.
                if (b > 9 || crossingTime(p, q) > 30 * calmTime) continue;
                time = 1e3 * T;
            } else
                time = crossingTime(p, q);
            rate[k] = 1 / time;
        }
        for (size_t from = 0; from < together.size();) {
            size_t to = from + 1;
            while (to < together.size() && together[to] == together[to - 1] + 1) ++to;
            for (size_t j = from; j < to; ++j) rate[together[j]] /= double(to - from);
            from = to;
        }
        for (double r : rate) sum += r;
        if (sum <= 0) return;
        const double wait = -std::log(1 - uniform()) / sum;
        if (wait > dt) return;
        dt -= wait;
        double pick = uniform() * sum;
        size_t k = 0;
        while (k + 2 < n && pick >= rate[k]) pick -= rate[k++];
        const Planet &p = s.planets[k], &q = s.planets[k + 1];
        encounter(k, std::min(quiet[k], quiet[k + 1]) < 1e5 * period(std::sqrt(p.a * q.a)));
    }
}

// The planets k and k + 1 meet. `calm`: gas or rocks make the orbits circular quickly, thus the others see
// nothing of it. Otherwise all neighbours can take part. (Ida & Lin 2010, appendix, steps 3 to 7)
void PlanetaryDisc::encounter(size_t k, bool calmDisc) {
    auto &P = s.planets;
    if (calmDisc) {
        size_t large = P[k].mass() >= P[k + 1].mass() ? k : k + 1, small = 2 * k + 1 - large;
        if (uniform() < capture(P[large]))
            collide(large, small, 0);
        else
            throwOut(large, small);
        order(); // the orbit of the larger planet is different now
        return;
    }
    // A random number with the distribution of Rayleigh and the mean value 1
    auto rayleigh = [&] { return std::sqrt(-4 / k::pi * std::log(1 - uniform())); };
    // The eccentricity that a pass near the planet `by` gives to the planet p. The limit is the escape speed.
    auto kick = [&](const Planet &p, const Planet &by) {
        const double sum = p.mass() + by.mass(),
                     v2 = 2 * k::G * sum * k::Mearth / ((radius(p) + radius(by)) * k::Rearth),
                     orbit2 = k::G * k::Msun * starMass / (p.a * au_m);
        return by.mass() / sum * std::sqrt(v2 / orbit2) * rayleigh();
    };

    // Step 3: the first two planets go away from each other. Step 4: whose orbits do they cross now? These
    // planets are the group.
    struct Member {
        size_t j;      // number in the list of the planets
        double lo, hi; // its zone: the orbit and some Hill radii
        double a, w;   // old distance, direction and part of the change
    };

    auto zone = [&](size_t j, double a, double e) {
        const double near = 3.5 * hill(P[j].mass()); // orbits that are nearer to each other are not stable
        return Member{j, a * (1 - e - near), a * (1 + e + near), P[j].a, 0};
    };
    const double e1 = std::min(.9, kick(P[k], P[k + 1])), e2 = std::min(.9, kick(P[k + 1], P[k]));
    std::vector<Member> group{zone(k, P[k].a * (1 - e1), e1), zone(k + 1, P[k + 1].a * (1 + e2), e2)};
    double from = group[0].lo, to = group[1].hi;
    std::vector<char> inGroup(P.size());
    inGroup[k] = inGroup[k + 1] = 1;
    for (bool more = true; more;) {
        more = false;
        for (size_t j = 0; j < P.size(); ++j)
            if (const Member m = zone(j, P[j].a, P[j].e); !inGroup[j] && m.lo < to && m.hi > from) {
                from = std::min(from, m.lo);
                to = std::max(to, m.hi);
                inGroup[j] = more = true;
                group.push_back(m);
            }
    }
    std::sort(group.begin(), group.end(), [](const Member &x, const Member &y) { return x.j < y.j; });
    double all = 0, energy = 0, turn = 0, inside = 0; // mass, energy and angular momentum of the group
    for (auto &m : group) {
        const Planet &p = P[m.j];
        all += p.mass();
        energy += p.mass() / p.a;
        turn += p.mass() * std::sqrt(p.a * (1 - p.e * p.e));
    }
    // The heaviest planet that comes near to an orbit decides how much this orbit changes.
    const std::vector<Planet> old = P;
    std::vector<uint32_t> names;
    // Planets that get more speed than the star can hold, and the planets that threw them
    std::vector<std::pair<uint32_t, uint32_t>> leave;
    for (auto &m : group) {
        const Member *strong = nullptr;
        for (auto &other : group)
            if (other.j != m.j && other.lo < m.hi && other.hi > m.lo &&
                (!strong || old[other.j].mass() > old[strong->j].mass()))
                strong = &other;
        Planet &p = P[m.j];
        const double outside = all - inside - p.mass(),
                     f = (inside - outside) / 3 / std::max(inside + outside, 1e-12);
        inside += p.mass();
        names.push_back(p.id);
        if (!strong) continue;
        const double e = kick(old[m.j], old[strong->j]);
        m.w = f + (1 - std::abs(f)) * (2 * uniform() - 1); // more mass inside: it moves to the outside
        if (e > .95 && old[strong->j].mass() > p.mass()) leave.push_back({p.id, old[strong->j].id});
        p.e = std::min(e, .9);
        p.i = p.e / 2;
        p.peri = uniform() * 2 * k::pi;
        p.node = uniform() * 2 * k::pi;
    }
    // Step 5: the total energy of the orbits stays the same. The authors use only this law. But then the
    // planets go too far away from each other after many events. Thus this program also keeps the angular
    // momentum: it looks for the size of the changes that agrees with both laws.
    auto place = [&](double size) {
        double sum = 0, now = 0;
        for (auto &m : group)
            sum += P[m.j].mass() / (P[m.j].a = m.a * std::max(.1, 1 + size * m.w * P[m.j].e));
        for (auto &m : group) {
            Planet &p = P[m.j];
            p.a *= sum / energy; // this factor gives the correct energy
            now += p.mass() * std::sqrt(p.a * (1 - p.e * p.e));
        }
        return now - turn;
    };
    double best = 1, error = 1e300;
    // It tries 1, 1.05, 0.95, 1.1, 0.9 and so on. Thus the first good value is the nearest one to 1.
    for (int n = 0; n <= 80; ++n) {
        const double size = 1 + .05 * (n % 2 ? n / 2 + 1 : -n / 2), wrong = std::abs(place(size));
        if (wrong < error) best = size, error = wrong;
        if (error < 1e-4 * turn) break;
    }
    place(best);
    auto find = [&](uint32_t id) {
        return size_t(std::find_if(P.begin(), P.end(), [&](const Planet &p) { return p.id == id; }) -
                      P.begin());
    };
    for (auto [id, by] : leave) {
        const size_t j = find(id), m = find(by);
        if (j == P.size() || m == P.size()) continue; // one of them is already gone
        if (uniform() < capture(P[m]))
            collide(m, j, 0);
        else
            throwOut(m, j);
        std::erase(names, id);
    }

    // Step 6: two planets with crossing orbits hit each other. Near the star, this occurs more frequently.
    // After a grazing hit both planets continue, and they or two others hit each other later.
    struct Pair {
        uint32_t a, b;
        double weight;
    };

    for (int hit = 0; hit < 8; ++hit) {
        std::vector<Pair> pairs;
        double sum = 0;
        for (size_t x = 0; x < names.size(); ++x)
            for (size_t y = x + 1; y < names.size(); ++y) {
                const Planet *p = &P[find(names[x])], *q = &P[find(names[y])];
                if (p->a > q->a) std::swap(p, q);
                if (p->a * (1 + p->e) < q->a * (1 - q->e)) continue;
                pairs.push_back({p->id, q->id, std::pow(p->a * q->a, -1.5)});
                sum += pairs.back().weight;
            }
        if (pairs.empty()) break;
        double pick = uniform() * sum;
        size_t n = 0;
        while (n + 1 < pairs.size() && pick >= pairs[n].weight) pick -= pairs[n++].weight;
        const size_t x = find(pairs[n].a), y = find(pairs[n].b);
        if (collide(P[x].mass() >= P[y].mass() ? x : y, P[x].mass() >= P[y].mass() ? y : x, 1)) break;
    }
    order();
}

// The small planet leaves the system. The large one pays the energy for this and comes nearer to the star.
void PlanetaryDisc::throwOut(size_t large, size_t small) {
    Planet &p = s.planets[large], q = s.planets[small];
    // The small planet leaves on an orbit that is open (a parabola). It takes this angular momentum away:
    const double M = p.mass(), m = q.mass(),
                 gone = m * std::sqrt(2 * std::max(p.a, std::min(q.a, 1.5 * p.a))),
                 turn = M * std::sqrt(p.a * (1 - p.e * p.e)) + m * std::sqrt(q.a * (1 - q.e * q.e)) - gone;
    p.a = M / (M / p.a + m / q.a);
    // The rest of energy and angular momentum gives the new orbit of the large planet.
    p.e = std::sqrt(std::clamp(1 - std::pow(turn / M, 2) / p.a, .25 * p.e * p.e, .8));
    note({s.time, q.a, M, m, 0, Fate::Thrown, p.id, q.id});
    s.thrown += q.rock + q.ice;
    remove(small);
}

// Speed between two planets at the point where their orbits cross, m/s. `angle` is the angle between the long
// axes of the two orbits.
double PlanetaryDisc::meetingSpeed(const Planet &p, const Planet &q, double angle) const {
    // An orbit is r = w / (1 + e cos f). Both orbits have the same r at the crossing point. This gives an
    // equation of the form A cos f + B sin f = C.
    const double wp = p.a * (1 - p.e * p.e), wq = q.a * (1 - q.e * q.e),
                 A = wp * q.e * std::cos(angle) - wq * p.e, B = wp * q.e * std::sin(angle), C = wq - wp,
                 f = std::atan2(B, A) + std::acos(std::clamp(C / std::max(std::hypot(A, B), 1e-12), -1., 1.)),
                 g = f - angle, sp = oneAu * std::sqrt(starMass / wp), sq = oneAu * std::sqrt(starMass / wq);
    // The difference of the two speeds: away from the star, along the orbit, and up through the disc
    const double out = sp * p.e * std::sin(f) - sq * q.e * std::sin(g),
                 along = sp * (1 + p.e * std::cos(f)) - sq * (1 + q.e * std::cos(g)),
                 up = std::sqrt((p.i * p.i + q.i * q.i) / 2) * sp;
    return std::sqrt(out * out + along * along + up * up) * au_m / k::year;
}

// Two planets hit each other. `speed` 0: they fall together slowly. 1: their orbits cross. The result is true
// if one planet remains.
bool PlanetaryDisc::collide(size_t large, size_t small, double speed) {
    Planet &p = s.planets[large], q = s.planets[small];
    const double M = p.mass(), m = q.mass(), turn = uniform() * 2 * k::pi;
    // The angle between the long axes of the two orbits. The orbits only meet if this angle is near 180
    // degrees.
    double angle = k::pi, fast = 0;
    if (speed > 0) {
        const double x = p.e * p.a, y = q.e * q.a, d = p.a - q.a,
                     c = std::clamp((x * x + y * y - d * d) / std::max(2 * x * y, 1e-12), -1., 1.),
                     limit = std::acos(c);
        angle = limit + (2 * k::pi - 2 * limit) * uniform();
        fast = meetingSpeed(p, q, angle);
    }
    Event e{s.time, p.a, M, m, 0, Fate::Merge, p.id, q.id};
    double keep = 1; // part of the mass that stays together
    if (m > .003 && grazing) {
        // The laws of the Sandbox decide what the hit does.
        Impact i{M * k::Mearth,       radius(p) * k::Rearth, m * k::Mearth, radius(q) * k::Rearth, 0,
                 std::sqrt(uniform())};
        i.V = std::sqrt(2 * k::G * (i.M + i.m) / (i.R + i.r) + fast * fast);
        const Aftermath r = crash(i);
        if (r.type == Crash::HitAndRun) {
            // Both planets survive, but they lose speed.
            s.planets[large].e *= .85;
            s.planets[small].e *= .85;
            e.fate = Fate::Graze;
            note(e);
            return false;
        }
        keep = std::clamp(r.largest, M / (M + m) * .5, 1.);
        const double ring = discFraction(i) * (M + m);
        if (i.b > .3 && ring > 1e-3 * (M + m) && p.gas + q.gas < .1 * (M + m)) e.moon = .6 * ring;
    }
    // The new orbit keeps the angular momentum. The mean value of the two orbit directions gives the new
    // direction and the new eccentricity (Ida & Lin 2010, equation 20).
    const double spin = M * std::sqrt(p.a * (1 - p.e * p.e)) + m * std::sqrt(q.a * (1 - q.e * q.e));
    const double X = M * p.e * std::cos(turn) + m * q.e * std::cos(turn + angle),
                 Y = M * p.e * std::sin(turn) + m * q.e * std::sin(turn + angle);
    p.e = std::hypot(X, Y) / (M + m);
    p.i = std::min((M * p.i + m * q.i) / (M + m), p.e / 2 + hill(M + m));
    if (p.e > 1e-9) p.peri = std::atan2(Y, X);
    p.a = std::pow(spin / (M + m), 2) / (1 - p.e * p.e);
    if (m > .1 * M) p.hit = s.time;
    if (s.eater.size() < q.id) s.eater.resize(q.id);
    if (q.id) s.eater[q.id - 1] = p.id;
    p.parts += q.parts;
    p.rock += q.rock;
    p.ice += q.ice;
    p.gas += q.gas;
    // The debris becomes new rocks. Their orbits fill a zone around the place of the hit.
    if (const double lost = 1 - keep; lost > 0) {
        const double zone = std::clamp(p.e, .08, .3);
        const int from = ringAt(p.a * (1 - zone)), to = ringAt(p.a * (1 + zone));
        for (int j = from; j <= to; ++j) {
            const double more = (p.rock + p.ice) * lost / (to - from + 1), sum = s.mass[j] + more;
            s.e2[j] = (s.e2[j] * s.mass[j] + zone * zone / 2 * more) / sum;
            s.i2[j] = (s.i2[j] * s.mass[j] + zone * zone / 8 * more) / sum;
            s.mass[j] = sum;
            s.water[j] += p.ice * lost / (to - from + 1);
        }
        p.rock *= keep;
        p.ice *= keep;
    }
    note(e);
    remove(small);
    return true;
}
} // namespace qc
