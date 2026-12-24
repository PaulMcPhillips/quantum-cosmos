// The rules of the mini-game, part 2: the systems that the player can start from.
// Some of them are real systems with published numbers. The others show one event, for example the birth of
// the Moon.
#include "constants.h"
#include "game.h"
#include "solar.h"

namespace qc {
namespace {
constexpr Layers rocky{.325, .6745, .0005, 0}, icy{.05, .45, .5, 0}, saturn{.04, .08, .08, .8},
    jupiter{.02, .04, .02, .92}, gas{0, 0, 0, 1};

// Puts `t` on an orbit around the centre of mass of all objects that already exist.
// a = size of the orbit in km, e = its shape (0 = circle). The angles are in degrees. `anomaly` is the place
// on the orbit at the start: 0 = the nearest point.
uint32_t orbit(Sandbox &w, Thing t, double a, double e = 0, double anomaly = 0, double peri = 0,
               double tilt = 0, double node = 0) {
    double M = 0;
    dvec3 R(0), V(0), r, v;
    for (auto &o : w.s.things) {
        M += o.mass;
        R += o.mass * o.r;
        V += o.mass * o.v;
    }
    const double d = k::pi / 180;
    stateFromElements(kmG * (M + t.mass), {a, e, tilt * d, node * d, peri * d, anomaly * d}, r, v);
    t.r = R / M + r;
    t.v = V / M + v;
    return w.add(t);
}

// Puts `t` at the place r with the velocity v, both relative to the object `from`.
uint32_t beside(Sandbox &w, Thing t, uint32_t from, dvec3 r, dvec3 v) {
    const Thing *o = w.find(from);
    t.r = o->r + r;
    t.v = o->v + v;
    return w.add(t);
}

// Speed that an object has at the distance d if it falls from very far away. M = mass of both objects.
double fallSpeed(double M, double d) { return std::sqrt(2 * kmG * M / d); }

// A measured object: the calculated radius, light and temperature are replaced.
Thing measured(Thing t, double radius, double light = 0, double temperature = 0) {
    t.spin *= std::pow(radius / t.radius, 2); // the time of one turn stays the same
    t.radius = radius;
    t.light = light;
    t.temperature = temperature;
    t.sized = t.mass;
    return t;
}

// An object of the real solar system: mass, size, place and speed from NASA/JPL, and its real rotation.
Thing real(const Body &b) {
    static const std::vector<std::pair<const char *, Layers>> parts{
        {"Mercury", {.7, .3, 0, 0}},  {"Venus", {.32, .68, 0, 0}},      {"Earth", rocky},
        {"Moon", {.02, .98, 0, 0}},   {"Mars", {.24, .76, 0, 0}},       {"Jupiter", jupiter},
        {"Saturn", saturn},           {"Uranus", {.07, .24, .56, .13}}, {"Neptune", {.07, .25, .53, .15}},
        {"Pluto", {.05, .6, .35, 0}}, {"Ceres", {.05, .7, .25, 0}}};
    Layers mix{.1, .9, 0, 0};
    for (auto &[name, l] : parts)
        if (b.name == name) mix = l;
    bool sun = b.name == "Sun";
    Thing t = makeThing(sun ? Kind::Star : Kind::Planet, b.gm / kmG, sun ? gas : mix, b.name);
    t = measured(t, b.radius, sun ? 1 : 0, sun ? 5772 : 0);
    t.r = b.r;
    t.v = b.v;
    if (const BodyInfo *i = infoFor(b.name)) {
        dmat3 axes = bodyRotation(*i, k::epoch);
        t.spin = axes[2] * (inertia(t) * i->wRate * k::pi / 180 / k::day);
        // The angle at which the prime meridian of the object is at the correct place
        t.turn = 0;
        dmat3 zero = orientation(t);
        t.turn = std::atan2(glm::dot(axes[0], zero[1]), glm::dot(axes[0], zero[0]));
    }
    return t;
}

// A normal star. Its radius, light and temperature follow from its mass.
Thing sunLike(double suns, const char *name) { return makeThing(Kind::Star, suns * k::Msun, gas, name); }

// A planet with a mass in Earths and a composition in layers.
Thing planet(double earths, Layers mix, const char *name) {
    return makeThing(Kind::Planet, earths * k::Mearth, mix, name);
}

// ------------------------------------------------------------------ Build your own

// No objects. The player starts with nothing.
void empty(Sandbox &) {}

// One star like the Sun.
void oneStar(Sandbox &w) { w.add(sunLike(1, "Star")); }

// Two stars that go around their common centre of mass.
void twoStars(Sandbox &w) {
    w.add(sunLike(.9, "Star A"));
    orbit(w, sunLike(.6, "Star B"), .25 * k::au_km, .1);
}

// A star with one planet that is three times heavier than Jupiter.
void starAndGiant(Sandbox &w) {
    w.add(sunLike(1, "Star"));
    orbit(w, planet(3 * k::Mjup / k::Mearth, jupiter, "Giant"), 2 * k::au_km, .02, 200);
}

// The Sun, the planets and some small bodies with their positions from NASA/JPL.
void solarSystem(Sandbox &w) {
    for (auto &b : loadPlanets(findPath("data"))) w.add(real(b));
}

// Only the Sun, the Earth and the Moon, with the same data as the complete solar system.
void earthAndMoon(Sandbox &w) {
    for (auto &b : loadPlanets(findPath("data")))
        if (b.name == "Sun" || b.name == "Earth" || b.name == "Moon") w.add(real(b));
}

// ------------------------------------------------------------------ Real systems

// Agol and others (2021), table 2: orbits at the time BJD 2457257.93115525. The planets pass in front of the
// star when their longitude is 90 degrees.
void trappist(Sandbox &w) {
    struct {
        const char *name;
        double mass, radius, period, transit, x, y; // Earths, Earths, days, BJD - 2450000, e cos, e sin
    } list[] = {{"TRAPPIST-1 b", 1.374, 1.116, 1.510826, 7257.55044, -.00215, .00217},
                {"TRAPPIST-1 c", 1.308, 1.097, 2.421937, 7258.58728, .00055, .00001},
                {"TRAPPIST-1 d", .388, .788, 4.049219, 7257.06768, -.00496, .00267},
                {"TRAPPIST-1 e", .692, .920, 6.101013, 7257.82771, .00433, -.00461},
                {"TRAPPIST-1 f", 1.039, 1.045, 9.207540, 7257.07426, -.00840, -.00051},
                {"TRAPPIST-1 g", 1.321, 1.129, 12.352446, 7257.71462, .00380, .00128},
                {"TRAPPIST-1 h", .326, .755, 18.772866, 7249.60676, -.00365, -.00002}};

    w.add(measured(sunLike(.0898, "TRAPPIST-1"), .1192 * 695700, .000553, 2566));
    double inside = .0898 * k::Msun;
    for (auto &p : list) {
        inside += p.mass * k::Mearth;
        double T = p.period * k::day, e = std::hypot(p.x, p.y), peri = std::atan2(p.y, p.x);
        double a = std::cbrt(kmG * inside * T * T / (4 * k::pi * k::pi)); // third law of Kepler
        // Place at the transit, and from it the place at the start
        double f = k::pi / 2 - peri, E = 2 * std::atan(std::sqrt((1 - e) / (1 + e)) * std::tan(f / 2));
        double M = E - e * std::sin(E) + 2 * k::pi * (7257.93115525 - p.transit) / p.period;
        Thing t = planet(p.mass, {.21, .78, .01, 0}, p.name);
        orbit(w, measured(t, p.radius * k::Rearth / 1000), a, e, M * 180 / k::pi, peri * 180 / k::pi);
    }
}

// Doyle and others (2011): the first planet that was found around two stars.
void kepler16(Sandbox &w) {
    w.add(measured(sunLike(.6897, "Kepler-16 A"), .6489 * 695700, .148, 4450));
    orbit(w, measured(sunLike(.20255, "Kepler-16 B"), .22623 * 695700, .0057, 3311), .22431 * k::au_km,
          .15944, 0, 263);
    Thing p = planet(.333 * k::Mjup / k::Mearth, saturn, "Kepler-16 b");
    orbit(w, measured(p, .7538 * 69911), .7048 * k::au_km, .0069, 60, 318);
}

// In July 1992 the comet came as near as 1.33 radii to the centre of Jupiter, and it broke into 21 pieces.
// Two years later the pieces hit Jupiter.
void shoemakerLevy(Sandbox &w) {
    for (auto &b : loadPlanets(findPath("data")))
        if (b.name == "Jupiter") w.add(real(b));
    // Diameter 1.5 km, 600 kg/m^3 (Asphaug & Benz 1996). The orbit around Jupiter needs 2 years.
    Thing c =
        makeThing(Kind::Planet, 4 * k::pi / 3 * std::pow(750., 3) * 600, {0, .3, .7, 0}, "Shoemaker-Levy 9");
    c = measured(c, .75);
    double mu = kmG * w.s.things[0].mass, T = 2 * k::year, a = std::cbrt(mu * T * T / (4 * k::pi * k::pi));
    double nearest = 1.33 * 71492, hours = 3;
    orbit(w, c, a, 1 - nearest / a, -hours * 3600 / T * 360, 200);
    w.s.things.back().player = false;
}

// The first gravitational waves that were measured, on 14 September 2015 (Abbott and others 2016).
void blackHoles(Sandbox &w) {
    w.add(makeThing(Kind::BlackHole, 35.8 * k::Msun, {1, 0, 0, 0}, "Black hole A"));
    orbit(w, makeThing(Kind::BlackHole, 29.1 * k::Msun, {1, 0, 0, 0}, "Black hole B"), 1900);
}

// ------------------------------------------------------------------ What happens if...

// The birth of the Moon: a planet with 13 % of the total mass hits the young Earth.
void giantImpact(Sandbox &w) {
    double all = 1.02 * k::Mearth, m = .13 * all;
    uint32_t earth = w.add(makeThing(Kind::Planet, all - m, rocky, "Young Earth"));
    Thing t = makeThing(Kind::Planet, m, {.3, .7, 0, 0}, "Theia");
    // The impact has 1.02 times the escape speed, and the sine of the angle is 0.72. The angular momentum is
    // constant, thus the sideways distance at the start follows from the values at the contact.
    double D = w.s.things[0].radius + t.radius, V = 1.02 * fallSpeed(all, D), d = 60000;
    double u = std::sqrt(V * V - 2 * kmG * all * (1 / D - 1 / d)), side = D * V * .72 / u;
    beside(w, t, earth, {std::sqrt(d * d - side * side), side, 0}, {-u, 0, 0});
}

// An ice moon inside of the Roche limit of a giant planet. The tides break it, and a ring forms.
void moonTooNear(Sandbox &w) {
    uint32_t p = w.add(makeThing(Kind::Planet, 5.683e26, saturn, "Giant planet"));
    Thing moon = makeThing(Kind::Planet, 4 * k::pi / 3 * std::pow(300., 3) * 1.4e12, icy, "Icy moon");
    double roche = rocheLimit(moon, w.s.things[0].mass), a = .82 * roche;
    beside(w, moon, p, {a, 0, 0}, {0, std::sqrt(kmG * 5.683e26 / a), 0});
}

// A star passes a black hole with one million Suns so near that the tides break it.
void starAndBlackHole(Sandbox &w) {
    double M = 1e6 * k::Msun, nearest = 5e7, d = 5e8;
    uint32_t hole = w.add(makeThing(Kind::BlackHole, M, {1, 0, 0, 0}, "Black hole"));
    // The star falls on a parabola. r v sin(angle) is constant.
    double v = fallSpeed(M, d), side = nearest * fallSpeed(M, nearest) / v;
    beside(w, sunLike(1, "Star"), hole, {std::sqrt(d * d - side * side), side, 0}, {-v, 0, 0});
}

// Two stars fall towards each other and collide, but not exactly at the centre.
void twoSuns(Sandbox &w) {
    uint32_t a = w.add(sunLike(1.1, "Star A"));
    double d = 6e6;
    beside(w, sunLike(.8, "Star B"), a, {d, 3e5, 0}, {-fallSpeed(1.9 * k::Msun, d), 0, 0});
}

// Two neutron stars at a distance of 130 km. Gravitational waves bring them together in seconds.
void neutronStars(Sandbox &w) {
    w.add(makeThing(Kind::NeutronStar, 1.4 * k::Msun, {1, 0, 0, 0}, "Neutron star A"));
    orbit(w, makeThing(Kind::NeutronStar, 1.35 * k::Msun, {1, 0, 0, 0}, "Neutron star B"), 130);
}

// Two white dwarfs collide. Together they are heavier than the Chandrasekhar limit (1.44 Suns).
void whiteDwarfs(Sandbox &w) {
    uint32_t a = w.add(makeThing(Kind::WhiteDwarf, .9 * k::Msun, {0, .3, .7, 0}, "White dwarf A"));
    double d = 90000;
    beside(w, makeThing(Kind::WhiteDwarf, .7 * k::Msun, {0, .3, .7, 0}, "White dwarf B"), a, {d, 9000, 0},
           {-fallSpeed(1.6 * k::Msun, d), 0, 0});
}

// A star with 15 Suns and three planets. It explodes later: see starExplodes().
void giantStar(Sandbox &w) {
    w.add(sunLike(15, "Giant star"));
    orbit(w, planet(3, rocky, "Inner planet"), 4 * k::au_km, .02, 20);
    orbit(w, planet(2 * k::Mjup / k::Mearth, jupiter, "Middle planet"), 9 * k::au_km, .03, 150);
    orbit(w, planet(100, saturn, "Outer planet"), 18 * k::au_km, .02, 260);
}

// The later action of the system above: the giant star becomes a supernova.
void starExplodes(Sandbox &w) {
    for (auto &t : w.s.things)
        if (t.name == "Giant star") {
            w.explode(t.id);
            break;
        }
}

// A red dwarf flies through a system with four planets and disturbs their orbits.
void passingStar(Sandbox &w) {
    uint32_t star = w.add(sunLike(1, "Star"));
    orbit(w, planet(1, rocky, "Planet 1"), 1 * k::au_km, .02, 30);
    orbit(w, planet(k::Mjup / k::Mearth, jupiter, "Planet 2"), 5 * k::au_km, .04, 100);
    orbit(w, planet(95, saturn, "Planet 3"), 9.5 * k::au_km, .05, 220);
    orbit(w, planet(17, {.07, .25, .6, .08}, "Planet 4"), 19 * k::au_km, .03, 330);
    beside(w, sunLike(.4, "Red dwarf"), star, {-90 * k::au_km, 14 * k::au_km, 8 * k::au_km}, {13, 0, -1});
}

// Six giant planets with too little space between their orbits. The system is not stable.
void tooNear(Sandbox &w) {
    w.add(sunLike(1, "Star"));
    double a = 2 * k::au_km, angle = 0;
    const double mass[] = {1.2, 2.5, .8, 1.8, 1, 3};
    for (int i = 0; i < 6; ++i) {
        std::string name = "Giant " + std::to_string(i + 1);
        orbit(w, planet(mass[i] * k::Mjup / k::Mearth, jupiter, name.c_str()), a, .01, angle, 40. * i, .6 * i,
              77. * i);
        a *= 1.27;
        angle += 137.5; // the golden angle. The planets start at different sides of the star
    }
}

// Three equal stars follow each other on the same path with the shape of an 8 (Chenciner & Montgomery 2000).
void figureEight(Sandbox &w) {
    double L = k::au_km, V = std::sqrt(kmG * k::Msun / L);
    dvec3 r(.97000436, -.24308753, 0), v(.93240737, .86473146, 0);
    dvec3 places[] = {r, -r, dvec3(0)}, speeds[] = {v / 2., v / 2., -v};
    w.opt.relativity = false; // the path is exact only for the law of Newton
    for (int i = 0; i < 3; ++i) {
        Thing t = sunLike(1, i == 0 ? "Star A" : i == 1 ? "Star B" : "Star C");
        t.r = places[i] * L;
        t.v = -speeds[i] * V;
        w.add(t);
    }
}

// Two groups of asteroids go around the Sun with Jupiter, 60 degrees in front of it and behind it.
void trojans(Sandbox &w) {
    double a = 5.2 * k::au_km;
    uint32_t star = w.add(sunLike(1, "Star"));
    orbit(w, planet(k::Mjup / k::Mearth, jupiter, "Giant"), a, .02);
    Rng g{7};
    double mu = kmG * w.find(star)->mass;
    for (int i = 0; i < 900; ++i) {
        Piece p;
        p.stuff = g.uniform() < .8 ? Piece::Rock : Piece::Ice;
        p.mass = 6e17;
        p.radius = pieceRadius(p.mass, p.stuff);
        p.id = w.s.next++;
        double angle = (i % 2 ? 60 : -60) + 9 * g.normal();
        double shape = .04 * g.uniform(), peri = g.range(0, 360);
        const double d = k::pi / 180;
        Elements e{a * (1 + .004 * g.normal()), shape, .12 * g.uniform(), g.range(0, 2 * k::pi), 0, 0};
        e.peri = peri * d - e.node;
        e.M = (angle - peri) * d;
        stateFromElements(mu, e, p.r, p.v);
        p.r += w.s.things[0].r;
        p.v += w.s.things[0].v;
        w.s.pieces.push_back(p);
    }
}

// ------------------------------------------------------------------ Only for the missions

// A planet like Saturn, but without rings.
void lonelyGiant(Sandbox &w) { w.add(makeThing(Kind::Planet, 5.683e26, saturn, "Giant planet")); }

// The Earth before the collision that made the Moon. It has 89 % of its present mass.
void youngEarth(Sandbox &w) { w.add(makeThing(Kind::Planet, .887 * k::Mearth, rocky, "Young Earth")); }

// A planet and an asteroid that will hit it.
void asteroidComes(Sandbox &w) {
    uint32_t earth = w.add(planet(1, rocky, "Home planet"));
    // An asteroid with a diameter of 800 km. It hits the planet after 12 days.
    Thing a = makeThing(Kind::Planet, 4 * k::pi / 3 * std::pow(400., 3) * 3e12, {.1, .9, 0, 0}, "Intruder");
    double d = 1.2e7, M = w.s.things[0].mass + a.mass, far = 11.5, v = std::sqrt(far * far + 2 * kmG * M / d);
    beside(w, a, earth, dvec3(-.82, .57, .05) * (d / std::sqrt(.82 * .82 + .57 * .57 + .05 * .05)),
           dvec3(.82, -.57, -.05) * (v / std::sqrt(.82 * .82 + .57 * .57 + .05 * .05)) +
               dvec3(.003, .003, 0));
}

// A brown dwarf that is a little too light to be a star.
void brownDwarf(Sandbox &w) { w.add(makeThing(Kind::BrownDwarf, 66 * k::Mjup, gas, "Brown dwarf")); }

void whiteDwarf(Sandbox &w) {
    w.add(makeThing(Kind::WhiteDwarf, 1.1 * k::Msun, {0, .3, .7, 0}, "White dwarf"));
}
} // namespace

// The list of all start systems: group, name, text, time speed, width of the first picture, object in the
// centre, and the function that adds the objects.
const std::vector<Setup> &setups() {
    constexpr double au = k::au_km, day = k::day, year = k::year;
    static const std::vector<Setup> list{
        {Setup::Build, "One star", "A star like the Sun. Give it planets.", 20 * day, 5 * au, "Star",
         oneStar},
        {Setup::Build, "Empty space", "Nothing is here. The first object is yours.", 20 * day, 4 * au, "",
         empty},
        {Setup::Build, "Two stars",
         "They go around each other in 37 days. Planets are stable only far outside "
         "or very near to one of the stars.",
         4 * day, 2.4 * au, "", twoStars},
        {Setup::Build, "A star and a giant", "The planet has the mass of 3 Jupiters.", 30 * day, 7 * au,
         "Star", starAndGiant},
        {Setup::Build, "Solar system",
         "The Sun, all planets, the Moon, Pluto and four asteroids on 1 January "
         "2025. What happens if you add a star?",
         15 * day, 5 * au, "Sun", solarSystem},
        {Setup::Build, "Earth and Moon", "With the real distances and speeds.", 1.5 * day, 2.1e6, "Earth",
         earthAndMoon},

        {Setup::Real, "TRAPPIST-1",
         "Seven rocky planets around a red dwarf star. All orbits are smaller than "
         "the orbit of Mercury. Data: Agol and others (2021).",
         .3 * day, .15 * au, "TRAPPIST-1", trappist},
        {Setup::Real, "Kepler-16", "The first known planet with two suns. Data: Doyle and others (2011).",
         5 * day, 2 * au, "", kepler16},
        {Setup::Real, "Shoemaker-Levy 9",
         "In July 1992 this comet came too near to Jupiter. It became a chain of pieces: zoom in to see it.",
         3600, 4.5e5, "Shoemaker-Levy 9", shoemakerLevy},
        {Setup::Real, "Gravitational waves",
         "Two black holes with 35.8 and 29.1 Suns become one: GW150914, "
         "the first gravitational waves that were measured.",
         .4, 5200, "", blackHoles},

        {Setup::Watch, "Birth of the Moon",
         "A small planet hits the young Earth. A disc forms, and a moon "
         "grows in it after some weeks.",
         .7 * day, 1.3e5, "Young Earth", giantImpact},
        {Setup::Watch, "A moon too near",
         "The tides of the giant planet are stronger than the gravity of the "
         "moon. It breaks and becomes a ring.",
         5 * 3600, 5e5, "Giant planet", moonTooNear},
        {Setup::Watch, "Star and black hole",
         "The black hole has a million Suns. It pulls the star apart, "
         "and a part of the gas falls in.",
         2 * day, 1.1e9, "Black hole", starAndBlackHole},
        {Setup::Watch, "Two suns collide", "They fall together at 700 km/s and become one star.", 3600, 1.4e7,
         "", twoSuns},
        {Setup::Watch, "Two neutron stars",
         "Gravitational waves take energy from the orbit. The stars become "
         "one, and gold forms.",
         .06, 420, "", neutronStars},
        {Setup::Watch, "Two white dwarfs", "Together they are heavier than 1.44 Suns.", 12, 2.2e5, "",
         whiteDwarfs},
        {Setup::Watch, "Supernova", "The core of a giant star collapses. What happens to its planets?",
         .4 * year, 45 * au, "", giantStar, 1.6 * year, "The core of the star collapses", starExplodes},
        {Setup::Watch, "A star passes by", "A red dwarf star comes near to a planetary system.", 3 * year,
         60 * au, "Star", passingStar},
        {Setup::Watch, "Too near to each other", "Six giant planets. Their orbits are not stable.", 4 * year,
         18 * au, "Star", tooNear},
        {Setup::Watch, "Three equal stars", "They follow each other on a path with the shape of an 8.",
         25 * day, 3.2 * au, "", figureEight},
        {Setup::Watch, "Trojan asteroids", "900 asteroids share the orbit of a giant planet.", 1.5 * year,
         14 * au, "Star", trojans},

        {Setup::Hidden, "A giant without rings", "It has the mass of Saturn.", 7200, 6e5, "Giant planet",
         lonelyGiant},
        {Setup::Hidden, "The young Earth", "It has no moon.", .7 * day, 1.6e5, "Young Earth", youngEarth},
        {Setup::Hidden, "An asteroid comes", "It has a diameter of 800 km.", .8 * day, 4.6e7, "Home planet",
         asteroidComes},
        {Setup::Hidden, "A brown dwarf", "It has the mass of 66 Jupiters.", 7200, 6e6, "Brown dwarf",
         brownDwarf},
        {Setup::Hidden, "A heavy white dwarf", "It has the mass of 1.1 Suns.", 30, 4e5, "White dwarf",
         whiteDwarf}};
    return list;
}

int findSetup(const std::string &name) {
    auto &all = setups();
    for (size_t i = 0; i < all.size(); ++i)
        if (name == all[i].name) return int(i);
    return -1;
}

Sandbox startSystem(const Setup &s) {
    Sandbox w;
    s.build(w);
    // Stop the centre of mass, and put it at the origin. Otherwise the system leaves the picture.
    double M = 0;
    dvec3 R(0), V(0);
    auto sum = [&](auto &list) {
        for (auto &t : list) {
            M += t.mass;
            R += t.mass * t.r;
            V += t.mass * t.v;
        }
    };
    sum(w.s.things);
    sum(w.s.pieces);
    if (M > 0) {
        auto shift = [&](auto &list) {
            for (auto &t : list) {
                t.r -= R / M;
                t.v -= V / M;
            }
        };
        shift(w.s.things);
        shift(w.s.pieces);
    }
    w.load(w.s);
    return w;
}
} // namespace qc
