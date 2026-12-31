#include "sphere.h"
#include <algorithm>

namespace qc {

// ---- The map -------------------------------------------------------------------------------------

void Field::make(int w, int h, float value) {
    nx = w;
    ny = h;
    mask = w - 1;
    v.assign(size_t(w) * h, value);
}

float Field::sample(float x, float y) const {
    const int i0 = int(std::floor(x)), j0 = int(std::floor(y));
    const float fx = x - i0, fy = y - j0;
    const float a = at(i0, j0), b = at(i0 + 1, j0), c = at(i0, j0 + 1), d = at(i0 + 1, j0 + 1);
    return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
}

double areaMean(const Field &f) {
    if (f.nx <= 0 || f.ny <= 0) return 0;
    double sum = 0, area = 0;
    for (int j = 0; j < f.ny; ++j) {
        const double c = std::cos(latOf(j, f.ny));
        double row = 0;
        for (int i = 0; i < f.nx; ++i) row += f.v[size_t(j) * f.nx + i];
        sum += row * c;
        area += c * f.nx;
    }
    return area > 0 ? sum / area : 0;
}

// ---- Filters --------------------------------------------------------------------------------------

// Near the poles the cells are narrow, thus the same operator smooths more there. Both effects are
// wanted: the saw teeth go away and the poles, where the map has far too many cells, stay calm.
void laplaceCells(const Field &f, Field &out) {
    const int nx = f.nx, ny = f.ny;
    for (int j = 0; j < ny; ++j) {
        const bool edge = j == 0 || j == ny - 1;
        float *o = &out.v[size_t(j) * nx];
        if (edge) { // the rows at the poles need the step over the pole
            for (int i = 0; i < nx; ++i)
                o[i] = f.at(i - 1, j) + f.at(i + 1, j) + f.at(i, j - 1) + f.at(i, j + 1) - 4 * f.at(i, j);
            continue;
        }
        const float *c = &f.v[size_t(j) * nx], *n = c - nx, *s = c + nx;
        o[0] = c[nx - 1] + c[1] + n[0] + s[0] - 4 * c[0];
        for (int i = 1; i < nx - 1; ++i) o[i] = c[i - 1] + c[i + 1] + n[i] + s[i] - 4 * c[i];
        o[nx - 1] = c[nx - 2] + c[0] + n[nx - 1] + s[nx - 1] - 4 * c[nx - 1];
    }
}

// The stencil is the one that SpherePoisson inverts, thus the two fit together exactly and a half-
// implicit step is consistent. At the pole the wall between the cells has the length zero, thus the
// flow over the pole stops by itself and no special rule is needed.
void laplaceSphere(const Field &f, Field &out, double a) {
    const int nx = f.nx, ny = f.ny;
    const double dphi = k::pi / ny, dlam = 2 * k::pi / nx, a2 = a * a;
    for (int j = 0; j < ny; ++j) {
        const double c = std::sin((j + .5) * dphi); // cosine of the latitude
        // The parts of the two walls to the north and to the south, and of the two walls beside.
        const float north = float(std::sin(j * dphi) / (c * dphi * dphi * a2));
        const float south = float(std::sin((j + 1) * dphi) / (c * dphi * dphi * a2));
        const float beside = float(1 / (c * c * dlam * dlam * a2));
        for (int i = 0; i < nx; ++i) {
            const float here = f.at(i, j);
            out.v[size_t(j) * nx + i] = north * (f.at(i, j - 1) - here) + south * (f.at(i, j + 1) - here) +
                                        beside * (f.at(i - 1, j) + f.at(i + 1, j) - 2 * here);
        }
    }
}

// Two second differences, one after the other, give a filter of the fourth order: it damps the smallest
// wave 47 times more than a wave of 8 cells. Every weather model needs such a filter, or the smallest
// waves win.
void hyperFilter(Field &f, Field &w1, Field &w2, float strength) {
    laplaceCells(f, w1);
    laplaceCells(w1, w2);
    for (size_t n = 0; n < f.v.size(); ++n) f.v[n] -= w2.v[n] * strength;
}

// Noise in single cells would go away in the filter above, thus the noise first goes through a few
// passes of averaging.
void addNoise(Field &f, Field &work, uint64_t seed, float amount, int passes) {
    for (size_t n = 0; n < f.v.size(); ++n)
        work.v[n] = float(double(hash64(seed + n) >> 11) * 0x1.0p-53 - .5);
    for (int p = 0; p < passes; ++p)
        for (int j = 0; j < f.ny; ++j)
            for (int i = 0; i < f.nx; ++i) {
                const float s = work.at(i - 1, j) + work.at(i + 1, j) + work.at(i, j - 1) + work.at(i, j + 1);
                work.v[size_t(j) * f.nx + i] = (work.at(i, j) * 2 + s) / 6;
            }
    for (size_t n = 0; n < f.v.size(); ++n) f.v[n] += work.v[n] * amount;
}

// ---- The equation of Poisson on a sphere -----------------------------------------------------------

void SpherePoisson::prepare(int w, int h, double r, double helm) {
    prepare(w, h, r, std::vector<double>(size_t(h), helm));
}

void SpherePoisson::prepare(int w, int h, double r, const std::vector<double> &helm) {
    nx = w;
    ny = h;
    radius = r;
    const double dphi = k::pi / ny, dlam = 2 * k::pi / nx;
    // The operator on the sphere, written for one cell: the two neighbours along the meridian carry the
    // length of the cell wall between them (the cosine of the latitude of that wall), and the two
    // neighbours along the circle of latitude carry 1 / cos^2. At the pole the wall has the length zero,
    // thus the last row closes itself and needs no special rule.
    above.resize(ny);
    below.resize(ny);
    longest.resize(ny);
    for (int j = 0; j < ny; ++j) {
        const double c = std::sin((j + .5) * dphi); // cosine of the latitude of the row
        above[j] = std::sin(j * dphi) / (c * dphi * dphi);
        below[j] = std::sin((j + 1) * dphi) / (c * dphi * dphi);
        longest[j] = std::clamp(int(nx / 2 * std::min(1., 1.4 * c)), 2, nx / 2);
    }
    // A wave and its mirror image have the same factors, thus only half of the waves need them.
    const int waves = nx / 2 + 1;
    sup.resize(size_t(waves) * ny);
    inv.resize(size_t(waves) * ny);
    for (int m = 0; m < waves; ++m) {
        // The exact value of the second difference for the wave number m along a circle of latitude.
        const double cm = 2 * (1 - std::cos(2 * k::pi * m / nx)) / (dlam * dlam);
        double prev = 0; // the factor of Thomas of the row above
        for (int j = 0; j < ny; ++j) {
            const double c = std::sin((j + .5) * dphi);
            // The wave that is the same all around the planet (m = 0) leaves the answer free to move by
            // a constant. A very small number on the diagonal selects the answer that is near zero.
            // With a Helmholtz constant the diagonal is already strong, and the answer is then unique.
            const double eps = m == 0 && helm[j] <= 0 ? 1e-7 / (dphi * dphi) : 0;
            // The operator works in radians, thus the Helmholtz constant, which is in 1/m^2, carries
            // the square of the radius.
            const double diag = -(above[j] + below[j] + cm / (c * c)) - eps - helm[j] * r * r;
            const double wgt = 1 / (diag - above[j] * prev);
            inv[size_t(m) * ny + j] = wgt;
            prev = below[j] * wgt;
            sup[size_t(m) * ny + j] = prev;
        }
    }
    turnC.resize(nx);
    turnS.resize(nx);
    for (int i = 0; i < nx; ++i) {
        turnC[i] = float(std::cos(2 * k::pi * i / nx));
        turnS[i] = float(std::sin(2 * k::pi * i / nx));
    }
    re.assign(size_t(nx) * ny, 0.f);
    im.assign(size_t(nx) * ny, 0.f);
    wr.assign(size_t(nx) * ny, 0.f);
    wi.assign(size_t(nx) * ny, 0.f);
}

// The Fourier transform along the circles of latitude, for all rows at the same time.
//
// The usual form of the fast transform first sorts the values and then works on one row. This form
// (Stockham) needs no sorting, because it writes each pass into a second array in the right order. The
// innermost loop runs over the rows, and all rows do the same sum. The processor can therefore do eight
// rows with one instruction, and the whole map costs a tenth of a millisecond.
void SpherePoisson::transform(bool inverse) const {
    float *xr = re.data(), *xi = im.data(), *yr = wr.data(), *yi = wi.data();
    const size_t rows = size_t(ny);
    for (int len = nx, stride = 1; len > 1; len /= 2, stride *= 2) {
        const int half = len / 2;
        for (int p = 0; p < half; ++p) {
            const float cr = turnC[p * stride], ci = inverse ? turnS[p * stride] : -turnS[p * stride];
            for (int q = 0; q < stride; ++q) {
                // a and b go in; their sum and their turned difference come out.
                const size_t a = size_t(q + stride * p) * rows, b = size_t(q + stride * (p + half)) * rows;
                const size_t c = size_t(q + stride * 2 * p) * rows,
                             d = size_t(q + stride * (2 * p + 1)) * rows;
                const float *__restrict ar = xr + a, *__restrict ai = xi + a;
                const float *__restrict br = xr + b, *__restrict bi = xi + b;
                float *__restrict sr = yr + c, *__restrict si = yi + c;
                float *__restrict tr = yr + d, *__restrict ti = yi + d;
                for (size_t j = 0; j < rows; ++j) {
                    const float dr = ar[j] - br[j], di = ai[j] - bi[j];
                    sr[j] = ar[j] + br[j];
                    si[j] = ai[j] + bi[j];
                    tr[j] = dr * cr - di * ci;
                    ti[j] = dr * ci + di * cr;
                }
            }
        }
        std::swap(xr, yr);
        std::swap(xi, yi);
    }
    if (xr != re.data()) { // the last pass ended in the work space
        re.swap(wr);
        im.swap(wi);
    }
}

void SpherePoisson::solve(const std::vector<float> &rhs, std::vector<float> &out) const {
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) re[size_t(i) * ny + j] = rhs[size_t(j) * nx + i];
    std::fill(im.begin(), im.end(), 0.f);
    transform(false);
    const double scale = radius * radius / nx; // the transform and its reverse together multiply by nx
    std::vector<double> dr(ny), di(ny);
    for (int m = 0; m <= nx / 2; ++m) { // one system of equations for each wave
        float *r = &re[size_t(m) * ny], *i = &im[size_t(m) * ny];
        const double *weight = &inv[size_t(m) * ny], *up = &sup[size_t(m) * ny];
        double pr = 0, pi = 0;
        for (int j = 0; j < ny; ++j) { // down the latitudes
            pr = (r[j] * scale - above[j] * pr) * weight[j];
            pi = (i[j] * scale - above[j] * pi) * weight[j];
            dr[j] = pr;
            di[j] = pi;
        }
        double xr = 0, xi = 0;
        for (int j = ny - 1; j >= 0; --j) { // and up again
            xr = dr[j] - (j < ny - 1 ? up[j] * xr : 0);
            xi = di[j] - (j < ny - 1 ? up[j] * xi : 0);
            const bool keep = m <= longest[j]; // see the note on the poles in the header
            r[j] = keep ? float(xr) : 0.f;
            i[j] = keep ? float(xi) : 0.f;
        }
        if (m > 0 && m < nx / 2) { // the mirror image of the wave: a map of real numbers needs it
            float *r2 = &re[size_t(nx - m) * ny], *i2 = &im[size_t(nx - m) * ny];
            for (int j = 0; j < ny; ++j) {
                r2[j] = r[j];
                i2[j] = -i[j];
            }
        }
    }
    transform(true);
    out.resize(rhs.size());
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) out[size_t(j) * nx + i] = re[size_t(i) * ny + j];
}
} // namespace qc
