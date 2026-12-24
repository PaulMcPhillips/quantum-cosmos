// Orbital mechanics: two-body (Kepler) orbits, the N-body integrator and the ephemeris.
#pragma once
#include "gbs.h"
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

// The N-body problem for the solar system: gravity, general relativity and an accurate adaptive integrator
// (see gbs.h). Steps of 1-2 days are sufficient for the planets.
class NBody {
public:
    std::vector<Body> bodies;
    GravityOptions opt;
    double t = 0;                // t in seconds
    std::vector<int> mergedInto; // -1: the body exists. Else: the number of the body that swallowed it
    double h = 3600, maxStep = 2 * 86400.0, tolerance = 1e-13;
    // `gone` holds the collisions from before the start, in the form of `mergedInto`. An empty list: all
    // bodies exist.
    void init(std::vector<int> gone = {});
    void step(double direction); // +1 or -1; changes h
    void accelerations(const std::vector<dvec3> &r, const std::vector<dvec3> &v, std::vector<dvec3> &a) const;
    double energy() const;
    bool mergeCollisions(); // perfect inelastic collisions

    // The body with the mass of the Sun: the Sun (number 0), or the heavier body that swallowed it.
    size_t centre() const { return mergedInto[0] < 0 ? 0 : size_t(mergedInto[0]); }

private:
    GbsStep integrator;
};

// The motion of the planets for a range of dates. Two background threads integrate forward and
// backward from the start time. The time slider can then go to any date immediately.
class Ephemeris {
public:
    // Two bodies touched at the time t. `into` swallowed `body` and has the mass gm since then.
    struct Collision {
        double t;
        int body, into;
        double gm;
    };

    ~Ephemeris() { stop(); }

    // Starts the calculation at the time t0. `gone`: see NBody::init().
    void start(std::vector<Body> bodies, double t0, double tMin, double tMax, GravityOptions opt,
               std::vector<int> gone = {});
    void stop();
    bool sample(double t, std::vector<dvec3> &r, std::vector<dvec3> &v) const; // false: not ready

    double readyFrom() const { return from; }

    double readyTo() const { return to; }

    // The range that will be ready at the end. Usually, this is the range of start(). It is smaller if the
    // bodies are so near to each other that the calculation needs too many steps.
    double firstTime() const { return first; }

    double lastTime() const { return last; }

    int mergedInto(int body, double t) const; // -1 when the body still exists at time t
    double gm(int body, double t) const;      // G x mass with all swallowed bodies. 0: the body is gone
    std::vector<Collision> collisions(double t) const; // all collisions from the start to the time t
private:
    struct Track {
        std::vector<double> t;
        std::vector<dvec3> data;
    }; // r, v, a for each body

    static constexpr size_t maxSteps = 300000; // for each direction: approximately 450 MB for 20 bodies
    void save(const NBody &sim, Track &track);
    void run(NBody sim, Track &track, double dir, double limit);
    std::vector<Body> initial;
    std::vector<int> before; // the collisions from before the start
    double start_ = 0;
    Track fwd, back;
    std::vector<Collision> merges;
    mutable std::mutex m;
    std::thread a, b;
    std::atomic<bool> quit{false};
    std::atomic<double> from{0}, to{0}, first{0}, last{0};
};
} // namespace qc
