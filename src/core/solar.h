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
    void prepare(double parentGm);
    dvec3 position(double jd) const; // km, relative to the parent planet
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
    // The planets change the orbit of a comet between two passages near the Sun. If the file has more than
    // one passage of a comet, this list has the orbit of each of them, in the order of time.
    std::vector<SmallBody> passages;
}; // au, rad, JD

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
