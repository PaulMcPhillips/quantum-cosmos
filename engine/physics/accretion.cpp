// Planet formation, method 1: the gravity between single rocks. See formation.h.
#include "formation.h"
#include "../core/constants.h"
#include <algorithm>
#include <cmath>
#include <mutex>

namespace qc {
// G times one solar mass in au^3 / year^2, and the mass of the Earth in solar masses.
static constexpr double GM = 4 * k::pi * k::pi, ME = k::Mearth / k::Msun;

// Returns the radius of a body in au, from its mass m (solar masses) and ice fraction.
// The density mixes rock (3300 kg/m^3) and ice (1300 kg/m^3).
static float bodyRadius(double m, float ice) {
    double rho = 3300 * (1 - ice) + 1300 * ice;
    // Heavier bodies compress more. The increase stops at one Earth mass.
    rho *= 1 + 0.67 * std::min(1.0, m / ME);
    return float(std::cbrt(3 * m * k::Msun / (4 * k::pi * rho)) / (k::au_km * 1000));
}

// Makes a disc of n small bodies on almost circular orbits between inner and outer (au).
// The total mass is discMass Earth masses.
void Accretion::reset(int n, uint64_t seed) {
    s = {};
    Rng g{seed * 13 + 3};
    std::vector<double> w;
    double total = 0;
    for (int i = 0; i < n; ++i) { // surface density ~ r^-1.5 (minimum-mass solar nebula), four times more
                                  // solids beyond the snow line
        // A uniform value of sqrt(r) gives the r^-1.5 profile. snow is the distance of the snow line.
        // e is the size of the random part of position and velocity.
        double r = std::pow(std::sqrt(inner) + g.uniform() * (std::sqrt(outer) - std::sqrt(inner)), 2),
               snow = 2.7 * starMass, a = g.range(0, 2 * k::pi), e = 0.01;
        bool icy = r > snow;
        // Speed of a circular orbit: v = sqrt(GM / r).
        double v = std::sqrt(GM * starMass / r);
        P p;
        p.r = {r * cos(a), r * sin(a), r * e * g.normal() * .5};
        p.v = dvec3(-sin(a), cos(a), 0) * v + v * e * dvec3(g.normal(), g.normal(), g.normal() * .5);
        p.ice = icy ? 0.75f : 0.f;
        // Relative masses. The loop below scales them to the disc mass.
        p.m = icy ? 4 : 1;
        p.count = 1;
        total += p.m;
        s.p.push_back(p);
    }
    for (auto &p : s.p) {
        p.m *= discMass * ME / total;
        p.radius = bodyRadius(p.m, p.ice);
    }
    acc.clear();
}

// Calculates the acceleration of each body from the star and all other bodies (au / year^2).
// If hit is not null, it also collects the pairs that touch. The star stays at the origin.
void Accretion::accel(std::vector<dvec3> &a, std::vector<std::pair<int, int>> *hit) const {
    int n = int(s.p.size());
    a.assign(n, dvec3(0));
    std::mutex m;
    double F = sizeFactor;
    parallelFor(
        n,
        [&](int b, int e) {
            std::vector<std::pair<int, int>> h;
            for (int i = b; i < e; ++i) {
                dvec3 q = s.p[i].r, u(0);
                double r2 = glm::dot(q, q) + 1e-6;
                u = -q * (GM * starMass / (r2 * std::sqrt(r2)));
                for (int j = 0; j < n; ++j) {
                    if (j == i) continue;
                    dvec3 d = s.p[j].r - q;
                    // R is the collision distance. sizeFactor makes the bodies larger,
                    // thus collisions occur in a short run.
                    double R = (s.p[i].radius + s.p[j].radius) * F, x = glm::dot(d, d);
                    if (hit && j > i && x < R * R) h.push_back({i, j});
                    // Softening: this prevents a very large force in a close pass.
                    x += R * R * 0.25;
                    u += d * (GM * s.p[j].m / (x * std::sqrt(x)));
                }
                a[i] = u;
            }
            if (!h.empty()) {
                // The lock protects the shared list of pairs.
                std::lock_guard l(m);
                hit->insert(hit->end(), h.begin(), h.end());
            }
        },
        32);
}

// Moves the disc forward by count steps of dt (years). It uses the leapfrog method
// (kick, drift, kick), then merges the bodies that touch.
void Accretion::step(int count) {
    if (acc.size() != s.p.size()) accel(acc, nullptr);
    std::vector<std::pair<int, int>> hit;
    for (int c = 0; c < count; ++c) { // leapfrog: symplectic, thus the energy does not drift
        for (size_t i = 0; i < s.p.size(); ++i) {
            s.p[i].v += .5 * dt * acc[i];
            s.p[i].r += dt * s.p[i].v;
        }
        hit.clear();
        accel(acc, &hit);
        for (size_t i = 0; i < s.p.size(); ++i) {
            s.p[i].v += .5 * dt * acc[i];
            // Gas drag: pull the velocity toward a circular orbit in the disc plane. The effect is less
            // at a large distance.
            if (gasDrag > 0) {
                auto &p = s.p[i];
                double r = std::hypot(p.r.x, p.r.y);
                dvec3 vk = dvec3(-p.r.y, p.r.x, 0) / r * std::sqrt(GM * starMass / r);
                p.v += (vk - p.v) * std::min(.1, gasDrag * dt / std::pow(r, 1.5));
            }
        }
        s.time += dt;
        // A body that left the disc must go also when there is no collision in this step.
        bool gone = false;
        for (auto &p : s.p) {
            double r = glm::length(p.r);
            gone |= r > 200 || r < 0.02;
        }
        if (hit.empty() && !gone) continue;
        // The threads add pairs in random order. The sort makes the result the same in each run.
        std::sort(hit.begin(), hit.end());
        std::vector<char> dead(s.p.size(), 0);
        for (auto [i, j] : hit) {
            if (dead[i] || dead[j]) continue;
            auto &a = s.p[i], &b = s.p[j];
            double M = a.m + b.m;
            // Perfect merge: the new body is at the centre of mass and keeps the total momentum.
            a.r = (a.r * a.m + b.r * b.m) / M;
            a.v = (a.v * a.m + b.v * b.m) / M;
            a.ice = float((a.ice * a.m + b.ice * b.m) / M);
            a.m = M;
            a.count += b.count;
            a.radius = bodyRadius(M, a.ice);
            dead[j] = 1;
        }
        // Compact the list. Remove merged bodies, and bodies beyond 200 au or inside 0.02 au.
        size_t w = 0;
        for (size_t i = 0; i < s.p.size(); ++i) {
            double r = glm::length(s.p[i].r);
            if (dead[i] || r > 200 || r < 0.02) continue;
            s.p[w++] = s.p[i];
        }
        s.p.resize(w);
        // The bodies changed, thus calculate the accelerations again.
        accel(acc, nullptr);
    }
}

// Total energy: kinetic, plus potential with the star and between each pair of bodies.
double Accretion::energy() const {
    double e = 0;
    for (size_t i = 0; i < s.p.size(); ++i) {
        auto &p = s.p[i];
        e += p.m * (.5 * glm::dot(p.v, p.v) - GM * starMass / glm::length(p.r));
        for (size_t j = i + 1; j < s.p.size(); ++j) e -= GM * p.m * s.p[j].m / glm::distance(p.r, s.p[j].r);
    }
    return e;
}

// Total momentum of the bodies (without the star).
dvec3 Accretion::momentum() const {
    dvec3 m(0);
    for (auto &p : s.p) m += p.m * p.v;
    return m;
}

// Counts the bodies with more than 0.05 Earth masses. A body that is still in its start state is not a
// planet, also if it is heavy.
int Accretion::planets() const {
    int n = 0;
    for (auto &p : s.p)
        if (p.m > 0.05 * ME && p.count > 2) ++n;
    return n;
}
} // namespace qc
