#include "tdse.h"
#include "../core/constants.h"
#include <cmath>

namespace qc {
// Returns the short name of preset p, for the menu.
const char *Tdse::presetName(int p) {
    static const char *n[] = {"Double slit",           "Tunnel through a barrier", "Harmonic trap",
                              "Electron at a nucleus", "Scatter from an atom",     "Two particles that repel",
                              "Crystal lattice"};
    return n[p];
}

// Returns the explanation of preset p.
const char *Tdse::presetInfo(int p) {
    static const char *n[] = {
        "One electron goes through two slits. The two paths interfere with each other.",
        "The electron has less energy than the wall. A part of the wave goes through it.",
        "A coherent state moves in a parabolic trap. It keeps its shape, as a classical particle does.",
        "An electron moves near a proton (soft Coulomb potential). Parts of the wave stay in bound states.",
        "An electron hits a repulsive atom. The result is a circular scattered wave.",
        "The two axes are the positions of two particles on one line. The wave reflects from the diagonal, "
        "where they touch.",
        "An electron moves in a periodic potential. This makes the energy bands of solids."};
    return n[p];
}

// Loads preset p: sets the start wave function and the potential.
// The start state is a Gaussian wave packet at (x0, y0) with mean momentum (kx, ky).
void Tdse::reset(int p) {
    preset = p;
    time = 0;
    psi.assign(N * N, C(0));
    double x0 = -L * 0.25, y0 = 0, kx = momentum, ky = 0, sx = width, sy = width;
    if (p == DoubleSlit) sy = width * 1.6;
    if (p == Harmonic) {
        x0 = -L * 0.2;
        kx = 0;
        // Width of the ground state: sigma = sqrt(1 / (2 omega)), omega = 0.15.
        // With this width the packet is a coherent state.
        sx = sy = std::sqrt(0.5 / 0.15);
        ky = momentum * 0.5;
    }
    if (p == Atom) {
        x0 = -10;
        kx = 0;
        ky = 0.35;
        sx = sy = 3;
    }
    if (p == TwoParticles) {
        x0 = -L * 0.2;
        y0 = L * 0.2;
        kx = momentum;
        ky = -momentum;
    }
    if (p == Lattice) { x0 = 0; }
    double d = L / N;
    for (int j = 0; j < N; ++j)
        for (int i = 0; i < N; ++i) { // a Gaussian wave packet with mean momentum k
            double x = (i - N / 2) * d, y = (j - N / 2) * d;
            // exp(-x^2 / (4 sigma^2)) gives |psi|^2 the standard deviation sigma.
            double g = std::exp(-(x - x0) * (x - x0) / (4 * sx * sx) - (y - y0) * (y - y0) / (4 * sy * sy));
            // The phase k.r gives the packet its momentum.
            psi[j * N + i] = C(std::polar(g, kx * x + ky * y));
        }
    // Normalise: the total probability is 1.
    double s = float(1 / std::sqrt(norm()));
    for (auto &c : psi) c *= float(s);
    rebuildPotential();
}

// Fills V with the potential of the current preset (hartree).
// The origin is in the centre of the grid. d is the distance between grid points.
void Tdse::rebuildPotential() {
    V.assign(N * N, 0);
    double d = L / N;
    for (int j = 0; j < N; ++j)
        for (int i = 0; i < N; ++i) {
            double x = (i - N / 2) * d, y = (j - N / 2) * d, v = 0;
            switch (preset) {
            case DoubleSlit:
                // A wall at x = 0 with two openings centred at y = -5 and y = +5.
                if (std::abs(x) < 1.0 && !(std::abs(std::abs(y) - 5.0) < 1.6)) v = height * 10;
                break;
            case Barrier:
                if (std::abs(x) < 0.8) v = height * 0.75;
                break;
            case Harmonic:
                // Harmonic oscillator: V = omega^2 r^2 / 2.
                v = 0.5 * 0.15 * 0.15 * (x * x + y * y);
                break;
            case Atom:
                // Soft Coulomb potential. The 0.5 prevents an infinite value at the centre.
                v = -height * 0.25 / std::sqrt(x * x + y * y + 0.5);
                break;
            case Scatter:
                // A repulsive Gaussian hill.
                v = height * 2 * std::exp(-(x * x + y * y) / 6);
                break;
            case TwoParticles:
                // x and y are the positions of particle 1 and particle 2. The repulsion depends on x - y.
                v = height * 0.6 / std::sqrt((x - y) * (x - y) + 0.6);
                break;
            case Lattice: {
                // A square lattice of wells with period a.
                double a = 6.0, sx = std::sin(k::pi * x / a), sy = std::sin(k::pi * y / a);
                v = -height * 0.5 * std::exp(-4 * (sx * sx + sy * sy));
                break;
            }
            }
            V[j * N + i] = float(v);
        }
    // The value -1 forces tables() to calculate the phase factors again.
    tableDt = -1;
}

// Calculates the tables for one time step: the phase factors, the FFT twiddle factors and the
// bit-reversed indices. It does this again only if dt, L or the magnetic field changed.
void Tdse::tables() {
    if (tableDt == dt && tableL == L && tableB == magnetic) return;
    tableDt = dt;
    tableL = L;
    tableB = magnetic;
    expV.resize(N * N);
    expT.resize(N * N);
    double dx = L / N, dk = 2 * k::pi / L;
    for (int j = 0; j < N; ++j)
        for (int i = 0; i < N; ++i) {
            double x = (i - N / 2) * dx, y = (j - N / 2) * dx;
            // The absorbing edge is a smooth imaginary potential.
            // e is 0 at the centre and 1 at the edge. The loss starts at e = 0.85.
            double e = std::max(std::abs(x), std::abs(y)) / (L / 2), loss = 0;
            if (absorb && e > 0.85) {
                double q = (e - 0.85) / 0.15;
                loss = 1.5 * q * q;
            }
            double dia = magnetic * magnetic / 8 * (x * x + y * y); // diamagnetic term of a uniform field B
            // Half step in position space: exp(-i V dt / 2), times the loss at the edge.
            expV[j * N + i] = C(std::polar(std::exp(-loss * dt * 0.5), -(V[j * N + i] + dia) * dt * 0.5));
            // FFT order: the first half of the indices holds k >= 0, the second half holds k < 0.
            // Full step in momentum space: exp(-i k^2 dt / 2).
            double kx = (i < N / 2 ? i : i - N) * dk, ky = (j < N / 2 ? j : j - N) * dk;
            expT[j * N + i] = C(std::polar(1.0, -(kx * kx + ky * ky) * 0.5 * dt));
        }
    // Phases of the three shears that rotate the wave by the angle B dt / 2. The shear along x moves the row
    // y by y tan(angle / 2). The shear along y moves the column x by -x sin(angle).
    shearX.assign(magnetic != 0 ? N * N : 0, C(1));
    shearY = shearX;
    if (magnetic != 0)
        for (int j = 0; j < N; ++j)
            for (int i = 0; i < N; ++i) {
                double angle = magnetic * dt * 0.5, freq = 2 * k::pi * (i < N / 2 ? i : i - N) / N,
                       cells = j - N / 2;
                shearX[j * N + i] = C(std::polar(1.0, freq * cells * std::tan(angle / 2)));
                shearY[j * N + i] = C(std::polar(1.0, -freq * cells * std::sin(angle)));
            }
    // Twiddle factors of the FFT: exp(-2 pi i k / N).
    tw.resize(N / 2);
    for (int i = 0; i < N / 2; ++i) tw[i] = C(std::polar(1.0, -2 * k::pi * i / N));
    // rev[i] is i with its bits in the opposite order. The FFT uses it to order the input.
    rev.assign(N, 0);
    int bits = 0;
    while (1 << bits < N) ++bits;
    for (int i = 0; i < N; ++i)
        for (int b = 0; b < bits; ++b)
            if (i >> b & 1) rev[i] |= 1 << (bits - 1 - b);
}

// Fourier transform of one row in place (radix-2 Cooley-Tukey). It does not divide by N.
void Tdse::line(C *p, bool inv) const {
    for (int i = 0; i < N; ++i)
        if (i < rev[i]) std::swap(p[i], p[rev[i]]);
    // len is the size of the sub-transforms. It doubles in each stage.
    // st is the step through the twiddle table for this size.
    for (int len = 2; len <= N; len <<= 1)
        for (int i = 0, st = N / len; i < N; i += len)
            for (int j = 0; j < len / 2; ++j) {
                C w = tw[j * st];
                if (inv) w = std::conj(w);
                C u = p[i + j], q = p[i + j + len / 2];
                // The complex product q * w, written by hand. The std::complex operator
                // can add slow checks for infinite values.
                // Then comes the butterfly: u + v and u - v.
                C v(q.real() * w.real() - q.imag() * w.imag(), q.real() * w.imag() + q.imag() * w.real());
                p[i + j] = u + v;
                p[i + j + len / 2] = u - v;
            }
}

// Multiplies the frequencies of each row by a table of phases. A phase that is proportional to the frequency
// moves the row by any distance, also by a part of a grid cell. The result is exact: nothing gets lost.
void Tdse::shear(const std::vector<C> &phase) {
    parallelFor(
        N,
        [&](int b, int e) {
            for (int j = b; j < e; ++j) {
                C *p = &psi[j * N];
                line(p, false);
                for (int i = 0; i < N; ++i) {
                    C a = p[i], q = phase[j * N + i];
                    p[i] = C(a.real() * q.real() - a.imag() * q.imag(),
                             a.real() * q.imag() + a.imag() * q.real()) *
                           (1.f / N);
                }
                line(p, true);
            }
        },
        16);
}

// Swaps rows and columns of psi.
void Tdse::transpose() {
    tmp.resize(N * N);
    parallelFor(
        N,
        [&](int b, int e) {
            for (int j = b; j < e; ++j)
                for (int i = 0; i < N; ++i) tmp[j * N + i] = psi[i * N + j];
        },
        16);
    psi.swap(tmp);
}

// Two-dimensional fast Fourier transform of an N x N array, in place.
// inv selects the inverse transform. It uses tmp, thus tables() must run first.
void Tdse::fft(std::vector<C> &a, bool inv) const {
    tmp.resize(N * N);
    // Transform the rows, transpose, transform the rows again, transpose.
    // A transpose turns columns into rows, thus line() always reads memory in sequence.
    for (int pass = 0; pass < 2; ++pass) {
        parallelFor(
            N,
            [&](int b, int e) {
                for (int j = b; j < e; ++j) line(&a[j * N], inv);
            },
            16);
        parallelFor(
            N,
            [&](int b, int e) {
                for (int j = b; j < e; ++j)
                    for (int i = 0; i < N; ++i) tmp[j * N + i] = a[i * N + j];
            },
            16);
        a.swap(tmp);
    }
    // The inverse transform divides by N^2.
    if (inv) {
        float s = 1.f / (N * N);
        for (auto &c : a) c *= s;
    }
}

// Moves the wave function forward by count time steps, with the split-step Fourier method:
// half step of V, full step of kinetic energy, half step of V.
void Tdse::step(int count) {
    tables();
    // Multiplies psi by a table of phase factors, point by point.
    auto mul = [&](const std::vector<C> &f) {
        for (int i = 0; i < N * N; ++i) {
            C a = psi[i], b = f[i];
            psi[i] = C(a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real());
        }
    };
    for (int s = 0; s < count; ++s) {
        mul(expV);
        fft(psi, false);
        mul(expT);
        fft(psi, true);
        mul(expV); // Strang splitting, error of order dt^3
        // Paramagnetic term (B/2) L_z: it turns the wave function by the angle B dt / 2. Three shears
        // (x, y, x) make an exact rotation. An interpolation between grid points would lose a part of the
        // wave in each step.
        if (magnetic != 0) {
            shear(shearX);
            transpose();
            shear(shearY);
            transpose();
            shear(shearX);
        }
        time += dt;
    }
}

// Returns the total probability: the sum of |psi|^2 times the cell area d^2.
double Tdse::norm() const {
    double s = 0, d = L / N;
    for (auto &c : psi) s += std::norm(c);
    return s * d * d;
}

// Returns the mean position (<x>, <y>), in Bohr radii. It divides by the total weight.
dvec3 Tdse::mean() const {
    dvec3 m(0);
    double s = 0, d = L / N;
    for (int j = 0; j < N; ++j)
        for (int i = 0; i < N; ++i) {
            double p = std::norm(psi[j * N + i]);
            m += p * d * dvec3(i - N / 2, j - N / 2, 0);
            s += p;
        }
    return m / std::max(s, 1e-30);
}

// Returns the probability to find the particle in the right half of the box.
double Tdse::probabilityRight() const {
    double s = 0, d = L / N;
    for (int j = 0; j < N; ++j)
        for (int i = N / 2; i < N; ++i) s += std::norm(psi[j * N + i]);
    return s * d * d;
}

// Returns the mean energy <V> + <T> in hartree. V is from position space.
// The kinetic energy k^2 / 2 is from momentum space. A magnetic field adds two terms:
// (B/2) L_z, and B^2 r^2 / 8.
double Tdse::energy() const {
    double pot = 0, kin = 0, nk = 0, np = 0, dk = 2 * k::pi / L;
    auto f = psi;
    // The FFT needs the tables. tables() changes only cached data, thus const_cast removes
    // the const of this function for the call.
    const_cast<Tdse *>(this)->tables();
    fft(f, false);
    for (int j = 0; j < N; ++j)
        for (int i = 0; i < N; ++i) {
            double p = std::norm(psi[j * N + i]), q = std::norm(f[j * N + i]),
                   kx = (i < N / 2 ? i : i - N) * dk, ky = (j < N / 2 ? j : j - N) * dk;
            pot += p * V[j * N + i];
            np += p;
            kin += q * (kx * kx + ky * ky) * 0.5;
            nk += q;
        }
    double field = 0;
    if (magnetic != 0) {
        // L_z = -i (x d/dy - y d/dx). The derivatives are differences of fourth order between grid points.
        double d = L / N;
        auto at = [&](int i, int j) { return i < 0 || j < 0 || i >= N || j >= N ? C(0) : psi[j * N + i]; };
        for (int j = 0; j < N; ++j)
            for (int i = 0; i < N; ++i) {
                double x = (i - N / 2) * d, y = (j - N / 2) * d;
                std::complex<double> f0(psi[j * N + i]),
                    dx(8.f * (at(i + 1, j) - at(i - 1, j)) - (at(i + 2, j) - at(i - 2, j))),
                    dy(8.f * (at(i, j + 1) - at(i, j - 1)) - (at(i, j + 2) - at(i, j - 2))),
                    turn = std::conj(f0) * (x * dy - y * dx) / (12 * d);
                // The real part of -i * turn is the imaginary part of turn.
                field +=
                    magnetic / 2 * turn.imag() + magnetic * magnetic / 8 * (x * x + y * y) * std::norm(f0);
            }
    }
    // Each sum has its own total weight, thus the scale of the FFT cancels.
    return (pot + field) / np + kin / nk;
}

void Tdse::measure(Rng &rng) { // Born rule: the probability of a result is |psi|^2
    double total = 0;
    for (auto &c : psi) total += std::norm(c);
    // Select one grid point: subtract the probabilities until the random number is used up.
    double pick = rng.uniform() * total;
    int at = 0;
    for (int i = 0; i < N * N; ++i) {
        pick -= std::norm(psi[i]);
        if (pick <= 0) {
            at = i;
            break;
        }
    }
    double d = L / N, x0 = (at % N - N / 2) * d, y0 = (at / N - N / 2) * d, w = 1.5;
    // The detector has a resolution w. The state after the measurement is a narrow packet at the result.
    for (int j = 0; j < N; ++j)
        for (int i = 0; i < N; ++i) {
            double x = (i - N / 2) * d - x0, y = (j - N / 2) * d - y0;
            psi[j * N + i] = C(float(std::exp(-(x * x + y * y) / (4 * w * w))), 0);
        }
    // Normalise the new state.
    float s = float(1 / std::sqrt(norm()));
    for (auto &c : psi) c *= s;
}
} // namespace qc
