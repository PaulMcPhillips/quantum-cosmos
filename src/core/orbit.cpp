#include "orbit.h"
#include "constants.h"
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
    el.node = std::atan2(h.x, -h.y);
    dvec3 nh = glm::length(n) > 0 ? glm::normalize(n) : dvec3(1, 0, 0), m = glm::cross(glm::normalize(h), nh);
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

// All bodies exist at the start.
void NBody::init() { mergedInto.assign(bodies.size(), -1); }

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
    // General relativity, first post-Newtonian term of the heaviest body (body 0, the Sun).
    // This term moves the perihelion of Mercury by 43 arcseconds in each century.
    if (opt.relativity)
        for (size_t i = 1; i < n; ++i) {
            if (mergedInto[i] >= 0) continue;
            dvec3 x = r[i] - r[0], u = v[i] - v[0];
            double R = glm::length(x), mu = bodies[0].gm * opt.gScale;
            a[i] += mu / (k::c_km * k::c_km * R * R * R) *
                    ((4 * mu / R - glm::dot(u, u)) * x + 4 * glm::dot(x, u) * u);
        }
}

// Gragg's modified midpoint rule: goes over the interval H with n equal sub-steps.
// Its error contains only even powers of the sub-step. This makes the extrapolation in step() so efficient.
void NBody::midpoint(double H, int n, std::vector<dvec3> &r, std::vector<dvec3> &v) const {
    size_t N = bodies.size();
    double s = H / n;
    std::vector<dvec3> rp(N), vp(N), rc(N), vc(N), a;
    for (size_t i = 0; i < N; ++i) {
        rp[i] = bodies[i].r;
        vp[i] = bodies[i].v;
        rc[i] = rp[i] + s * vp[i];
        vc[i] = vp[i] + s * a0[i];
    }
    for (int q = 1; q < n; ++q) {
        accelerations(rc, vc, a);
        for (size_t i = 0; i < N; ++i) {
            dvec3 rn = rp[i] + 2 * s * vc[i], vn = vp[i] + 2 * s * a[i];
            rp[i] = rc[i];
            vp[i] = vc[i];
            rc[i] = rn;
            vc[i] = vn;
        }
    }
    accelerations(rc, vc, a);
    r.resize(N);
    v.resize(N);
    for (size_t i = 0; i < N; ++i) {
        r[i] = 0.5 * (rc[i] + rp[i] + s * vc[i]);
        v[i] = 0.5 * (vc[i] + vp[i] + s * a[i]);
    }
}

// One Bulirsch-Stoer step. Row j uses 2 (j + 1) sub-steps. The extrapolation table then estimates the result
// for infinitely many sub-steps. If the rows do not agree, the step is too long and becomes half as long.
void NBody::step(double dir) {
    constexpr int K = 8;
    size_t N = bodies.size();
    std::vector<dvec3> r0(N), v0(N);
    for (size_t i = 0; i < N; ++i) {
        r0[i] = bodies[i].r;
        v0[i] = bodies[i].v;
    }
    accelerations(r0, v0, a0);
    std::vector<dvec3> Tr[K], Tv[K];
    for (;;) {
        h = std::min(h, maxStep);
        int good = -1;
        for (int j = 0; j < K && good < 0; ++j) {
            std::vector<dvec3> r, v;
            midpoint(dir * h, 2 * (j + 1), r, v);
            double err = 0;
            Tr[j] = r;
            Tv[j] = v;                         // column 0 of row j
            for (int q = j - 1; q >= 0; --q) { // Aitken-Neville extrapolation in (sub-step)^2
                double ratio = double(j + 1) / (q + 1), f = 1 / (ratio * ratio - 1);
                err = 0;
                for (size_t i = 0; i < N; ++i) {
                    dvec3 dr = (r[i] - Tr[q][i]) * f, dv = (v[i] - Tv[q][i]) * f;
                    r[i] += dr;
                    v[i] += dv;
                    Tr[q][i] = r[i];
                    Tv[q][i] = v[i];
                    // Relative error, with the distance that the body moves in one step as the scale.
                    if (mergedInto[i] < 0)
                        err = std::max(err, glm::length(dr) / (glm::length(r[i] - r0[i]) +
                                                               1e-3 * glm::length(r[i]) + 1e-9));
                }
            }
            // Now r and v contain the best estimate of this row (also in Tr[0], Tv[0]).
            if (j >= 2 && err < tolerance * 10) {
                good = j;
                for (size_t i = 0; i < N; ++i)
                    if (mergedInto[i] < 0) {
                        bodies[i].r = r[i];
                        bodies[i].v = v[i];
                    }
            }
        }
        if (good >= 0) {
            t += dir * h;
            h *= good <= 4 ? 1.4 : good >= 7 ? 0.75 : 1.0;
            break;
        }
        h *= 0.5;
        if (h < 1e-3) { // A singular encounter. Take a short simple step and continue.
            for (size_t i = 0; i < N; ++i) {
                bodies[i].v += dir * h * a0[i];
                bodies[i].r += dir * h * bodies[i].v;
            }
            t += dir * h;
            h = 1;
            break;
        }
    }
    for (size_t i = 0; i < N; ++i)
        if (mergedInto[i] >= 0) {
            bodies[i].r = bodies[mergedInto[i]].r;
            bodies[i].v = bodies[mergedInto[i]].v;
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
            if (glm::distance(bodies[i].r, bodies[j].r) > R) continue;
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
        e += 0.5 * bodies[i].gm * glm::dot(bodies[i].v, bodies[i].v);
        for (size_t j = i + 1; j < bodies.size(); ++j)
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
void Ephemeris::start(std::vector<Body> bodies, double t0, double tMin, double tMax, GravityOptions opt) {
    stop();
    initial = std::move(bodies);
    options = opt;
    start_ = t0;
    fwd = {};
    back = {};
    merges.clear();
    from = to = t0;
    a = std::thread([this, tMax] { run(fwd, 1, tMax); });
    b = std::thread([this, tMin] { run(back, -1, tMin); });
}

// The work of one thread: integrates to the limit and saves each step.
// The mutex protects the track, because the main thread reads it at the same time.
void Ephemeris::run(Track &track, double dir, double limit) {
    NBody sim;
    sim.bodies = initial;
    sim.opt = options;
    sim.t = start_;
    sim.init();
    size_t N = initial.size();
    std::vector<dvec3> r(N), v(N), acc;
    auto save = [&] {
        for (size_t i = 0; i < N; ++i) {
            r[i] = sim.bodies[i].r;
            v[i] = sim.bodies[i].v;
        }
        sim.accelerations(r, v, acc);
        for (size_t i = 0; i < N; ++i)
            if (sim.mergedInto[i] >= 0) acc[i] = acc[sim.mergedInto[i]];
        std::lock_guard l(m);
        track.t.push_back(sim.t);
        for (size_t i = 0; i < N; ++i) {
            track.data.push_back(r[i]);
            track.data.push_back(v[i]);
            track.data.push_back(acc[i]);
        }
        (dir > 0 ? to : from) = sim.t;
    };
    save();
    while (!quit && (limit - sim.t) * dir > 0 && track.t.size() < 400000) {
        sim.step(dir);
        auto before = sim.mergedInto;
        if (dir > 0 && sim.mergeCollisions()) {
            std::lock_guard l(m);
            for (size_t i = 0; i < N; ++i)
                if (before[i] < 0 && sim.mergedInto[i] >= 0)
                    merges.push_back({sim.t, int(i), sim.mergedInto[i]});
        }
        save();
    }
}

// Follows the chain of collisions: if A fell into B and B fell into C, the result for A is C.
int Ephemeris::mergedInto(int body, double t) const {
    std::lock_guard l(m);
    int into = -1;
    for (auto &e : merges)
        if (t >= e.t) {
            if (e.body == body)
                into = e.into;
            else if (into == e.body)
                into = e.into;
        }
    return into;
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
