// Orbital mechanics: two-body (Kepler) orbits, the N-body integrator and the ephemeris.
#pragma once
#include "util.h"
#include <atomic>
#include <mutex>
#include <thread>

namespace qc {
// Solves Kepler's equation M = E - e sin E for an ellipse (0 <= e < 1).
double solveKepler(double M, double e);

struct Elements {
    double a, e, i, node, peri, M;
}; // angles in radians

void stateFromElements(double mu, const Elements &el, dvec3 &r, dvec3 &v);
Elements elementsFromState(double mu, dvec3 r, dvec3 v);
// Moves a two-body orbit by dt. It uses universal variables, thus the same equation is
// correct for ellipses, parabolas and hyperbolas.
void propagate(double mu, dvec3 r0, dvec3 v0, double dt, dvec3 &r, dvec3 &v);
// Unit vectors of the orbit plane: p points to the perihelion, q is 90 degrees ahead of it.
void orbitAxes(double i, double node, double peri, dvec3 &p, dvec3 &q);

struct Body {
    std::string name;
    double gm = 0;
    dvec3 r{0}, v{0};
    double radius = 0;
}; // km, km/s

struct GravityOptions {
    double gScale = 1;
    bool relativity = true;
};

// One accurate adaptive integration step for the N-body problem. The method is
// Gragg-Bulirsch-Stoer: it does the same step with 2, 4, 6... sub-steps and extrapolates the
// results to a sub-step length of zero. The order is high, thus steps of 1-2 days are
// sufficient for the planets.
class NBody {
public:
    std::vector<Body> bodies;
    GravityOptions opt;
    double t = 0;                // t in seconds
    std::vector<int> mergedInto; // -1: the body exists
    double h = 3600, maxStep = 2 * 86400.0, tolerance = 1e-13;
    void init();
    void step(double direction); // +1 or -1; changes h
    void accelerations(const std::vector<dvec3> &r, const std::vector<dvec3> &v, std::vector<dvec3> &a) const;
    double energy() const;
    bool mergeCollisions(); // perfect inelastic collisions
private:
    void midpoint(double H, int n, std::vector<dvec3> &r, std::vector<dvec3> &v) const;
    std::vector<dvec3> a0;
};

// The motion of the planets for a range of dates. Two background threads integrate forward and
// backward from the start time. The time slider can then go to any date immediately.
class Ephemeris {
public:
    ~Ephemeris() { stop(); }

    void start(std::vector<Body> bodies, double t0, double tMin, double tMax, GravityOptions opt);
    void stop();
    bool sample(double t, std::vector<dvec3> &r, std::vector<dvec3> &v) const; // false: not ready

    double readyFrom() const { return from; }

    double readyTo() const { return to; }

    const std::vector<Body> &bodies() const { return initial; }

    int mergedInto(int body, double t) const; // -1 when the body still exists at time t
private:
    struct Track {
        std::vector<double> t;
        std::vector<dvec3> data;
    }; // r, v, a for each body

    struct Merge {
        double t;
        int body, into;
    };

    void run(Track &track, double dir, double limit);
    std::vector<Body> initial;
    GravityOptions options;
    double start_ = 0;
    Track fwd, back;
    std::vector<Merge> merges;
    mutable std::mutex m;
    std::thread a, b;
    std::atomic<bool> quit{false};
    std::atomic<double> from{0}, to{0};
};
} // namespace qc
