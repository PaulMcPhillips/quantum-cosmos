// One accurate adaptive step for equations of motion r'' = a(r, v).
// The method is Gragg-Bulirsch-Stoer: it does the same step with 2, 4, 6... sub-steps and extrapolates the
// results to a sub-step length of zero. The order is high, thus large steps are possible. The solar system
// and the sandbox use this class.
#pragma once
#include "../core/util.h"
#include <algorithm>

namespace qc {
class GbsStep {
public:
    double tolerance = 1e-13;
    double smallest = 1e-3; // shortest step in s
    std::vector<dvec3> a0;  // accelerations at the start of the last step

    // Moves the positions r and the speeds v by one step. `direction` is +1 or -1. The step is not longer
    // than `h` and `limit`. If the error is too large, the step becomes shorter. After the call, h is the
    // proposal for the next step. The result is the length of the step. `accelerate(r, v, a)` calculates the
    // accelerations. `exists(i)` is false for bodies that do not exist.
    template <class Accelerate, class Exists>
    double advance(std::vector<dvec3> &r, std::vector<dvec3> &v, double direction, double &h, double limit,
                   Accelerate &&accelerate, Exists &&exists) {
        size_t N = r.size();
        accelerate(r, v, a0);
        for (;;) {
            double len = std::min(h, limit);
            int good = -1;
            for (int j = 0; j < rows && good < 0; ++j) {
                midpoint(r, v, direction * len, 2 * (j + 1), accelerate);
                double err = 0;
                Tr[j] = R;
                Tv[j] = V;                         // column 0 of row j
                for (int q = j - 1; q >= 0; --q) { // Aitken-Neville extrapolation in (sub-step)^2
                    double ratio = double(j + 1) / (q + 1), f = 1 / (ratio * ratio - 1);
                    err = 0;
                    for (size_t i = 0; i < N; ++i) {
                        dvec3 dr = (R[i] - Tr[q][i]) * f, dv = (V[i] - Tv[q][i]) * f;
                        R[i] += dr;
                        V[i] += dv;
                        Tr[q][i] = R[i];
                        Tv[q][i] = V[i];
                        if (!exists(i)) continue;
                        // Relative error, with the distance that the body moves in one step as the scale.
                        double e =
                            glm::length(dr) / (glm::length(R[i] - r[i]) + 1e-3 * glm::length(R[i]) + 1e-9);
                        // A step that is much too long gives values that are too large for a number, and then
                        // "not a number" (NaN). std::max() ignores NaN, thus this needs its own check.
                        if (!std::isfinite(e + glm::dot(V[i], V[i]))) e = 1e300;
                        err = std::max(err, e);
                    }
                }
                // Now R and V contain the best estimate of this row.
                if (j >= 2 && err < tolerance * 10) good = j;
            }
            if (good >= 0) {
                for (size_t i = 0; i < N; ++i)
                    if (exists(i)) {
                        r[i] = R[i];
                        v[i] = V[i];
                    }
                double next = len * (good <= 4 ? 1.4 : good >= 7 ? 0.75 : 1.0);
                // The limit made this step short. Then the old proposal stays, if it is larger.
                h = len < h ? std::max(h, next) : next;
                return len;
            }
            h = len * 0.5;
            if (h < smallest) { // A singular encounter. Take a short simple step and continue.
                for (size_t i = 0; i < N; ++i) {
                    if (std::isfinite(glm::dot(a0[i], a0[i]))) v[i] += direction * h * a0[i];
                    r[i] += direction * h * v[i];
                }
                double done = h;
                h = smallest * 1000;
                return done;
            }
        }
    }

private:
    static constexpr int rows = 8;
    std::vector<dvec3> Tr[rows], Tv[rows], R, V, rp, vp, rc, vc, a; // tables and work memory

    // Gragg's modified midpoint rule: goes over the interval H with n equal sub-steps. Its error contains
    // only even powers of the sub-step. This makes the extrapolation above so efficient. The result is in R
    // and V.
    template <class Accelerate>
    void midpoint(const std::vector<dvec3> &r, const std::vector<dvec3> &v, double H, int n,
                  Accelerate &&accelerate) {
        size_t N = r.size();
        double s = H / n;
        for (auto *x : {&rp, &vp, &rc, &vc, &R, &V}) x->resize(N);
        for (size_t i = 0; i < N; ++i) {
            rp[i] = r[i];
            vp[i] = v[i];
            rc[i] = rp[i] + s * vp[i];
            vc[i] = vp[i] + s * a0[i];
        }
        for (int q = 1; q < n; ++q) {
            accelerate(rc, vc, a);
            for (size_t i = 0; i < N; ++i) {
                dvec3 rn = rp[i] + 2 * s * vc[i], vn = vp[i] + 2 * s * a[i];
                rp[i] = rc[i];
                vp[i] = vc[i];
                rc[i] = rn;
                vc[i] = vn;
            }
        }
        accelerate(rc, vc, a);
        for (size_t i = 0; i < N; ++i) {
            R[i] = 0.5 * (rc[i] + rp[i] + s * vc[i]);
            V[i] = 0.5 * (vc[i] + vp[i] + s * a[i]);
        }
    }
};
} // namespace qc
