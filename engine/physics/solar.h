// Data of the solar system: physical properties, rotation, moons, asteroids, comets, stars.
#pragma once
#include "orbit.h"

namespace qc {
struct BodyInfo {
    const char *name, *parent, *type;
    double radius, flattening;         // equatorial radius in km
    double poleRa, poleDec, w0, wRate; // IAU rotation: degrees, degrees per day
    double j2, fieldT, fieldTilt;      // gravity oblateness; magnetic field at the equator (T); tilt (deg)
    double tempK, albedo;
    const char *texture;
    vec3 colour; // mean temperature, reflectivity
    vec3 airColour;
    double airHeight, airDensity; // atmosphere: scatter colour, scale height (km), strength
    const char *fact;
};

// The wind of a star blows a bubble into the gas between the stars. This function gives the distance of
// the termination shock, where the wind becomes slower than sound: the pressure of the wind there is
// equal to the pressure of the gas outside. `massSuns` is the mass of the star in Suns. The heliopause,
// the outer border of the bubble, is 1.28 times farther. Voyager 1 measured 94 au and 121.6 au.
double terminationShock(double massSuns); // km

const std::vector<BodyInfo> &bodyInfo();
const BodyInfo *infoFor(const std::string &name);
// Rotation matrix from the body axes (z = pole, x = prime meridian) to ecliptic J2000 axes.
dmat3 bodyRotation(const BodyInfo &b, double jd);
dvec3 equatorialToEcliptic(dvec3 v);

// The Sun, planets, Moon, Pluto and the large asteroids. The small asteroid Apophis is the last one, and it
// is only in the list if the caller asks for it.
std::vector<Body> loadPlanets(const std::string &folder, bool apophis = false);

struct Moon {
    std::string name, parent;
    double gm, radius, n;
    dvec3 r0, v0;
    dvec3 check;
    double checkJd; // state at the epoch
    double a, e, M0, apsis, node;
    dvec3 p, q, h, pole; // set by prepare()
    double mu = 0;       // gravity of the planet and the moon, km^3/s^2
    void prepare(double parentGm);
    dvec3 position(double jd) const; // km, relative to the parent planet

    // The gravity becomes `factor` times as strong at this date. The moon then continues on a new orbit from
    // its present place, with its present speed. With less than half of the gravity, most moons escape.
    void changeGravity(double jd, double factor);

    bool escapes() const { return mu > 0 && !(a > 0 && a < 1e9); }

private:
    // After a change of the gravity: the place (km) and the speed (km/s) at the date of the change
    bool changed = false;
    dvec3 r1{0}, v1{0};
    double t1 = 0;
};

std::vector<Moon> loadMoons(const std::string &folder, const std::vector<Body> &planets);

struct SmallBody {
    std::string name;
    double epoch, e, q, i, node, peri, tp, H;
    dvec3 r0, v0;
    double t0;
    bool comet;
    std::string cls;
    double a;
    // Two directions in the plane of the orbit: to the perihelion, and 90 degrees ahead of it
    dvec3 axisP, axisQ;
    double mu; // gravity of the Sun, au^3/day^2
    // The planets change the orbit of a comet between two passages near the Sun. If the file has more than
    // one passage of a comet, this list has the orbit of each of them, in the order of time.
    std::vector<SmallBody> passages;

    // The gravity of the Sun becomes `newMu` at this date. The body then continues on a new orbit from its
    // present place, with its present speed. The orbit can also be a hyperbola: e > 1 and a < 0.
    void changeGravity(double jd, double newMu);
}; // au, rad, JD

constexpr double realSunMu = 2.9591220828559093e-4; // GM of the Sun, au^3/day^2 (Gaussian constant squared)

std::vector<SmallBody> loadAsteroids(const std::string &folder);
std::vector<SmallBody> loadComets(const std::string &folder);
dvec3 smallBodyPosition(const SmallBody &b, double jd, dvec3 *velocity = nullptr); // au from the Sun, au/day

struct Star {
    vec3 pos, vel;
    float absMag, bv;
}; // pc, pc/year, ecliptic axes

std::vector<Star> loadStars(const std::string &folder);

struct StarName {
    int index;
    std::string name, spectrum;
};

std::vector<StarName> loadStarNames(const std::string &folder);
double colourTemperature(double bv); // Ballesteros 2012
} // namespace qc
