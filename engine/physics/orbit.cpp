#include "orbit.h"
#include "../core/constants.h"
#include <cmath>

namespace qc {
// Finds the eccentric anomaly E from the mean anomaly M. The equation has no closed solution,
// thus Newton's method makes the error smaller until it is below 1e-14.
double solveKepler(double M, double e) {
    M = std::remainder(M, 2 * k::pi);
    double E = e < 0.8 ? M : (M < 0 ? -k::pi : k::pi); // This start value always converges.
    for (int n = 0; n < 30; ++n) {                     // Newton iteration
        double d = (E - e * std::sin(E) - M) / (1 - e * std::cos(E));
        E -= d;
        if (std::abs(d) < 1e-14) break;
    }
    return E;
}

// Turns the three orbit angles into two unit vectors in the orbit plane.
// This is the usual rotation z(node) * x(inclination) * z(perihelion), written out.
void orbitAxes(double i, double O, double w, dvec3 &p, dvec3 &q) {
    double cO = cos(O), sO = sin(O), cw = cos(w), sw = sin(w), ci = cos(i), si = sin(i);
    p = {cO * cw - sO * sw * ci, sO * cw + cO * sw * ci, sw * si};
    q = {-cO * sw - sO * cw * ci, -sO * sw + cO * cw * ci, cw * si};
}

// Orbit elements -> position and velocity. The position in the plane is
// (a (cos E - e), a sqrt(1 - e^2) sin E). The velocity is the time derivative of the same formula.
void stateFromElements(double mu, const Elements &el, dvec3 &r, dvec3 &v) {
    dvec3 p, q;
    orbitAxes(el.i, el.node, el.peri, p, q);
    double E = solveKepler(el.M, el.e), b = std::sqrt(1 - el.e * el.e),
           rate = std::sqrt(mu / (el.a * el.a * el.a)) / (1 - el.e * cos(E));
    r = el.a * ((cos(E) - el.e) * p + b * sin(E) * q);
    v = el.a * rate * (-sin(E) * p + b * cos(E) * q);
}

// Position and velocity -> orbit elements. The angular momentum h gives the plane.
// The eccentricity vector ev points to the perihelion. The energy gives the semi-major axis a.
Elements elementsFromState(double mu, dvec3 r, dvec3 v) {
    dvec3 h = glm::cross(r, v), n{-h.y, h.x, 0};
    double R = glm::length(r);
    dvec3 ev = glm::cross(v, h) / mu - r / R;
    Elements el;
    el.e = glm::length(ev);
    el.a = 1 / (2 / R - glm::dot(v, v) / mu);
    el.i = std::acos(h.z / glm::length(h));
    // If the orbit lies in the plane z = 0, it has no node. Then the x axis is the start of all angles.
    // (Do not use atan2(h.x, -h.y) here: atan2(0, -0) is 180 degrees.)
    dvec3 nh = glm::length(n) > 0 ? glm::normalize(n) : dvec3(1, 0, 0), m = glm::cross(glm::normalize(h), nh);
    el.node = std::atan2(nh.y, nh.x);
    el.peri = std::atan2(glm::dot(ev, m), glm::dot(ev, nh));
    double nu = std::atan2(glm::dot(r, m), glm::dot(r, nh)) - el.peri; // true anomaly
    double E = 2 * std::atan(std::sqrt((1 - el.e) / (1 + el.e)) * std::tan(nu / 2));
    el.M = E - el.e * sin(E);
    return el;
}

// Stumpff functions c2 and c3. Near zero, a series prevents the loss of digits.
static void stumpff(double z, double &c2, double &c3) {
    if (std::abs(z) < 1e-3) {
        c2 = 1 / 2. - z / 24 + z * z / 720;
        c3 = 1 / 6. - z / 120 + z * z / 5040;
    } else if (z > 0) {
        double s = std::sqrt(z);
        c2 = (1 - cos(s)) / z;
        c3 = (s - sin(s)) / (s * z);
    } else {
        double s = std::sqrt(-z);
        c2 = (1 - std::cosh(s)) / z;
        c3 = (std::sinh(s) - s) / (-z * s);
    }
}

// Kepler motion in universal variables. First find x so that the time equation f(x) = 0 is true.
// Then the Lagrange coefficients F and g give the new state from the old state.
void propagate(double mu, dvec3 r0, dvec3 v0, double dt, dvec3 &r, dvec3 &v) {
    if (mu <= 0) { // without gravity, the path is a straight line
        r = r0 + dt * v0;
        v = v0;
        return;
    }
    double R0 = glm::length(r0), sm = std::sqrt(mu), rv = glm::dot(r0, v0) / sm,
           al = 2 / R0 - glm::dot(v0, v0) / mu;
    if (al > 0) dt = std::remainder(dt, 2 * k::pi / (sm * al * std::sqrt(al))); // remove full periods
    // f(x) increases for all x, thus a bracket with Newton steps always finds the root.
    auto eval = [&](double x, double &f, double &df) {
        double z = al * x * x, c2, c3;
        stumpff(z, c2, c3);
        f = rv * x * x * c2 + (1 - al * R0) * x * x * x * c3 + R0 * x - sm * dt;
        df = x * x * c2 + rv * x * (1 - z * c3) + R0 * (1 - z * c2);
    };
    double f, df, lo = 0, hi = 0, s = dt < 0 ? -1 : 1, w = std::sqrt(R0) * 0.1;
    for (int n = 0; n < 200; ++n) {
        hi = s * w;
        eval(hi, f, df);
        if (f * s >= 0) break;
        lo = hi;
        w *= 1.5;
    }
    if (lo > hi) std::swap(lo, hi);
    double x = 0.5 * (lo + hi);
    for (int n = 0; n < 80; ++n) {
        eval(x, f, df);
        if (f > 0)
            hi = x;
        else
            lo = x;
        double nx = x - f / df;
        if (!(nx > lo && nx < hi)) nx = 0.5 * (lo + hi);
        bool done = std::abs(nx - x) <= 1e-14 * std::abs(nx);
        x = nx;
        if (done) break;
    }
    double z = al * x * x, c2, c3;
    stumpff(z, c2, c3);
    double F = 1 - x * x * c2 / R0, g = dt - x * x * x * c3 / sm;
    r = F * r0 + g * v0;
    double R = glm::length(r), fd = sm / (R * R0) * x * (z * c3 - 1), gd = 1 - x * x * c2 / R;
    v = fd * r0 + gd * v0;
}

// Prepares the list of the collisions. A body that is already gone moves with the body that swallowed it.
void NBody::init(std::vector<int> gone) {
    mergedInto = std::move(gone);
    mergedInto.resize(bodies.size(), -1);
    for (size_t i = 0; i < bodies.size(); ++i)
        if (mergedInto[i] >= 0) {
            bodies[i].r = bodies[mergedInto[i]].r;
            bodies[i].v = bodies[mergedInto[i]].v;
        }
}

// The acceleration of each body from all other bodies. The double loop visits each pair one time only,
// because the forces on the two bodies are equal and opposite (Newton's third law).
void NBody::accelerations(const std::vector<dvec3> &r, const std::vector<dvec3> &v,
                          std::vector<dvec3> &a) const {
    size_t n = bodies.size();
    a.assign(n, dvec3(0));
    for (size_t i = 0; i < n; ++i) { // Newton: a_i = sum of G m_j (r_j - r_i) / |r_j - r_i|^3
        if (mergedInto[i] >= 0) continue;
        for (size_t j = i + 1; j < n; ++j) {
            if (mergedInto[j] >= 0) continue;
            dvec3 d = r[j] - r[i];
            double q = glm::dot(d, d), f = opt.gScale / (q * std::sqrt(q));
            a[i] += d * (bodies[j].gm * f);
            a[j] -= d * (bodies[i].gm * f);
        }
    }
    // General relativity, first post-Newtonian term of the Sun. This term moves the perihelion of Mercury by
    // 43 arcseconds in each century.
    if (const size_t c = centre(); opt.relativity)
        for (size_t i = 0; i < n; ++i) {
            if (i == c || mergedInto[i] >= 0) continue;
            dvec3 x = r[i] - r[c], u = v[i] - v[c];
            double R = glm::length(x), mu = bodies[c].gm * opt.gScale;
            a[i] += mu / (k::c_km * k::c_km * R * R * R) *
                    ((4 * mu / R - glm::dot(u, u)) * x + 4 * glm::dot(x, u) * u);
        }
}

// One step of the integrator in gbs.h. A body that merged into a different body moves with that body.
void NBody::step(double dir) {
    size_t N = bodies.size();
    std::vector<dvec3> r(N), v(N);
    for (size_t i = 0; i < N; ++i) {
        r[i] = bodies[i].r;
        v[i] = bodies[i].v;
    }
    h = std::min(h, maxStep);
    integrator.tolerance = tolerance;
    t += dir * integrator.advance(
                   r, v, dir, h, 1e300,
                   [this](const std::vector<dvec3> &x, const std::vector<dvec3> &u, std::vector<dvec3> &a) {
                       accelerations(x, u, a);
                   },
                   [this](size_t i) { return mergedInto[i] < 0; });
    for (size_t i = 0; i < N; ++i) {
        size_t from = mergedInto[i] < 0 ? i : size_t(mergedInto[i]);
        bodies[i].r = r[from];
        bodies[i].v = v[from];
    }
}

// Joins two bodies when their surfaces touch. The mass, the centre of mass and the momentum stay the same.
// The lighter body then follows the heavier body, so that the list keeps its length.
bool NBody::mergeCollisions() {
    bool any = false;
    for (size_t i = 0; i < bodies.size(); ++i)
        for (size_t j = i + 1; j < bodies.size(); ++j) {
            if (mergedInto[i] >= 0 || mergedInto[j] >= 0) continue;
            double R = bodies[i].radius + bodies[j].radius;
            // "Not smaller" is not the same as "larger": a distance that is not a number is no collision.
            if (!(glm::distance(bodies[i].r, bodies[j].r) <= R)) continue;
            size_t a = i, b = j;
            if (bodies[a].gm < bodies[b].gm) std::swap(a, b);
            double M = bodies[a].gm + bodies[b].gm;
            if (M <= 0) continue;
            bodies[a].r = (bodies[a].r * bodies[a].gm + bodies[b].r * bodies[b].gm) / M; // centre of mass
            bodies[a].v =
                (bodies[a].v * bodies[a].gm + bodies[b].v * bodies[b].gm) / M; // momentum is constant
            bodies[a].gm = M;
            mergedInto[b] = int(a);
            any = true;
            for (auto &x : mergedInto)
                if (x == int(b)) x = int(a);
        }
    return any;
}

double NBody::energy() const { // units: GM * km^2/s^2 (G is included in gm)
    double e = 0;
    for (size_t i = 0; i < bodies.size(); ++i) {
        if (mergedInto[i] >= 0) continue;
        e += 0.5 * bodies[i].gm * glm::dot(bodies[i].v, bodies[i].v);
        for (size_t j = i + 1; j < bodies.size(); ++j)
            if (mergedInto[j] < 0)
                e -= opt.gScale * bodies[i].gm * bodies[j].gm / glm::distance(bodies[i].r, bodies[j].r);
    }
    return e;
}

// Tells the two threads to stop and waits for them.
void Ephemeris::stop() {
    quit = true;
    if (a.joinable()) a.join();
    if (b.joinable()) b.join();
    quit = false;
}

// Deletes the old tracks and starts one thread for the future and one thread for the past.
void Ephemeris::start(std::vector<Body> bodies, double t0, double tMin, double tMax, GravityOptions opt,
                      std::vector<int> gone) {
    stop();
    NBody sim;
    sim.bodies = std::move(bodies);
    sim.opt = opt;
    sim.t = start_ = t0;
    sim.init(std::move(gone));
    initial = sim.bodies;
    before = sim.mergedInto;
    fwd = {};
    back = {};
    merges.clear();
    from = to = t0;
    first = tMin;
    last = tMax;
    save(sim, fwd); // the state at t0 is ready immediately
    save(sim, back);
#ifndef __EMSCRIPTEN__
    a = std::thread([this, sim, tMax] { run(sim, fwd, 1, tMax); });
    b = std::thread([this, sim, tMin] { run(sim, back, -1, tMin); });
#else
    // A page in a browser has one thread. The track then holds only the state at t0, and sample() says
    // "not ready" for every other time. The browser program steps an NBody itself instead (see web/main.cpp).
    (void)tMin;
    (void)tMax;
#endif
}

// Adds the present state of the calculation to a track.
// The mutex protects the track, because the main thread reads it at the same time.
void Ephemeris::save(const NBody &sim, Track &track) {
    size_t N = sim.bodies.size();
    std::vector<dvec3> r(N), v(N), acc;
    for (size_t i = 0; i < N; ++i) {
        r[i] = sim.bodies[i].r;
        v[i] = sim.bodies[i].v;
    }
    sim.accelerations(r, v, acc);
    std::lock_guard l(m);
    track.t.push_back(sim.t);
    for (size_t i = 0; i < N; ++i) {
        track.data.push_back(r[i]);
        track.data.push_back(v[i]);
        track.data.push_back(acc[sim.mergedInto[i] < 0 ? i : size_t(sim.mergedInto[i])]);
    }
}

// The work of one thread: integrates to the limit and saves each step.
void Ephemeris::run(NBody sim, Track &track, double dir, double limit) {
    size_t steps = 0;
    while (!quit && (limit - sim.t) * dir > 0 && ++steps < maxSteps) {
        sim.step(dir);
        auto old = sim.mergedInto;
        if (dir > 0 && sim.mergeCollisions()) {
            std::lock_guard l(m);
            // One step can bring more than one collision. Each entry has the mass at the end of the step.
            for (size_t i = 0; i < old.size(); ++i)
                if (old[i] < 0 && sim.mergedInto[i] >= 0)
                    merges.push_back({sim.t, int(i), sim.mergedInto[i], sim.bodies[sim.mergedInto[i]].gm});
        }
        save(sim, track);
        (dir > 0 ? to : from) = sim.t;
    }
    // The memory is full before the limit: the range ends here. One minute less is safe for rounding errors.
    if (!quit && (limit - sim.t) * dir > 0) {
        if (dir > 0)
            last = std::max(start_, sim.t - 60);
        else
            first = std::min(start_, sim.t + 60);
    }
}

// Follows the chain of collisions: if A fell into B and B fell into C, the result for A is C.
int Ephemeris::mergedInto(int body, double t) const {
    std::lock_guard l(m);
    int into = body < int(before.size()) ? before[body] : -1;
    for (auto &e : merges)
        if (t >= e.t) {
            if (e.body == body)
                into = e.into;
            else if (into == e.body)
                into = e.into;
        }
    return into;
}

// The mass grows with each body that falls in.
double Ephemeris::gm(int body, double t) const {
    if (body >= int(initial.size()) || mergedInto(body, t) >= 0) return 0;
    std::lock_guard l(m);
    double now = initial[body].gm;
    for (auto &e : merges)
        if (e.into == body && t >= e.t) now = e.gm;
    return now;
}

std::vector<Ephemeris::Collision> Ephemeris::collisions(double t) const {
    std::lock_guard l(m);
    std::vector<Collision> all;
    for (auto &e : merges)
        if (t >= e.t) all.push_back(e);
    return all;
}

// Reads the state at any time from the saved steps. Returns false when the thread has not calculated
// this time yet. The result is then the nearest time that is ready.
bool Ephemeris::sample(double t, std::vector<dvec3> &r, std::vector<dvec3> &v) const {
    std::lock_guard l(m);
    size_t N = initial.size();
    r.resize(N);
    v.resize(N);
    const Track &tr = t >= start_ ? fwd : back;
    double s = t >= start_ ? 1 : -1;
    if (tr.t.empty()) {
        for (size_t i = 0; i < N; ++i) {
            r[i] = initial[i].r;
            v[i] = initial[i].v;
        }
        return false;
    }
    bool ready = (tr.t.back() - t) * s >= 0;
    if (!ready) t = tr.t.back();
    // Binary search for the interval that contains t.
    size_t lo = 0, hi = tr.t.size() - 1;
    while (hi - lo > 1) {
        size_t c = (lo + hi) / 2;
        ((tr.t[c] - t) * s <= 0 ? lo : hi) = c;
    }
    if (hi == lo) {
        for (size_t i = 0; i < N; ++i) {
            r[i] = tr.data[3 * i];
            v[i] = tr.data[3 * i + 1];
        }
        return ready;
    }
    double H = tr.t[hi] - tr.t[lo], x = (t - tr.t[lo]) / H, x2 = x * x, x3 = x2 * x, x4 = x3 * x, x5 = x4 * x;
    // Quintic Hermite polynomial. It agrees with position, velocity and acceleration at both ends.
    double h0 = 1 - 10 * x3 + 15 * x4 - 6 * x5, h1 = x - 6 * x3 + 8 * x4 - 3 * x5,
           h2 = .5 * x2 - 1.5 * x3 + 1.5 * x4 - .5 * x5;
    double h3 = 10 * x3 - 15 * x4 + 6 * x5, h4 = -4 * x3 + 7 * x4 - 3 * x5, h5 = .5 * x3 - x4 + .5 * x5;
    double d0 = -30 * x2 + 60 * x3 - 30 * x4, d1 = 1 - 18 * x2 + 32 * x3 - 15 * x4,
           d2 = x - 4.5 * x2 + 6 * x3 - 2.5 * x4;
    double d4 = -12 * x2 + 28 * x3 - 15 * x4, d5 = 1.5 * x2 - 4 * x3 + 2.5 * x4;
    for (size_t i = 0; i < N; ++i) {
        const dvec3 *A = &tr.data[(lo * N + i) * 3], *B = &tr.data[(hi * N + i) * 3];
        r[i] = h0 * A[0] + h1 * H * A[1] + h2 * H * H * A[2] + h3 * B[0] + h4 * H * B[1] + h5 * H * H * B[2];
        v[i] = d0 / H * (A[0] - B[0]) + d1 * A[1] + d2 * H * A[2] + d4 * B[1] + d5 * H * B[2];
    }
    return ready;
}
} // namespace qc
