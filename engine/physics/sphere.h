// Tools for numbers on the surface of a sphere. The models of the air and of the plasma of a star share
// them: a map of longitude and latitude, a solver for the equation of Poisson, and a few filters.
#pragma once
#include "../core/constants.h"
#include "../core/util.h"
#include <cmath>
#include <cstdint>
#include <vector>

namespace qc {

// ---- The map -------------------------------------------------------------------------------------

// One number for each cell of the map. Column 0 starts at longitude -180 degrees, row 0 is the row next
// to the north pole. The helpers go around the planet in longitude and step over the pole in latitude,
// thus the air can flow over the pole and nothing piles up there.
struct Field {
    int nx = 0, ny = 0, mask = 0; // mask = nx - 1, see index()
    std::vector<float> v;

    void make(int w, int h, float value = 0);

    // Cell number for any pair of indices. A step over the pole also moves half way around the planet.
    // nx is a power of two, thus one AND does the step around the planet, also for a negative number.
    // A remainder would need a division, and this function runs millions of times in each second.
    // A width that is not a power of two gives wrong cells and even cells outside the map, thus every
    // model must choose its width from 64, 128, 256 and 512.
    int index(int i, int j) const {
        if (j < 0) {
            j = -1 - j;
            i += nx / 2;
        } else if (j >= ny) {
            j = 2 * ny - 1 - j;
            i += nx / 2;
        }
        return j * nx + (i & mask);
    }

    float at(int i, int j) const { return v[index(i, j)]; }

    float &ref(int i, int j) { return v[index(i, j)]; }

    // The value between the cells, from the four cells around the point. x and y count cells from the
    // centre of cell (0, 0).
    float sample(float x, float y) const;

    // The same at a place on the planet, in radians.
    float where(double lon, double lat) const {
        return sample(float((lon + k::pi) / (2 * k::pi) * nx - .5),
                      float((k::pi / 2 - lat) / k::pi * ny - .5));
    }
};

// Latitude of a row and longitude of a column, in radians. Row 0 is next to the north pole.
inline double latOf(int j, int ny) { return k::pi / 2 - (j + .5) * k::pi / ny; }

inline double lonOf(int i, int nx) { return -k::pi + (i + .5) * 2 * k::pi / nx; }

// How much a latitude belongs to the belt of the storms, 0 = tropics, 1 = storms.
inline double stormBelt(double lat) {
    const double x = std::min(std::max((std::fabs(lat) * 180 / k::pi - 15) / 18, 0.), 1.);
    return x * x * (3 - 2 * x);
}

// ---- Reading between the cells ---------------------------------------------------------------------
//
// The models move their fields with the wind in this way: each cell looks back along the wind to the
// place where its air was one step ago, and takes the value from there ("semi-Lagrangian" step). That
// place lies between the cells, thus the value must be worked out from the cells around it.
//
// A straight line between two cells smears the field a little in every step, and after a day a front is
// gone. The cubic curve of Catmull and Rom goes through four cells and keeps the front sharp.

// The sixteen cells around a point and the weight of each column and row. Fields of the same size can
// share one stencil, thus the weights are worked out only once.
struct Stencil {
    int i0, j0;         // the cell to the north-west of the point
    float wx[4], wy[4]; // weights of the four columns and the four rows
    float fx, fy;       // the point between the cells, 0 to 1
};

inline Stencil stencilAt(float x, float y) {
    Stencil s;
    s.i0 = int(std::floor(x));
    s.j0 = int(std::floor(y));
    s.fx = x - float(s.i0);
    s.fy = y - float(s.j0);
    auto weights = [](float t, float *w) { // Catmull and Rom
        const float t2 = t * t, t3 = t2 * t;
        w[0] = -.5f * t3 + t2 - .5f * t;
        w[1] = 1.5f * t3 - 2.5f * t2 + 1;
        w[2] = -1.5f * t3 + 2 * t2 + .5f * t;
        w[3] = .5f * t3 - .5f * t2;
    };
    weights(s.fx, s.wx);
    weights(s.fy, s.wy);
    return s;
}

// The cubic value. With `safe`, the result never leaves the range of the four nearest cells. A curve
// can swing past its points, and water or cloud below zero has no meaning.
inline float cubic(const Field &f, const Stencil &s, bool safe) {
    float sum = 0, lo = 1e30f, hi = -1e30f;
    if (s.j0 >= 1 && s.j0 + 2 < f.ny) { // away from the poles: four plain rows
        const int a = (s.i0 - 1) & f.mask, b = s.i0 & f.mask, c = (s.i0 + 1) & f.mask,
                  d = (s.i0 + 2) & f.mask;
        for (int q = 0; q < 4; ++q) {
            const float *r = &f.v[size_t(s.j0 - 1 + q) * f.nx];
            sum += s.wy[q] * (s.wx[0] * r[a] + s.wx[1] * r[b] + s.wx[2] * r[c] + s.wx[3] * r[d]);
            if (safe && (q == 1 || q == 2)) {
                lo = std::min(lo, std::min(r[b], r[c]));
                hi = std::max(hi, std::max(r[b], r[c]));
            }
        }
    } else {
        for (int q = 0; q < 4; ++q)
            for (int p = 0; p < 4; ++p) {
                const float v = f.at(s.i0 - 1 + p, s.j0 - 1 + q);
                sum += s.wy[q] * s.wx[p] * v;
                if ((p == 1 || p == 2) && (q == 1 || q == 2)) {
                    lo = std::min(lo, v);
                    hi = std::max(hi, v);
                }
            }
    }
    return safe ? std::min(std::max(sum, lo), hi) : sum;
}

// The straight line between the four nearest cells, from the same stencil.
inline float linear(const Field &f, const Stencil &s) {
    const float a = f.at(s.i0, s.j0), b = f.at(s.i0 + 1, s.j0);
    const float c = f.at(s.i0, s.j0 + 1), d = f.at(s.i0 + 1, s.j0 + 1);
    return (a + (b - a) * s.fx) * (1 - s.fy) + (c + (d - c) * s.fx) * s.fy;
}

// ---- The solver -----------------------------------------------------------------------------------

// Solves laplace(out) - helm * out = rhs on a sphere of the given radius. With helm = 0 this is the
// equation of Poisson; with helm > 0 it is the equation of Helmholtz, which a weather model needs for
// its half-implicit step.
//
// The solver is exact and needs no repeats. A Fourier transform in longitude splits the map into waves
// that go around the planet. Each wave then gives one simple system of equations along the latitudes,
// and the algorithm of Thomas solves it in one pass. nx must be a power of two.
//
// Near a pole the cells become very narrow and could hold waves that no other part of the map can hold.
// The solver removes them: a row keeps only the waves that are as long as the waves at the equator.
//
// One object holds its own work space, thus two threads must not use the same object at the same time.
class SpherePoisson {
public:
    void prepare(int nx, int ny, double radius, double helm = 0);
    // The same with one constant for each row, in 1/m^2. The turn of the planet is felt differently at
    // each latitude, thus the half-implicit step needs a different constant in each row.
    void prepare(int nx, int ny, double radius, const std::vector<double> &helm);
    void solve(const std::vector<float> &rhs, std::vector<float> &out) const;

private:
    void transform(bool inverse) const; // of the arrays re and im, all rows at the same time

    int nx = 0, ny = 0;
    double radius = 1;
    std::vector<double> above, below;  // the coefficients beside the diagonal, one for each latitude
    std::vector<double> sup, inv;      // the factors of Thomas, one for each wave and latitude
    std::vector<int> longest;          // the highest wave number that a row keeps
    std::vector<float> turnC, turnS;   // cosine and sine of the angles of the transform
    mutable std::vector<float> re, im; // the waves: [wave][row]
    mutable std::vector<float> wr, wi; // work space of the transform
};

// ---- Filters and noise -----------------------------------------------------------------------------

// The second difference of a field, counted in cells and not in metres.
void laplaceCells(const Field &f, Field &out);

// The Laplace operator on the sphere: the result is in the unit of the field divided by m^2. It uses the
// same cells as SpherePoisson, thus the two fit together exactly.
void laplaceSphere(const Field &f, Field &out, double radius);

// Takes the waves of one and two cells out of a field and keeps everything larger. w1 and w2 are work
// space of the same size.
void hyperFilter(Field &f, Field &w1, Field &w2, float strength);

// Adds a smooth random field. `passes` says how often the noise is averaged, thus how wide its lumps are.
void addNoise(Field &f, Field &work, uint64_t seed, float amount, int passes);

// The mean of a field over the whole planet. A row near a pole holds fewer square kilometres than a row
// at the equator, thus each row counts by the cosine of its latitude.
double areaMean(const Field &f);
} // namespace qc
