#include "solar.h"
#include "../core/constants.h"
#include <cmath>
#include <cstring>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>

namespace qc {
static constexpr double deg = k::pi / 180;

// Sources: NASA planetary fact sheets; IAU WGCCRE report (rotation); published magnetic field models.
const std::vector<BodyInfo> &bodyInfo() {
    static const std::vector<BodyInfo> t{
        {"Sun",
         "",
         "Star",
         695700,
         0,
         286.13,
         63.87,
         84.176,
         14.1844,
         2e-7,
         1e-4,
         6,
         5772,
         0,
         "8k_sun.jpg",
         {1, .9, .75},
         {0, 0, 0},
         0,
         0,
         "99.86 % of the mass of the solar system. It changes 4 million tonnes of matter to energy each "
         "second."},
        {"Mercury",
         "Sun",
         "Planet",
         2440.5,
         0,
         281.0103,
         61.4155,
         329.5988,
         6.1385108,
         5e-5,
         1.9e-7,
         0,
         440,
         .142,
         "8k_mercury.jpg",
         {.6, .56, .52},
         {0, 0, 0},
         0,
         0,
         "Its perihelion moves 43 arcseconds per century because of general relativity."},
        {"Venus",
         "Sun",
         "Planet",
         6051.8,
         0,
         272.76,
         67.16,
         160.20,
         -1.4813688,
         4.4e-6,
         0,
         0,
         737,
         .689,
         "4k_venus_atmosphere.jpg",
         {.93, .85, .7},
         {1.0, .85, .6},
         15.9,
         1.4,
         "The CO2 atmosphere makes a surface pressure of 92 bar."},
        {"Earth",
         "Sun",
         "Planet",
         6378.137,
         .00335281,
         0,
         90,
         190.147,
         360.9856235,
         1.08263e-3,
         3.0e-5,
         9.6,
         288,
         .306,
         "8k_earth_daymap.jpg",
         {.2, .35, .6},
         {.175, .409, 1.0},
         8.5,
         1,
         "The only place with known life."},
        {"Moon",
         "Earth",
         "Moon",
         1737.4,
         .0012,
         269.9949,
         66.5392,
         38.3213,
         13.17635815,
         2.03e-4,
         0,
         0,
         250,
         .12,
         "8k_moon.jpg",
         {.5, .48, .46},
         {0, 0, 0},
         0,
         0,
         "It moves away from the Earth by 3.8 cm each year."},
        {"Mars",
         "Sun",
         "Planet",
         3396.19,
         .00589,
         317.68143,
         52.88650,
         176.630,
         350.89198226,
         1.9605e-3,
         0,
         0,
         210,
         .17,
         "8k_mars.jpg",
         {.75, .42, .25},
         {.9, .6, .4},
         11.1,
         .25,
         "Olympus Mons is 22 km high."},
        {"Jupiter",
         "Sun",
         "Planet",
         71492,
         .06487,
         268.056595,
         64.495303,
         284.95,
         870.5360,
         14.736e-3,
         4.28e-4,
         9.6,
         165,
         .538,
         "8k_jupiter.jpg",
         {.8, .7, .58},
         {.7, .75, .9},
         27,
         .35,
         "It has more mass than all the other planets together (x 2.5)."},
        {"Saturn",
         "Sun",
         "Planet",
         60268,
         .09796,
         40.589,
         83.537,
         38.90,
         810.7939024,
         16.298e-3,
         2.15e-5,
         0.01,
         134,
         .499,
         "8k_saturn.jpg",
         {.88, .8, .62},
         {.8, .75, .6},
         59.5,
         .3,
         "Its mean density is less than the density of water."},
        {"Uranus",
         "Sun",
         "Planet",
         25559,
         .02293,
         257.311,
         -15.175,
         203.81,
         -501.1600928,
         3.5107e-3,
         2.28e-5,
         58.6,
         76,
         .488,
         "2k_uranus.jpg",
         {.65, .85, .9},
         {.5, .85, 1},
         27.7,
         .5,
         "It rotates on its side. The axis tilt is 98 degrees."},
        {"Neptune",      "Sun",        "Planet", 24764,       .0171,
         299.36,         43.46,        253.18,   536.3128492, 3.5358e-3,
         1.42e-5,        46.9,         72,       .442,        "2k_neptune.jpg",
         {.3, .45, .95}, {.35, .6, 1}, 19.7,     .5,          "Its winds have speeds of up to 2100 km/h."},
        {"Pluto",
         "Sun",
         "Dwarf planet",
         1188.3,
         0,
         132.993,
         -6.163,
         302.695,
         56.3625225,
         0,
         0,
         0,
         44,
         .52,
         "",
         {.78, .66, .54},
         {.5, .65, 1},
         18,
         .02,
         "Pluto and Charon always show the same side to each other."},
        {"Ceres",
         "Sun",
         "Dwarf planet",
         473,
         .075,
         291.418,
         66.764,
         170.650,
         952.1532,
         0,
         0,
         0,
         168,
         .09,
         "4k_ceres_fictional.jpg",
         {.42, .4, .38},
         {0, 0, 0},
         0,
         0,
         "It has one third of the mass of the asteroid belt. (The texture is an artist's version.)"},
        {"Pallas",  "Sun", "Asteroid", 256,
         .15,       33,    -3,         38,
         1105.8036, 0,     0,          0,
         164,       .15,   "",         {.45, .45, .46},
         {0, 0, 0}, 0,     0,          "Its orbit has an inclination of 35 degrees."},
        {"Vesta",      "Sun",   "Asteroid", 262.7,
         .18,          309.031, 42.235,     285.39,
         1617.3329428, 0,       0,          0,
         170,          .42,     "",         {.62, .58, .52},
         {0, 0, 0},    0,       0,          "The brightest asteroid. The Dawn spacecraft visited it."},
        // Radius: Brozovic and others (2018). It turns slowly and also tumbles.
        {"Apophis",
         "Sun",
         "Asteroid",
         .17,
         .2,
         90,
         -60,
         0,
         -282.7,
         0,
         0,
         0,
         280,
         .3,
         "",
         {.56, .50, .43},
         {0, 0, 0},
         0,
         0,
         "On 13 April 2029 it passes the Earth nearer than the geostationary satellites. This changes its "
         "orbit. Thus its position after 2029 is not accurate."},
        {"Phobos",  "Mars", "Moon", 11.08,
         .15,       0,      0,      0,
         0,         0,      0,      0,
         233,       .07,    "",     {.42, .37, .33},
         {0, 0, 0}, 0,      0,      "It will hit Mars or break apart in approximately 50 million years."},
        {"Deimos",  "Mars", "Moon", 6.2,
         .15,       0,      0,      0,
         0,         0,      0,      0,
         233,       .07,    "",     {.5, .45, .4},
         {0, 0, 0}, 0,      0,      "The smaller moon of Mars."},
        {"Io",      "Jupiter", "Moon", 1821.5,
         0,         0,         0,      0,
         0,         0,         0,      0,
         110,       .63,       "",     {.9, .82, .42},
         {0, 0, 0}, 0,         0,      "Tides from Jupiter heat it. It has more than 400 active volcanoes."},
        {"Europa",  "Jupiter", "Moon", 1560.8,
         0,         0,         0,      0,
         0,         0,         0,      0,
         102,       .67,       "",     {.85, .8, .72},
         {0, 0, 0}, 0,         0,      "A salt-water ocean is below its ice."},
        {"Ganymede", "Jupiter", "Moon", 2631.2,
         0,          0,         0,      0,
         0,          0,         7.2e-7, 4,
         110,        .43,       "",     {.6, .55, .5},
         {0, 0, 0},  0,         0,      "The largest moon, and the only moon with its own magnetic field."},
        {"Callisto", "Jupiter", "Moon", 2410.3,
         0,          0,         0,      0,
         0,          0,         0,      0,
         134,        .17,       "",     {.42, .38, .34},
         {0, 0, 0},  0,         0,      "Its surface is 4 billion years old."},
        {"Mimas",   "Saturn", "Moon", 198.2,
         0,         0,        0,      0,
         0,         0,        0,      0,
         64,        .96,      "",     {.8, .8, .8},
         {0, 0, 0}, 0,        0,      "One crater is one third of its width."},
        {"Enceladus", "Saturn", "Moon", 252.1,
         0,           0,        0,      0,
         0,           0,        0,      0,
         75,          .99,      "",     {.95, .97, 1},
         {0, 0, 0},   0,        0,      "Water jets come from cracks near its south pole."},
        {"Tethys",  "Saturn", "Moon", 531.1,
         0,         0,        0,      0,
         0,         0,        0,      0,
         86,        .8,       "",     {.85, .85, .84},
         {0, 0, 0}, 0,        0,      "Almost pure water ice."},
        {"Dione",   "Saturn", "Moon", 561.4,
         0,         0,        0,      0,
         0,         0,        0,      0,
         87,        .7,       "",     {.78, .78, .77},
         {0, 0, 0}, 0,        0,      "It has bright ice cliffs."},
        {"Rhea",    "Saturn", "Moon", 763.8,
         0,         0,        0,      0,
         0,         0,        0,      0,
         76,        .7,       "",     {.76, .75, .73},
         {0, 0, 0}, 0,        0,      "The second-largest moon of Saturn."},
        {"Titan",
         "Saturn",
         "Moon",
         2574.7,
         0,
         0,
         0,
         0,
         0,
         0,
         0,
         0,
         94,
         .22,
         "",
         {.85, .6, .28},
         {1, .65, .3},
         40,
         1.2,
         "It has a thick nitrogen atmosphere and lakes of methane."},
        {"Iapetus", "Saturn", "Moon", 734.5,
         0,         0,        0,      0,
         0,         0,        0,      0,
         110,       .3,       "",     {.55, .5, .43},
         {0, 0, 0}, 0,        0,      "One side is dark and the other side is bright."},
        {"Ariel",   "Uranus", "Moon", 578.9,
         0,         0,        0,      0,
         0,         0,        0,      0,
         60,        .39,      "",     {.65, .64, .62},
         {0, 0, 0}, 0,        0,      "The brightest moon of Uranus."},
        {"Umbriel", "Uranus", "Moon", 584.7,
         0,         0,        0,      0,
         0,         0,        0,      0,
         75,        .21,      "",     {.4, .4, .4},
         {0, 0, 0}, 0,        0,      "The darkest large moon of Uranus."},
        {"Titania", "Uranus", "Moon", 788.9,
         0,         0,        0,      0,
         0,         0,        0,      0,
         70,        .27,      "",     {.58, .54, .5},
         {0, 0, 0}, 0,        0,      "The largest moon of Uranus."},
        {"Oberon",  "Uranus", "Moon", 761.4,
         0,         0,        0,      0,
         0,         0,        0,      0,
         75,        .23,      "",     {.52, .47, .44},
         {0, 0, 0}, 0,        0,      "The most distant large moon of Uranus."},
        {"Miranda", "Uranus", "Moon", 235.8,
         0,         0,        0,      0,
         0,         0,        0,      0,
         60,        .32,      "",     {.6, .6, .6},
         {0, 0, 0}, 0,        0,      "It has a cliff 20 km high."},
        {"Triton",  "Neptune", "Moon", 1352.6,
         0,         0,         0,      0,
         0,         0,         0,      0,
         38,        .76,       "",     {.82, .75, .72},
         {0, 0, 0}, 0,         0,      "It orbits opposite to the rotation of Neptune."},
        {"Charon",  "Pluto", "Moon", 606,
         0,         0,       0,      0,
         0,         0,       0,      0,
         53,        .3,      "",     {.55, .53, .52},
         {0, 0, 0}, 0,       0,      "It has one eighth of the mass of Pluto."}};
    return t;
}

// Finds a body by its name. The list is short, thus a simple search is sufficient.
const BodyInfo *infoFor(const std::string &n) {
    for (auto &b : bodyInfo())
        if (n == b.name) return &b;
    return nullptr;
}

// Turns a vector around the x axis by the tilt of the Earth's axis (23.4 degrees).
// Star catalogues use the equator of the Earth. The planets data use the plane of the Earth's orbit.
dvec3 equatorialToEcliptic(dvec3 v) {
    double c = cos(k::obliquity), s = sin(k::obliquity);
    return {v.x, c * v.y + s * v.z, -s * v.y + c * v.z};
}

// Direction of the north pole of a body, from right ascension and declination.
static dvec3 poleOf(const BodyInfo &b) {
    double a = b.poleRa * deg, d = b.poleDec * deg;
    return equatorialToEcliptic({cos(d) * cos(a), cos(d) * sin(a), sin(d)});
}

// The orientation of a body at a date (IAU model). The pole is constant.
// The angle W of the prime meridian increases at a constant rate.
dmat3 bodyRotation(const BodyInfo &b, double jd) {
    double a = b.poleRa * deg, d = b.poleDec * deg,
           W = std::fmod(b.w0 + b.wRate * (jd - k::J2000), 360.0) * deg;
    dvec3 pole{cos(d) * cos(a), cos(d) * sin(a), sin(d)}, node{-sin(a), cos(a), 0},
        east = glm::cross(pole, node); // node = ascending node of the body equator
    dvec3 x = cos(W) * node + sin(W) * east, y = glm::cross(pole, x);
    return dmat3(equatorialToEcliptic(x), equatorialToEcliptic(y), equatorialToEcliptic(pole));
}

// A short name, because the functions below have many numbers. An empty field gives 0.
static double N(const std::string &s) { return toNumber(s); }

// Reads the start states from NASA JPL Horizons (km, km/s, ecliptic J2000).
std::vector<Body> loadPlanets(const std::string &f, bool apophis) {
    std::vector<Body> v;
    for (auto &r : readCsv(f + "/planets.csv")) {
        if (r.size() < 8 || (r[0] == "Apophis" && !apophis)) continue; // a line can be incomplete
        Body b;
        b.name = r[0];
        b.gm = N(r[1]);
        b.r = {N(r[2]), N(r[3]), N(r[4])};
        b.v = {N(r[5]), N(r[6]), N(r[7])};
        if (auto *i = infoFor(b.name)) b.radius = i->radius;
        v.push_back(b);
    }
    return v;
}

// Calculates the constants of the orbit from the state at the epoch.
// Each moon moves on an ellipse. The flat shape of its planet turns this ellipse slowly.
void Moon::prepare(double parentGm) {
    mu = parentGm;
    changed = false;
    h = glm::normalize(glm::cross(r0, v0));
    double R = glm::length(r0);
    dvec3 ev = glm::cross(v0, glm::cross(r0, v0)) / mu - r0 / R;
    e = glm::length(ev);
    a = 1 / (2 / R - glm::dot(v0, v0) / mu);
    p = e > 1e-9 ? ev / e : r0 / R;
    q = glm::cross(h, p);
    double nu = std::atan2(glm::dot(r0, q), glm::dot(r0, p)),
           E = 2 * std::atan(std::sqrt((1 - e) / (1 + e)) * std::tan(nu / 2));
    M0 = E - e * sin(E);
    // The flat shape (J2) of the planet turns the orbit plane and the ellipse slowly.
    const BodyInfo *b = infoFor(parent);
    pole = poleOf(*b);
    double ci = glm::dot(h, pole), g = 1.5 * n * b->j2 * std::pow(b->radius / a, 2);
    node = -g * ci;
    apsis = g * (2 - 2.5 * (1 - ci * ci));
    // The rate in the file comes from true angles. Correct it for the oval shape of the orbit, with the JPL
    // position at the check date.
    for (int i = 0; i < 4; ++i) {
        dvec3 m = position(checkJd);
        double d = std::atan2(glm::dot(glm::cross(m, check), h), glm::dot(m, check));
        n += d / ((checkJd - k::epoch) * 86400);
    }
}

// Turns the vector v by the angle a (radians) around the unit vector k_.
static dvec3 turn_(dvec3 v, dvec3 k_, double a) {
    return v * cos(a) + glm::cross(k_, v) * sin(a) + k_ * glm::dot(k_, v) * (1 - cos(a));
} // Rodrigues formula

// Kepler position in the start plane, then two slow rotations: the ellipse turns in its plane,
// and the plane turns around the pole of the planet.
dvec3 Moon::position(double jd) const {
    if (changed) { // the player changed the gravity: a simple two-body orbit
        dvec3 r2, v2;
        propagate(mu, r1, v1, (jd - t1) * 86400, r2, v2);
        return r2;
    }
    double t = (jd - k::epoch) * 86400, E = solveKepler(M0 + (n - apsis - node * glm::dot(h, pole)) * t, e);
    dvec3 r = a * ((cos(E) - e) * p + std::sqrt(1 - e * e) * sin(E) * q);
    return turn_(turn_(r, h, std::fmod(apsis * t, 2 * k::pi)), pole, std::fmod(node * t, 2 * k::pi));
}

void Moon::changeGravity(double jd, double factor) {
    // The speed is the difference of two places. One second before and after the date is short enough: Phobos
    // moves 2 km in one second, on an orbit with a radius of 9376 km.
    const double s = 1 / 86400.;
    dvec3 place = position(jd), speed = (position(jd + s) - position(jd - s)) / 2.;
    r1 = place;
    v1 = speed;
    t1 = jd;
    mu *= factor;
    changed = true;
    h = glm::normalize(glm::cross(r1, v1));
    a = 1 / (2 / glm::length(r1) - glm::dot(v1, v1) / mu); // from the energy. Negative: the moon escapes
    n = std::sqrt(mu / std::pow(std::abs(a), 3));
}

// Reads the moons and calculates their orbit constants.
std::vector<Moon> loadMoons(const std::string &f, const std::vector<Body> &planets) {
    // The planets.csv file has the mass of planet plus moons, thus use the mass of the planet alone.
    auto gmOf = [&](const std::string &n) {
        if (n == "Jupiter") return 126686531.9;
        if (n == "Saturn") return 37931206.2;
        if (n == "Uranus") return 5793951.3;
        if (n == "Neptune") return 6835099.97;
        if (n == "Pluto") return 869.33;
        for (auto &b : planets)
            if (b.name == n) return b.gm;
        return 1.0;
    };
    std::vector<Moon> v;
    for (auto &r : readCsv(f + "/moons.csv")) {
        if (r.size() < 15 || !infoFor(r[1])) continue; // incomplete, or the planet is not known
        Moon m;
        m.name = r[0];
        m.parent = r[1];
        m.gm = N(r[2]);
        m.radius = N(r[3]);
        m.r0 = {N(r[4]), N(r[5]), N(r[6])};
        m.v0 = {N(r[7]), N(r[8]), N(r[9])};
        m.n = N(r[10]);
        m.check = {N(r[11]), N(r[12]), N(r[13])};
        m.checkJd = N(r[14]);
        m.prepare(gmOf(m.parent) + m.gm);
        v.push_back(m);
    }
    return v;
}

// Calculates the state at the perihelion. From there, propagate() can go to any date.
static void start(SmallBody &s) {
    s.mu = realSunMu;
    orbitAxes(s.i, s.node, s.peri, s.axisP, s.axisQ);
    s.r0 = s.axisP * s.q;
    s.v0 = s.axisQ * std::sqrt(s.mu * (1 + s.e) / s.q);
    s.t0 = s.tp;
} // state at the perihelion

void SmallBody::changeGravity(double jd, double newMu) {
    dvec3 v, r = smallBodyPosition(*this, jd, &v);
    passages.clear(); // the known passages belong to the real orbit
    r0 = r;
    v0 = v;
    t0 = jd;
    mu = newMu;
    // The elements of the new orbit, for the asteroids on the graphics card. The eccentricity vector points
    // to the perihelion. The energy gives the semi-major axis a.
    const double R = glm::length(r), rv = glm::dot(r, v);
    const dvec3 h = glm::cross(r, v), ev = glm::cross(v, h) / mu - r / R;
    e = glm::length(ev);
    double inverse = 2 / R - glm::dot(v, v) / mu; // 1 / a. Zero is a parabola: its a is infinite
    if (std::abs(inverse) < 1e-9) inverse = 1e-9;
    a = 1 / inverse;
    q = a * (1 - e);
    axisP = e > 1e-9 ? ev / e : r / R;
    axisQ = glm::cross(glm::normalize(h), axisP);
    // The time since the perihelion: Kepler's equation, for an ellipse or for a hyperbola
    const double s = rv / std::sqrt(mu * std::abs(a)), c = 1 - R / a,
                 n = std::sqrt(mu / std::pow(std::abs(a), 3)),
                 M = a > 0 ? std::atan2(s, c) - s : s - std::asinh(s / e);
    tp = jd - M / n;
}

// Position of an asteroid or comet on its two-body orbit around the Sun. For a comet with more than one
// passage, the orbit of the nearest passage is valid. In the middle between two passages, far from the Sun,
// the result moves slowly from the old orbit to the new one. Thus the comet does not jump.
dvec3 smallBodyPosition(const SmallBody &b, double jd, dvec3 *vel) {
    dvec3 r, v;
    if (b.passages.size() < 2)
        propagate(b.mu, b.r0, b.v0, jd - b.t0, r, v);
    else {
        size_t i = 0; // passages i and i + 1 are before and after the date
        while (i + 2 < b.passages.size() && jd > b.passages[i + 1].tp) ++i;
        const SmallBody &p = b.passages[i], &q = b.passages[i + 1];
        // w goes from 0 (orbit p) to 1 (orbit q). dw is its change for each day.
        double width = (q.tp - p.tp) / 4, x = std::clamp((jd - (p.tp + q.tp) / 2) / width + .5, 0., 1.),
               w = x * x * (3 - 2 * x), dw = 6 * x * (1 - x) / width;
        dvec3 r2, v2;
        propagate(p.mu, p.r0, p.v0, jd - p.t0, r, v);
        propagate(q.mu, q.r0, q.v0, jd - q.t0, r2, v2);
        v = glm::mix(v, v2, w) + (r2 - r) * dw; // the derivative of the line below
        r = glm::mix(r, r2, w);
    }
    if (vel) *vel = v;
    return r;
}

// Reads the JPL small-body elements. The mean motion n changes the mean anomaly into a perihelion date.
std::vector<SmallBody> loadAsteroids(const std::string &f) {
    std::vector<SmallBody> v;
    for (auto &r : readCsv(f + "/asteroids.csv")) {
        if (r.size() < 10) continue;
        SmallBody s{};
        s.name = r[0];
        s.epoch = N(r[1]);
        s.e = N(r[2]);
        s.a = N(r[3]);
        s.i = N(r[4]) * deg;
        s.node = N(r[5]) * deg;
        s.peri = N(r[6]) * deg;
        if (s.e >= 1 || s.a <= 0) continue;
        s.q = s.a * (1 - s.e);
        double n = std::sqrt(realSunMu / (s.a * s.a * s.a));
        s.tp = s.epoch - N(r[7]) * deg / n;
        s.H = N(r[8]);
        s.cls = r[9];
        start(s);
        v.push_back(s);
    }
    return v;
}

// Reads the comets. Their file gives the perihelion date directly. Lines with the same name are different
// passages of one comet.
std::vector<SmallBody> loadComets(const std::string &f) {
    std::vector<SmallBody> v;
    for (auto &r : readCsv(f + "/comets.csv")) {
        if (r.size() < 10) continue;
        SmallBody s{};
        s.name = r[0];
        s.epoch = N(r[1]);
        s.e = N(r[2]);
        s.q = N(r[3]);
        s.i = N(r[4]) * deg;
        s.node = N(r[5]) * deg;
        s.peri = N(r[6]) * deg;
        if (s.q <= 0 || s.e < 0) continue;
        s.tp = N(r[7]);
        s.H = N(r[8]);
        s.comet = true;
        s.cls = "comet";
        s.a = std::abs(s.e - 1) > 1e-9 ? s.q / (1 - s.e) : 1e9;
        start(s);
        if (!v.empty() && v.back().name == s.name) {
            SmallBody &c = v.back(), first = c;
            if (c.passages.empty()) c.passages.push_back(first);
            c.passages.push_back(s);
        } else
            v.push_back(s);
    }
    return v;
}

// Reads the HYG star catalogue: 8 floats for each star (position, velocity, magnitude, colour).
std::vector<Star> loadStars(const std::string &f) {
    std::ifstream in(f + "/stars.bin", std::ios::binary);
    std::vector<Star> v;
    float d[8];
    while (in.read(reinterpret_cast<char *>(d), 32)) {
        Star s;
        s.pos = vec3(equatorialToEcliptic({d[0], d[1], d[2]}));
        s.vel = vec3(equatorialToEcliptic({d[3], d[4], d[5]}));
        s.absMag = d[6];
        s.bv = d[7];
        v.push_back(s);
    }
    return v;
}

// Reads the names of the bright stars.
std::vector<StarName> loadStarNames(const std::string &f) {
    std::vector<StarName> v;
    for (auto &r : readCsv(f + "/star_names.csv"))
        if (r.size() > 2) v.push_back({int(N(r[0])), r[1], r[2]});
    return v;
}

// The bubble of the solar wind. The wind of the Sun has 5 protons in each cm^3 at 1 au and flows with
// 440 km/s. Its pressure falls with 1 / r^2. The gas around the Sun presses back with 0.18 pPa (thermal,
// magnetic and the motion of the Sun through the cloud). The two are equal at the termination shock.
// For another star, the wind follows its light: L = M^3.5, and the pressure of a wind grows with the
// square root of its power. The model does not know young stars, which lose much more mass.
double terminationShock(double massSuns) {
    const double light = std::pow(std::clamp(massSuns, .05, 50.), 3.5);
    const double pWind = 5e6 * k::mp * 440e3 * 440e3 * std::sqrt(light), pGas = 1.8e-13;
    return std::sqrt(pWind / pGas) * k::au_km;
}

// Surface temperature of a star from its colour index B-V (Ballesteros 2012).
double colourTemperature(double bv) { return 4600 * (1 / (0.92 * bv + 1.7) + 1 / (0.92 * bv + 0.62)); }
} // namespace qc
