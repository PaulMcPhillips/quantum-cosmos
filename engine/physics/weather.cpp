#include "weather.h"
#include "tectonics.h"
#include "../core/constants.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

namespace qc {

// A group of spots on the Sun lives for days or weeks, but the gas between the spots turns over in a
// quarter of an hour. A person who watches a star would therefore see the gas boil and never see a
// spot grow. The spots run on their own clock, this many times faster than the gas. The shape of the
// growth and the fall stays the law of Gnevyshev and Waldmeier; only the pace belongs to the game.
static constexpr double kSpotSpeed = 40;

// ---- Small helpers -------------------------------------------------------------------------------

// Latitude of a row and longitude of a column, in radians. Row 0 is next to the north pole.
static double latOf(int j, int ny) { return k::pi / 2 - (j + .5) * k::pi / ny; }

static double lonOf(int i, int nx) { return -k::pi + (i + .5) * 2 * k::pi / nx; }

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

// The second difference of a field, counted in cells and not in metres. Near the poles the cells are
// narrow, thus the same operator smooths more there. Both effects are wanted: the saw teeth go away and
// the poles, where the map has far too many cells, stay calm.
static void laplaceCells(const Field &f, Field &out) {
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

// The Laplace operator on the sphere: the result is in the unit of the field divided by m^2. The
// stencil is the one that SpherePoisson inverts, thus the two fit together exactly and the half-
// implicit step of the model is consistent. At the pole the wall between the cells has the length
// zero, thus the flow over the pole stops by itself and no special rule is needed.
static void laplaceSphere(const Field &f, Field &out, double a) {
    const int nx = f.nx, ny = f.ny;
    const double dphi = k::pi / ny, dlam = 2 * k::pi / nx, a2 = a * a;
    for (int j = 0; j < ny; ++j) {
        const double c = std::sin((j + .5) * dphi);                        // cosine of the latitude
        const double cn = std::sin(j * dphi), cs = std::sin((j + 1) * dphi); // the two walls
        for (int i = 0; i < nx; ++i) {
            const double here = f.at(i, j);
            const double mer = (cn * (f.at(i, j - 1) - here) + cs * (f.at(i, j + 1) - here)) / (c * dphi * dphi);
            const double zon = (f.at(i - 1, j) + f.at(i + 1, j) - 2 * here) / (c * c * dlam * dlam);
            out.v[size_t(j) * nx + i] = float((mer + zon) / a2);
        }
    }
}

// Takes the waves of one and two cells out of a field and keeps everything larger. Two second
// differences, one after the other, give a fourth-order filter: it damps the smallest wave 47 times
// more than a wave of 8 cells. Every weather model needs such a filter, or the smallest waves win.
static void hyperFilter(Field &f, Field &w1, Field &w2, float strength) {
    laplaceCells(f, w1);
    laplaceCells(w1, w2);
    for (size_t n = 0; n < f.v.size(); ++n) f.v[n] -= w2.v[n] * strength;
}

// Adds a smooth random field. Noise in single cells would go away in the filter above, thus the noise
// first goes through a few passes of averaging.
static void addNoise(Field &f, Field &work, uint64_t seed, float amount, int passes) {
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

// ---- The Fourier transform ------------------------------------------------------------------------

// One row of the map, in place. n must be a power of two. The transform splits the row into waves that
// go around the planet; each wave then becomes one simple system of equations along the latitudes.
static void fft(double *re, double *im, int n, bool inverse) {
    for (int i = 1, j = 0; i < n; ++i) { // sort the values into the order that the butterflies need
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const double ang = 2 * k::pi / len * (inverse ? 1 : -1);
        const double wr = std::cos(ang), wi = std::sin(ang);
        for (int i = 0; i < n; i += len) {
            double cr = 1, ci = 0;
            for (int j = 0; j < len / 2; ++j) {
                const int p = i + j, q = p + len / 2;
                const double vr = re[q] * cr - im[q] * ci, vi = re[q] * ci + im[q] * cr;
                re[q] = re[p] - vr;
                im[q] = im[p] - vi;
                re[p] += vr;
                im[p] += vi;
                const double nr = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = nr;
            }
        }
    }
    if (inverse)
        for (int i = 0; i < n; ++i) {
            re[i] /= n;
            im[i] /= n;
        }
}

// ---- The equation of Poisson on a sphere -----------------------------------------------------------

void SpherePoisson::prepare(int w, int h, double r, double hm) {
    nx = w;
    ny = h;
    radius = r;
    helm = hm;
    const double dphi = k::pi / ny, dlam = 2 * k::pi / nx;
    // The operator on the sphere, written for one cell: the two neighbours along the meridian carry the
    // length of the cell wall between them (the cosine of the latitude of that wall), and the two
    // neighbours along the circle of latitude carry 1 / cos^2. At the pole the wall has the length zero,
    // thus the last row closes itself and needs no special rule.
    std::vector<double> above(ny), below(ny);
    for (int j = 0; j < ny; ++j) {
        const double c = std::sin((j + .5) * dphi); // cosine of the latitude of the row
        above[j] = std::sin(j * dphi) / (c * dphi * dphi);
        below[j] = std::sin((j + 1) * dphi) / (c * dphi * dphi);
    }
    sub.resize(ny);
    for (int j = 0; j < ny; ++j) sub[j] = float(above[j]);
    sup.assign(size_t(nx) * ny, 0);
    inv.assign(size_t(nx) * ny, 0);
    for (int m = 0; m < nx; ++m) {
        // The exact value of the second difference for the wave number m along a circle of latitude.
        const double cm = 2 * (1 - std::cos(2 * k::pi * m / nx)) / (dlam * dlam);
        // The wave that is the same all around the planet (m = 0) leaves the answer free to move by a
        // constant. A very small number on the diagonal selects the answer that is near zero.
        // With a Helmholtz constant the diagonal is already strong, and the answer is then unique.
        const double eps = m == 0 && helm <= 0 ? 1e-6 / (dphi * dphi) : 0;
        double prev = 0; // the factor of Thomas of the row above
        for (int j = 0; j < ny; ++j) {
            const double c = std::sin((j + .5) * dphi);
            // The operator works in radians, thus the Helmholtz constant, which is in 1/m^2, carries
            // the square of the radius.
            const double diag = -(above[j] + below[j] + cm / (c * c)) - eps - helm * r * r;
            const double wgt = 1 / (diag - above[j] * prev);
            inv[size_t(m) * ny + j] = float(wgt);
            prev = below[j] * wgt;
            sup[size_t(m) * ny + j] = float(prev);
        }
    }
}

void SpherePoisson::solve(const std::vector<float> &rhsIn, std::vector<float> &out) const {
    const size_t n = size_t(nx) * ny;
    re.assign(n, 0);
    im.assign(n, 0);
    const double r2 = radius * radius;
    for (int j = 0; j < ny; ++j) { // one transform for each row
        for (int i = 0; i < nx; ++i) re[size_t(j) * nx + i] = rhsIn[size_t(j) * nx + i] * r2;
        fft(&re[size_t(j) * nx], &im[size_t(j) * nx], nx, false);
    }
    std::vector<double> dr(ny), di(ny);
    for (int m = 0; m < nx; ++m) { // one system of equations for each wave
        double pr = 0, pi = 0;
        for (int j = 0; j < ny; ++j) { // down the latitudes
            const size_t at = size_t(j) * nx + m;
            const double wgt = inv[size_t(m) * ny + j], a = sub[j];
            pr = (re[at] - a * pr) * wgt;
            pi = (im[at] - a * pi) * wgt;
            dr[j] = pr;
            di[j] = pi;
        }
        double xr = dr[ny - 1], xi = di[ny - 1];
        re[size_t(ny - 1) * nx + m] = xr;
        im[size_t(ny - 1) * nx + m] = xi;
        for (int j = ny - 2; j >= 0; --j) { // and up again
            const double s = sup[size_t(m) * ny + j];
            xr = dr[j] - s * xr;
            xi = di[j] - s * xi;
            re[size_t(j) * nx + m] = xr;
            im[size_t(j) * nx + m] = xi;
        }
    }
    for (int j = 0; j < ny; ++j) fft(&re[size_t(j) * nx], &im[size_t(j) * nx], nx, true);
    out.resize(n);
    for (size_t i = 0; i < n; ++i) out[i] = float(re[i]);
}

// ---- Numbers of the physics -------------------------------------------------------------------------

double saturationPressure(double kelvin) {
    const double c = kelvin - 273.15;
    return 610.94 * std::exp(17.625 * c / (c + 243.04));
}

// The model asks for the pressure above for every cell of the map in every step. A table in steps of
// a quarter of a kelvin answers ten times faster than the exponential function, and the error of the
// straight line between two entries is smaller than 0.001 %: no picture can show that.
static double tableEs(double kelvin) {
    static const std::vector<float> t = [] {
        std::vector<float> a(1401);
        for (size_t i = 0; i < a.size(); ++i) a[i] = float(saturationPressure(100 + double(i) * .25));
        return a;
    }();
    const double x = std::clamp((kelvin - 100) * 4, 0., 1399.999);
    const size_t i = size_t(x);
    return t[i] + (t[i + 1] - t[i]) * (x - double(i));
}

double saturationMix(double kelvin, double pressure) {
    const double e = tableEs(kelvin);
    return .622 * e / std::max(pressure - .378 * e, 1.);
}

double rhinesScale(double speed, double spin, double radius) {
    if (speed <= 0 || spin <= 0 || radius <= 0) return 1e30;
    const double beta = 2 * spin / radius; // change of the Coriolis number with the distance north
    return k::pi * std::sqrt(speed / beta);
}

double thermalWind(const AirSetup &s) {
    if (s.spin <= 0 || s.radius <= 0) return 0;
    // u(top) - u(ground) = (R / f) (dT/dy) ln(p_ground / p_top). The temperature falls as sin^2 of the
    // latitude, thus dT/dy carries sin(2 lat) and f carries 2 sin(lat). The two sines leave cos(lat),
    // and this function gives the value at the equator, where it is largest. For the Earth it gives
    // 39 m/s, which is the speed of the jet stream.
    return s.gasConstant * s.poleDrop * std::log(4.) / (s.spin * s.radius);
}

double eadyRate(const AirSetup &s, double latitude) {
    // rate = 0.31 (f / N) |du/dz|, and the thermal wind gives du/dz = (g / (f T)) |dT/dy|. The two
    // values of f cancel. N = 0.01 /s is the stability of air that is not saturated. For the Earth at
    // 45 degrees it gives 7.5e-6 /s: a storm doubles its size in about a day and a half.
    const double N = .01;
    const double dTdy = s.poleDrop * std::fabs(std::sin(2 * latitude)) / s.radius;
    return .31 * s.gravity * dTdy / (N * s.meanT);
}

// ---- The ground ----------------------------------------------------------------------------------

// The measured Earth. The file holds the mean height in metres for each half degree, thus a cell of
// the weather map covers several of its cells and takes their mean. The part that lies below the sea
// becomes the open water, and the part above it keeps its height.
Surface Surface::earth(int nx, int ny) {
    Surface g;
    EarthHeights h;
    if (!h.load(findPath("data"))) return g; // no file: the caller then uses a smooth planet
    g.nx = nx;
    g.ny = ny;
    g.sea.assign(size_t(nx) * ny, 0.f);
    g.height.assign(size_t(nx) * ny, 0.f);
    // Each cell of the map takes the mean of a block of the file, thus no coast is lost between them.
    const int bx = std::max(1, 720 / nx), by = std::max(1, 360 / ny);
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny);
        for (int i = 0; i < nx; ++i) {
            const double lon = lonOf(i, nx);
            double wet = 0, high = 0;
            int n = 0;
            for (int q = 0; q < by; ++q)
                for (int p = 0; p < bx; ++p) {
                    // A direction on the sphere for this part of the cell, which is what at() wants.
                    const double la = lat - (q - by * .5) * k::pi / ny / by;
                    const double lo = lon + (p - bx * .5) * 2 * k::pi / nx / bx;
                    const double z = h.at({std::cos(la) * std::cos(lo), std::cos(la) * std::sin(lo), std::sin(la)});
                    wet += z < 0 ? 1 : 0;
                    high += std::max(z, 0.);
                    ++n;
                }
            g.sea[size_t(j) * nx + i] = float(wet / n);
            g.height[size_t(j) * nx + i] = float(high / n);
        }
    }
    return g;
}

// A world that nobody measured. Smooth noise on three scales gives continents, and everything below
// the chosen level becomes sea. The coast is soft over one cell, thus the map holds no hard edge that
// the wind would trip over.
Surface Surface::invent(double seaPart, double relief, uint64_t seed, int nx, int ny) {
    Surface g;
    g.nx = nx;
    g.ny = ny;
    g.sea.assign(size_t(nx) * ny, 0.f);
    g.height.assign(size_t(nx) * ny, 0.f);
    Field land, work;
    land.make(nx, ny);
    work.make(nx, ny); // addNoise builds its noise here, thus it must be as large as the field
    addNoise(land, work, seed, 1.f, 7);        // continents
    addNoise(land, work, seed + 31, .45f, 4);  // islands and inland seas
    addNoise(land, work, seed + 57, .18f, 2);  // mountain ranges
    // The level at which the water stands: the value that leaves `seaPart` of the surface under it.
    std::vector<float> sorted(land.v);
    std::sort(sorted.begin(), sorted.end());
    const float level = sorted[std::clamp(size_t(seaPart * sorted.size()), size_t(0), sorted.size() - 1)];
    float peak = 1e-6f;
    for (float v : land.v) peak = std::max(peak, v - level);
    for (size_t n = 0; n < land.v.size(); ++n) {
        const float d = land.v[n] - level;
        g.sea[n] = std::clamp(.5f - d / (peak * .18f), 0.f, 1.f); // a soft coast
        g.height[n] = float(std::max(0., double(d) / peak) * relief);
    }
    return g;
}

// ---- Weather ------------------------------------------------------------------------------------

void Weather::reset(const AirSetup &s, int nx, int ny) {
    set = s;
    clock = 0;
    tick = 0;
    // The speed of the wind. A planet with a measured value (Jupiter, Saturn) brings it with it; for
    // all others the thermal wind gives the jet at the top, and the wind at the ground is about a
    // quarter of that.
    const double top = s.jetSpeed > 0 ? s.jetSpeed : thermalWind(s); // the fast wind at the top
    jet = std::clamp(s.jetSpeed > 0 ? top : top * .25, 2., 150.);     // the wind that moves the cloud
    // How many bands of wind fit on this planet. The scale of Rhines is the widest wave that a turning
    // fluid allows, thus the way from the equator to the pole divided by it gives the number of cells
    // in each half of the planet: 1 for Venus, 3 for the Earth, 4 for Saturn, 8 for Jupiter.
    const double L = rhinesScale(top, s.spin, s.radius);
    cells = std::clamp(int(std::ceil(k::pi * s.radius / (2 * L))), 1, 16);

    // The gravity wave of the layer and its height. A wave of 50 m/s is the first mode of the air of
    // the Earth, the one that carries the answer of the air to heating (Gill, 1980). The height is the
    // scale height of the gas, R T / g: 8.4 km for the air of the Earth and 27 km for Jupiter.
    wave = std::clamp(.18 * std::sqrt(s.gasConstant * s.meanT), 8., 400.);
    scaleH = std::clamp(s.gasConstant * s.meanT / std::max(s.gravity, .1), 1000., 60000.);
    helmDt = 0;

    solver.prepare(nx, ny, s.radius);
    vort.make(nx, ny);
    divg.make(nx, ny);
    psi.make(nx, ny);
    chi.make(nx, ny);
    geo.make(nx, ny);
    tAir.make(nx, ny);
    tGround.make(nx, ny);
    air.make(nx, ny);
    cloud.make(nx, ny);
    rain.make(nx, ny);
    u.make(nx, ny);
    w.make(nx, ny);
    rise.make(nx, ny);
    tmp.make(nx, ny);
    tmp2.make(nx, ny);
    tmp3.make(nx, ny);
    // The ground, put on the grid of the model. A giant planet has none: it is the same everywhere,
    // and its water comes from far below instead of from a sea.
    seaMap.make(nx, ny, set.banded ? 0.f : float(set.water));
    highMap.make(nx, ny, 0.f);
    if (set.ground && set.ground->ready() && !set.banded) {
        const Surface &g = *set.ground;
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                // The two maps may have different sizes, thus each cell takes the value at its middle.
                const int gi = std::clamp(int((i + .5) * g.nx / nx), 0, g.nx - 1);
                const int gj = std::clamp(int((j + .5) * g.ny / ny), 0, g.ny - 1);
                seaMap.v[size_t(j) * nx + i] = g.seaAt(gi, gj);
                highMap.v[size_t(j) * nx + i] = g.heightAt(gi, gj);
            }
        // The mountains are smoothed over one cell. A cell is 150 km wide, thus a single peak means
        // nothing to the wind; a range does, and smoothing keeps the range and drops the peak.
        for (int pass = 0; pass < 2; ++pass) {
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i)
                    tmp.v[size_t(j) * nx + i] =
                        (highMap.at(i, j) * 2 + highMap.at(i - 1, j) + highMap.at(i + 1, j) +
                         highMap.at(i, j - 1) + highMap.at(i, j + 1)) / 6;
            highMap.v.swap(tmp.v);
        }
    }
    rhs.assign(size_t(nx) * ny, 0);
    pixels.assign(size_t(nx) * ny, 0);
    cosLon.resize(nx);
    sinLon.resize(nx);
    for (int i = 0; i < nx; ++i) { // the height of the star needs these in every cell of every step
        cosLon[i] = float(std::cos(lonOf(i, nx)));
        sinLon[i] = float(std::sin(lonOf(i, nx)));
    }

    // The start state. The air holds half of the water that it can hold, and the cloud already shows
    // the pattern that the model keeps: much cloud where the air rises, a clear sky where it sinks.
    // Without this the planet would have no cloud at all in the first second.
    const double p0 = 1e5 * set.airDensity;
    const uint64_t seed = uint64_t(s.seed * 1000) + 7;
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny);
        const double T = set.meanT - set.poleDrop * std::sin(lat) * std::sin(lat);
        const double q0 = saturationMix(T, p0) * .5;
        // The air and the ground both start at the mean temperature of this latitude. The sun then
        // takes a few days to build the real pattern, and those days run below, before the first
        // picture.
        for (int i = 0; i < nx; ++i) {
            tAir.v[size_t(j) * nx + i] = float(T);
            tGround.v[size_t(j) * nx + i] = float(T);
        }
        // The air rises where the flow to the north changes its direction with a fall, that is at the
        // equator and at every second border between the cells of wind.
        const double rise = std::max(0., std::cos(2 * cells * lat));
        // How much of the sky each belt covers. The measured mean of the Earth is two thirds, with
        // most of it in the belt of rain at the equator and in the belts of storms near 55 degrees,
        // and least in the dry belts near 30 degrees, where the deserts of the Earth lie.
        const double belt = .08 + .66 * std::pow(rise, .45);
        for (int i = 0; i < nx; ++i) {
            const double lon = lonOf(i, nx);
            air.v[size_t(j) * nx + i] = float(q0);
            // A belt of cloud is never a ring. Waves run along it, as the fronts of the Earth do, and
            // they lean because the wind is faster at the top of the belt than at its foot.
            const double wave = .42 * std::sin(4 * lon + 3.1 * lat + s.seed) +
                                .30 * std::sin(7 * lon - 5.0 * lat + 2.1 * s.seed) +
                                .22 * std::sin(11 * lon + 8.0 * lat);
            const double cover = std::clamp(belt * (1 + wave) + .04 * wave, .004, .93);
            // The model keeps the water that gives this cover; see coverOf() below. Starting at the
            // state that the model itself holds means the first picture already looks like weather.
            cloud.v[size_t(j) * nx + i] = float(6e-5 * cover / (1 - cover));
        }
    }
    // Noise on two scales breaks the waves into single storms.
    addNoise(cloud, tmp, seed, 5e-5f, 4);
    addNoise(cloud, tmp, seed + 17, 3e-5f, 2);
    addNoise(vort, tmp, seed + 991, 6e-5f, 2);
    for (auto &c : cloud.v) c = std::max(c, 0.f);
    // Three days of weather before the first picture. A storm doubles in about a day, thus the waves
    // of the start are already swirls when the planet first appears. The cost is a quarter of a
    // second, once, and only for a planet that the camera comes near.
    for (int n = 0; n < 144; ++n) onestep(1800, 0, 0);
    clock = 0; // the clock counts the weather that the caller asked for, not this start
    makeImage();
}

void Weather::step(double seconds, double sunLon, double sunLat, int maxSteps) {
    if (!ready() || seconds <= 0) return;
    // One step is half an hour. A longer step loses the small storms; a shorter one costs time without
    // a visible gain. A very fast clock does not get all of its steps, thus the weather then runs
    // slower than the date. Nobody can see that, because at such a speed the planet is a point.
    const double want = std::min(seconds, maxSteps * 1800.);
    const int steps = std::max(1, int(std::ceil(want / 1800.)));
    const double dt = want / steps;
    for (int n = 0; n < steps; ++n) onestep(dt, sunLon, sunLat);
    makeImage();
}

void Weather::onestep(double dt, double sunLon, double sunLat) {
    const int nx = vort.nx, ny = vort.ny;
    const double a = set.radius, dphi = k::pi / ny, dlam = 2 * k::pi / nx;
    const double p0 = 1e5 * set.airDensity;
    const double c2 = wave * wave; // the square of the speed of a gravity wave in the layer

    // 0. The half-implicit step of the next part needs a solver built for this length of step. The
    //    step hardly ever changes, thus this costs nothing in practice.
    if (std::fabs(dt - helmDt) > helmDt * .01) {
        helmDt = dt;
        helmer.prepare(nx, ny, a, 1 / (dt * dt * c2));
    }

    // 1. Take the mean of each circle of latitude out of the spin. The mean wind of the planet is the
    //    pattern of bands below, which comes from measurements and from the thermal wind; the model
    //    adds the storms on top of it. Without this step the two would count the same wind twice, and
    //    the mean wind would grow without a limit. The rule also keeps the total spin of the sphere at
    //    zero, as it must be, because a sphere has no edge where spin can enter or leave.
    for (int j = 0; j < ny; ++j) {
        double row = 0;
        for (int i = 0; i < nx; ++i) row += vort.v[size_t(j) * nx + i];
        const float mean = float(row / nx);
        for (int i = 0; i < nx; ++i) vort.v[size_t(j) * nx + i] -= mean;
    }

    // 2. The two parts of the wind. A flow on a sphere is always the sum of a part that only turns and
    //    a part that only spreads out (Helmholtz). The stream function psi carries the first and the
    //    velocity potential chi the second, and each comes from one equation of Poisson. The second
    //    part is the new one: it is the flow into a low and out of a high, which is what heat makes.
    solver.solve(vort.v, psi.v);
    solver.solve(divg.v, chi.v);
    const double lowF = 2 * set.spin * std::sin(dphi); // the Coriolis number of the row at the pole
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny), c = std::cos(lat);
        // The bands of wind. Air that flows to the equator turns west and air that flows to the pole
        // turns east (Coriolis), thus one sine gives both parts of the pattern. With three cells this
        // is the trade wind, the west wind and the polar east wind of the Earth.
        const double band = std::sin(2 * cells * lat);
        const double uBar = -jet * std::sin(2 * cells * std::fabs(lat));
        const double vBar = -jet * .18 * band;
        for (int i = 0; i < nx; ++i) {
            const size_t at = size_t(j) * nx + i;
            // u = -d(psi)/dy + d(chi)/dx and v = d(psi)/dx + d(chi)/dy. Row j - 1 lies to the north.
            const double ue = -(psi.at(i, j - 1) - psi.at(i, j + 1)) / (2 * a * dphi) +
                              (chi.at(i + 1, j) - chi.at(i - 1, j)) / (2 * a * c * dlam);
            double vn = (psi.at(i + 1, j) - psi.at(i - 1, j)) / (2 * a * c * dlam) +
                        (chi.at(i, j - 1) - chi.at(i, j + 1)) / (2 * a * dphi);
            // Near the pole the cells are very narrow, and 1 / cos makes the wind to the north large.
            // The limit here is the same step that every model takes at the poles.
            vn = std::clamp(vn, -3 * jet - 20., 3 * jet + 20.);
            u.v[at] = float(ue + uBar);
            w.v[at] = float(vn + vBar);
            // The bands alone, kept for part 7. They are the mean state of the planet and stand still;
            // only the storms on top of them may change the spreading of the air. Without this split
            // the steady trade wind would feed a spreading that never stops, and the whole planet would
            // sink at once, which no closed sphere can do.
            tmp2.v[at] = float(uBar);
        }
    }

    // 3. How fast the air rises. Three things lift it, and they are the three that make cloud:
    //      - air that flows together has nowhere to go but up. In a layer of the height H, the speed
    //        upwards at the top is -H times the divergence. This is the flow into a thermal low.
    //      - a storm pulls the air of the lowest layer inwards and lifts it in the middle (Ekman).
    //      - a mountain stands in the way, and the wind must climb it: V . grad(height).
    const double gh = set.banded ? 0 : .12; // how much of a mountain the layer of air feels, see below
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny), c = std::max(std::cos(lat), 1e-3);
        const double f = 2 * set.spin * std::sin(lat);
        const double layer = std::sqrt(2 * 10. / std::max(std::fabs(f), lowF));
        const double pump = set.banded ? 0 : (f > 0 ? 1 : -1) * layer / 2;
        for (int i = 0; i < nx; ++i) {
            const size_t at = size_t(j) * nx + i;
            double up = -scaleH * divg.v[at] + pump * vort.v[at];
            if (!set.banded) {
                const double dhdx = (highMap.at(i + 1, j) - highMap.at(i - 1, j)) / (2 * a * c * dlam);
                const double dhdy = (highMap.at(i, j - 1) - highMap.at(i, j + 1)) / (2 * a * dphi);
                up += u.v[at] * dhdx + w.v[at] * dhdy;
            }
            // Large scale air rises by centimetres in a second. Half a metre is far above anything the
            // model should reach; only a wind that climbs a steep mountain comes near it.
            rise.v[at] = float(std::clamp(up, -.5, .5));
            // The geopotential that the wind really feels: the air of the layer plus the part of the
            // mountain that stands inside it. Only the lowest tenth of the air is truly blocked, thus
            // the factor: a model that used the whole height would send the wind around the Alps and
            // never over them.
            tmp3.v[at] = float(geo.v[at] + gh * set.gravity * highMap.v[at]);
        }
    }

    // A cell of this map is 150 km wide. Real air does not rise in one such cell and sink in the next:
    // a rising column is hundreds of kilometres across. One pass of averaging takes out the step
    // between neighbours and leaves the pattern, and without it the cloud comes out speckled.
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i)
            tmp.v[size_t(j) * nx + i] = (rise.at(i, j) * 4 + rise.at(i - 1, j) + rise.at(i + 1, j) +
                                         rise.at(i, j - 1) + rise.at(i, j + 1)) / 8;
    rise.v.swap(tmp.v);

    // 4. Move everything with the wind. Each cell looks back along the wind and takes what was there.
    //    This step is stable for any length of time step, which is the reason why the model can take
    //    half an hour at once.
    for (auto &m : moved) m.resize(vort.v.size());
    float *keepV = moved[0].data(), *keepD = moved[1].data(), *keepG = moved[2].data();
    float *keepT = moved[3].data(), *keepQ = moved[4].data(), *keepC = moved[5].data();
    parallelFor(ny, [&](int from, int to) {
        for (int j = from; j < to; ++j) {
            const double c = std::max(std::cos(latOf(j, ny)), 1e-3);
            for (int i = 0; i < nx; ++i) {
                const size_t at = size_t(j) * nx + i;
                const float di = float(std::clamp(-u.v[at] * dt / (a * c * dlam), -nx * .25, nx * .25));
                const float dj = float(std::clamp(w.v[at] * dt / (a * dphi), -ny * .25, ny * .25));
                const float x = i + di, y = j + dj;
                keepV[at] = vort.sample(x, y);
                keepD[at] = divg.sample(x, y);
                keepG[at] = geo.sample(x, y);
                keepT[at] = tAir.sample(x, y);
                keepQ[at] = air.sample(x, y);
                keepC[at] = cloud.sample(x, y);
            }
        }
    }, 8);
    vort.v.swap(moved[0]);
    divg.v.swap(moved[1]);
    geo.v.swap(moved[2]);
    tAir.v.swap(moved[3]);
    air.v.swap(moved[4]);
    cloud.v.swap(moved[5]);

    // 5. Heat and water. Everything in this loop happens inside one cell. The values that are the same
    //    in every cell stand here, outside the loop: the exponential function is slow.
    const double sunSin = std::sin(sunLat), sunCos = std::cos(sunLat);
    const double cosSun = std::cos(sunLon), sinSun = std::sin(sunLon);
    const double rainKeep = std::exp(-1e-3 * dt);                        // part of the rain that stays
    // How fast the ground follows the sun. Dry ground holds almost no heat and is hot three hours
    // after noon; the sea mixes its heat through fifty metres of water and hardly changes at all.
    // This difference, and nothing else, is what makes a monsoon.
    const double landLag = 1 - std::exp(-dt / (.18 * k::day));
    const double seaLag = 1 - std::exp(-dt / (25. * k::day));
    const double toAir = 1 - std::exp(-dt / (1.1 * k::day));   // ground warms the air above it
    const double coolOff = 1 - std::exp(-dt / (16. * k::day)); // the air loses heat to space
    const double swing = set.banded ? 0 : 16;                  // the swing of a dry ground, K
    const double rainFade = std::exp(-dt / (6 * 3600.));       // the memory of the rain map
    const double geoKeep = std::exp(-dt / (4 * k::day));       // the layer loses its heat to space
    const double drops = 1 - std::exp(-dt / 1800.);            // water above the limit becomes drops
    parallelFor(ny, [&](int from, int to) {
        for (int j = from; j < to; ++j) {
            const double lat = latOf(j, ny), sinLat = std::sin(lat), cosLat = std::cos(lat);
            const double f = 2 * set.spin * sinLat, beta = 2 * set.spin * cosLat / a;
            const double zmax = std::max(1.2 * std::fabs(f), 2e-5);
            const double tBase = set.meanT - set.poleDrop * sinLat * sinLat;
            const double layer = std::sqrt(2 * 10. / std::max(std::fabs(f), lowF));
            const double drag = set.banded ? dt / (10 * k::day) : std::fabs(f) * layer / (2 * 8000.) * dt;
            for (int i = 0; i < nx; ++i) {
                const size_t at = size_t(j) * nx + i;
                const double div = divg.v[at], up = rise.v[at];
                const double sea = seaMap.v[at];
                double q = air.v[at], cw = cloud.v[at], z = vort.v[at], ta = tAir.v[at];

                // 5a. The ground. The sun stands at the height `zen` above this cell; its own table of
                //     sines and cosines gives that without a call to cos in the loop. The ground then
                //     walks towards the temperature that this light would hold, fast on land and very
                //     slowly on water. The height of the land cools it by 6.5 K for each kilometre.
                const double zen = sinLat * sunSin + cosLat * sunCos * (cosLon[i] * cosSun + sinLon[i] * sinSun);
                const double want = tBase + swing * (std::max(zen, 0.) - .3) - .0065 * highMap.v[at];
                double tg = tGround.v[at];
                tg += (want - tg) * (sea * seaLag + (1 - sea) * landLag);
                tGround.v[at] = float(tg);

                // 5b. Water leaves a sea or wet ground. The flux is rho C |V| (qs - q) for each square
                //     metre; divided by the mass of the column of air it becomes a rate for q. Dry land
                //     gives a seventh of what open water gives, and ice gives almost nothing: that is
                //     the reason why the poles of the Earth are a desert.
                if (!set.banded) {
                    const double speed = std::sqrt(double(u.v[at]) * u.v[at] + double(w.v[at]) * w.v[at]) + 2;
                    const double open = std::clamp((tg - 258.) / 15., .06, 1.); // not frozen
                    // Open water always gives water. Ground gives only what the rain left in it, thus
                    // dry ground stays dry and wet ground stays wet. This is a loop that feeds itself
                    // (Charney, 1975): it is the reason why a desert, once it is there, keeps itself,
                    // and why a forest keeps its own rain. It also makes the sea far cloudier than the
                    // land beside it, because the sea cannot run dry.
                    const double soil = std::clamp(rain.v[at] / 5., .015, .4);
                    const double wet = (sea + (1 - sea) * soil) * open;
                    q += 1.2e-3 * speed * (saturationMix(tg, p0) - q) * wet / 2000. * dt;
                }

                // 5c. Cloud. Air that rises cools, and cool air holds less water: the difference stays
                //     behind as drops. The rise comes from part 3, thus cloud now forms in three
                //     places, and they are the three places where the Earth is cloudy: where the air
                //     flows into a low, inside a storm, and on the side of a mountain that faces the
                //     wind. Air that sinks becomes warmer and its cloud goes away again, which is the
                //     reason why every desert lies under sinking air.
                double cond;
                if (set.banded) {
                    // A giant planet has no ground and no sea, but its gas carries ammonia and water up
                    // from far below, thus the supply never ends: cloud forms wherever the gas rises.
                    // 2e-4 kg/kg is the amount of ammonia that Galileo measured in the air of Jupiter.
                    cond = std::max(0., up) * 2e-4 / 2500. * dt;
                } else {
                    // Cloud forms where air rises, but only if that air is wet enough to reach its own
                    // cloud base. Two numbers decide it.
                    //
                    // The first is how much water the air carries as a part of all it could carry: the
                    // relative humidity. Below 55 % the air would have to climb kilometres before a
                    // single drop appeared, thus nothing forms; above 90 % the base is a few hundred
                    // metres up and every lift makes cloud. This is why a desert under the same rising
                    // air stays clear while the sea beside it is white: the desert air is too dry to
                    // reach its base. (Sundqvist, 1978, uses the same gate.)
                    //
                    // The second is the rise itself. Air that rises by w carries water through the
                    // cloud base at the rate w times q divided by the height of the wet layer. Nothing
                    // in these lines knows about the turn of the planet: rise and humidity decide all
                    // of it, and the rise came from heat.
                    const double qsat = saturationMix(ta, p0);
                    const double gate = std::clamp((q / std::max(qsat, 1e-9) - .55) / .35, 0., 1.);
                    cond = std::max(0., up) * q / 2500. * dt * gate;
                    // Air can never hold more than its limit. This line is almost never needed, but
                    // without it one warm cell could keep water that physics does not allow.
                    cond = std::min(q, cond + std::max(0., q - qsat) * drops);
                    q -= cond;
                    // Air that sinks brings dry air from high above down with it. The air one layer up
                    // holds about 40 % of what this layer holds, thus the speed downwards divided by
                    // the height of the wet layer gives the rate. This is the reason why the air over a
                    // desert stays dry although the sea is not far away.
                    q -= q * std::min(.3, .6 * std::max(0., -up) / 2500. * dt);
                }
                cw += cond;
                // Rain: drops that are large enough fall out (Kessler, 1969). The exact answer of that
                // equation keeps the step stable, also with a step of half an hour.
                double fell = 0;
                if (cw > 1.5e-4) {
                    const double after = 1.5e-4 + (cw - 1.5e-4) * rainKeep;
                    fell = cw - after;
                    cw = after;
                }
                // Cloud goes away again when the air that holds it sinks and becomes warmer. Drops
                // that are not fed mix with the dry air around them and are gone in about six hours,
                // and a cloud in air that sinks at a centimetre a second goes in four. This short life
                // is what keeps the weather sharp: a cloud stands where the air rises now, and clears
                // where it stops, instead of spreading into an even haze over the whole planet.
                const double back = cw * (1 - std::exp(-(std::max(0., -up) / 2000. + 1 / 21600.) * dt));
                cw -= back;
                if (!set.banded) q += back;
                // The rain map keeps a few hours of memory, thus a shower that passes still counts.
                // The water that falls is a depth: kg/kg times the mass of a column, in mm a day.
                rain.v[at] = float(rain.v[at] * rainFade + fell * 10000. * 86400. / dt * (1 - rainFade));

                // 5d. The heat of the air: the ground warms it from below, the latent heat of every
                //     drop warms it again, the rising cools it, and the whole planet loses heat to
                //     space. 2490 K for each kg/kg is the latent heat of water divided by the heat
                //     that a kilogram of air needs for one kelvin.
                const double fromGround = (tg - ta) * toAir;
                const double latent = 2490 * cond;
                const double lost = (ta - (tBase - 2)) * coolOff;
                ta += fromGround + latent - lost - up * 4e-3 * dt;
                tAir.v[at] = float(std::clamp(ta, 2., 2000.));

                // 5e. Warm air expands and its surface pressure falls.
                //
                // The layer also loses this heat to space again, in about four days, and that is what
                // holds the pattern still: without it the heating of every day would pile up and the
                // model would drift away. This single line is what Paul's
                //     description asks for and what the old model did not have: the heat of the air,
                //     not the turn of the planet, makes the low. The number is the heating of the
                //     column as a part of its temperature, carried into the geopotential (Gill, 1980).
                geo.v[at] = float(geo.v[at] * geoKeep - c2 * (fromGround + latent - lost) / set.meanT);

                // 5f. The spin of the air:
                //   - a wind to the north carries the spin of the planet with it (the beta term). This
                //     is the reason why storms travel and why they make long waves.
                //   - air that comes together is pressed up and turns faster, as a skater who pulls the
                //     arms in. This term now feels the real flow into the thermal low, thus a shower
                //     becomes a storm by itself.
                //   - friction at the ground takes the spin away again.
                z -= w.v[at] * beta * dt;
                z -= (z + f) * div * dt;
                z -= z * drag;
                vort.v[at] = float(std::clamp(z, -4 * zmax, 4 * zmax));
                air.v[at] = float(std::max(q, 0.));
                cloud.v[at] = float(std::clamp(cw, 0., 5e-3));
            }
        }
    }, 8);

    // 6. The storms. A storm grows where warm air and cold air lie side by side: the air between them
    //    leans over and falls, and the fall feeds the wind (Eady, 1949). The rate uses the difference
    //    of temperature that this cell really holds, thus storms now grow on the fronts of the model
    //    and not everywhere in a belt. A giant planet has no such fronts; there the jets themselves
    //    are unstable (Rayleigh and Kuo), and that gives its many vortices.
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny), c = std::max(std::cos(lat), 1e-3);
        const double f = 2 * set.spin * std::sin(lat), beta = 2 * set.spin * std::cos(lat) / a;
        const double zmax = std::max(1.2 * std::fabs(f), 2e-5);
        double base = eadyRate(set, lat);
        double scale = 0;
        if (set.banded) {
            const double bend = jet * 4 * cells * cells / (a * a) * std::fabs(std::sin(2 * cells * lat));
            base = bend > beta ? .08 * jet * 2 * cells / a : 0;
            scale = 1;
        } else {
            // The mean fall of temperature over this circle of latitude, K for each metre. The model
            // measures it instead of assuming it, thus a front counts for more than quiet air.
            scale = set.poleDrop / (k::pi * a / 2) + 1e-12;
        }
        for (int i = 0; i < nx; ++i) {
            const size_t at = size_t(j) * nx + i;
            double grow = base;
            if (!set.banded) {
                const double gx = (tAir.at(i + 1, j) - tAir.at(i - 1, j)) / (2 * a * c * dlam);
                const double gy = (tAir.at(i, j - 1) - tAir.at(i, j + 1)) / (2 * a * dphi);
                grow = base * std::clamp(std::sqrt(gx * gx + gy * gy) / scale, 0., 3.);
            }
            double z = vort.v[at];
            const double head = std::max(0., 1 - std::fabs(z) / zmax);
            const double kick = zmax * grow * head * dt;
            z += z * grow * head * dt;
            // A small push, only to start a storm. The model needs some unevenness to grow upon;
            // heat supplies most of it now, thus the push can stay small and leave no speckle.
            z += (double(hash64(tick * 7919 + at) >> 11) * 0x1.0p-53 - .5) * kick;
            vort.v[at] = float(std::clamp(z, -4 * zmax, 4 * zmax));
        }
    }

    // 7. The divergence, half implicit. Its own equation holds three forces: the turn of the planet
    //    bends the flow (f times the spin), the planet's own spin changes to the north (beta times the
    //    wind), and the air runs downhill in the geopotential. The last of these is the force that
    //    heat makes, and it is far the strongest one in the tropics.
    //
    //    A gravity wave in this layer travels at 50 m/s and would cross a cell in eight minutes, thus
    //    an open step of half an hour would blow up. Writing the geopotential at the end of the step
    //    instead of at its start turns the pair into one equation of Helmholtz, which the solver of
    //    part 2 handles with the same cost. The model is then stable at any step.
    laplaceSphere(tmp3, psi, a); // psi = laplace(geopotential + mountain); psi is free again here
    const double eps = 1 - std::exp(-dt / (1.2 * k::day)); // friction on the spreading flow
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny);
        const double f = 2 * set.spin * std::sin(lat), beta = 2 * set.spin * std::cos(lat) / a;
        for (int i = 0; i < nx; ++i) {
            const size_t at = size_t(j) * nx + i;
            const double eddy = u.v[at] - tmp2.v[at]; // the wind without the mean bands
            const double star = divg.v[at] + dt * (f * vort.v[at] - beta * eddy) - divg.v[at] * eps;
            rhs[at] = float((dt * psi.v[at] - star) / (dt * dt * c2));
        }
    }
    helmer.solve(rhs, tmp.v);
    // Air that leaves one place must arrive in another: over a whole sphere the spreading must add up
    // to nothing. The solver comes close, and this line makes it exact. Without it a small error would
    // grow each step until the whole planet rose, or sank, together.
    double net = 0, area = 0;
    for (int j = 0; j < ny; ++j) {
        const double c = std::cos(latOf(j, ny));
        for (int i = 0; i < nx; ++i) {
            net += tmp.v[size_t(j) * nx + i] * c;
            area += c;
        }
    }
    net /= area;
    for (auto &d : tmp.v) d -= float(net);
    for (size_t at = 0; at < divg.v.size(); ++at) {
        // Large scale air spreads out at about a millionth of a second. The limit is five times that,
        // thus it never binds in a storm but still stops a single cell from running away.
        const double d = std::clamp(double(tmp.v[at]), -5e-6, 5e-6);
        divg.v[at] = float(d);
        geo.v[at] = float(std::clamp(double(geo.v[at]) - dt * c2 * d, -4e4, 4e4));
    }

    // The geopotential of the whole layer says nothing: only its differences push the air. Taking the
    // mean out each step keeps the numbers small and stops any slow drift of the whole field.
    double mean = 0;
    for (float g : geo.v) mean += g;
    mean /= geo.v.size();
    for (auto &g : geo.v) g -= float(mean);

    // 8. The filter. The spin needs it most, because the term that makes storms grow works at every
    //    size, and without the filter the smallest waves would win.
    hyperFilter(vort, tmp, tmp2, .01f);
    hyperFilter(divg, tmp, tmp2, .02f);
    hyperFilter(geo, tmp, tmp2, .01f);
    hyperFilter(tAir, tmp, tmp2, .01f);
    hyperFilter(cloud, tmp, tmp2, .006f);
    for (auto &c : cloud.v) c = std::max(c, 0.f);
    ++tick;
    clock += dt;
}

// The part of a cell that cloud hides. A cell of this map is 150 km wide and the cloud inside it is
// never flat, thus the part grows fast while the cloud is thin and then slowly. The number 5e-5 kg/kg
// is chosen so that the model gives a mean near the measured mean of the Earth, about 0.6.
// How much of the ground the water in a cell hides, 0 to 1. Light that goes through cloud falls away
// by a constant part for each metre it travels (Beer and Lambert), thus the cover is one less the
// exponential of the water. Sixty grams of water in each square metre of the column hide the ground
// almost completely, and that is 2.5e-5 kg in each kg of air over a layer of two kilometres.
//
// The curve matters for the picture: a straight ratio leaves every cell half white and the planet
// looks hazy all over, while this law gives white cloud where the water is and clear sky where it is
// not, as a photograph from space does.
static double coverOf(float water) { return 1 - std::exp(-water / 2.5e-5f); }

void Weather::makeImage() {
    const int nx = cloud.nx, ny = cloud.ny;
    for (int j = 0; j < ny; ++j) {
        if (set.banded) {
            // A giant planet keeps its bands from its map, thus the model adds only what moves: the
            // vortices and the swirls. Take the mean of the row away and send the rest.
            double mean = 0;
            for (int i = 0; i < nx; ++i) mean += coverOf(cloud.v[size_t(j) * nx + i]);
            mean /= nx;
            for (int i = 0; i < nx; ++i) {
                const double e = std::clamp(coverOf(cloud.v[size_t(j) * nx + i]) - mean, -1., 1.);
                pixels[size_t(j) * nx + i] = uint8_t(std::lround(127.5 + 127.5 * e));
            }
        } else {
            // The shader reads the cloud map of the Earth with smoothstep(0.06, 0.78). The same two
            // numbers here let the simulation use that code without any change.
            for (int i = 0; i < nx; ++i)
                pixels[size_t(j) * nx + i] =
                    uint8_t(std::lround(255 * (.06 + .72 * coverOf(cloud.v[size_t(j) * nx + i]))));
        }
    }
}

double Weather::meanCloud() const {
    if (!ready()) return 0;
    double sum = 0, area = 0;
    for (int j = 0; j < cloud.ny; ++j) {
        const double c = std::cos(latOf(j, cloud.ny));
        for (int i = 0; i < cloud.nx; ++i) sum += c * coverOf(cloud.v[size_t(j) * cloud.nx + i]);
        area += c * cloud.nx;
    }
    return sum / area;
}

double Weather::meanWater() const {
    if (!ready()) return 0;
    double sum = 0, area = 0;
    for (int j = 0; j < air.ny; ++j) {
        const double c = std::cos(latOf(j, air.ny));
        for (int i = 0; i < air.nx; ++i) sum += c * air.v[size_t(j) * air.nx + i];
        area += c * air.nx;
    }
    return sum / area;
}

// The mean rain of the whole planet, in mm a day. The Earth gets about 2.7 mm a day.
double Weather::meanRain() const {
    double sum = 0, area = 0;
    for (int j = 0; j < rain.ny; ++j) {
        const double c = std::cos(latOf(j, rain.ny));
        for (int i = 0; i < rain.nx; ++i) {
            sum += rain.v[size_t(j) * rain.nx + i] * c;
            area += c;
        }
    }
    return area > 0 ? sum / area : 0;
}

// The mean cloud over open water, or over land, inside a belt of latitude. The belt keeps the two
// numbers comparable: a pole and an equator differ for reasons that have nothing to do with the sea.
double Weather::cloudOver(bool overSea, double latFrom, double latTo) const {
    double sum = 0, weight = 0;
    for (int j = 0; j < cloud.ny; ++j) {
        const double lat = std::fabs(latOf(j, cloud.ny)) * 180 / k::pi;
        if (lat < latFrom || lat > latTo) continue;
        const double c = std::cos(latOf(j, cloud.ny));
        for (int i = 0; i < cloud.nx; ++i) {
            const size_t at = size_t(j) * cloud.nx + i;
            const float sea = seaMap.v[at];
            if (overSea ? sea < .8f : sea > .2f) continue;
            sum += coverOf(cloud.v[at]) * c;
            weight += c;
        }
    }
    return weight > 0 ? sum / weight : 0;
}

// The mean cloud between two latitudes, weighted by the area that each cell covers.
double Weather::cloudBetween(double latFrom, double latTo) const {
    double sum = 0, weight = 0;
    for (int j = 0; j < cloud.ny; ++j) {
        const double lat = latOf(j, cloud.ny);
        if (std::fabs(lat) * 180 / k::pi < latFrom || std::fabs(lat) * 180 / k::pi > latTo) continue;
        const double c = std::cos(lat);
        for (int i = 0; i < cloud.nx; ++i) {
            sum += coverOf(cloud.v[size_t(j) * cloud.nx + i]) * c;
            weight += c;
        }
    }
    return weight > 0 ? sum / weight : 0;
}

// The mean rain between two latitudes, weighted by the area that each cell covers.
double Weather::rainBetween(double latFrom, double latTo) const {
    double sum = 0, weight = 0;
    for (int j = 0; j < rain.ny; ++j) {
        const double lat = latOf(j, rain.ny), deg = std::fabs(lat) * 180 / k::pi;
        if (deg < latFrom || deg > latTo) continue;
        const double c = std::cos(lat);
        for (int i = 0; i < rain.nx; ++i) {
            sum += rain.v[size_t(j) * rain.nx + i] * c;
            weight += c;
        }
    }
    return weight > 0 ? sum / weight : 0;
}

// The mean cloud of the tenth of the planet that rises fastest, or of the tenth that sinks fastest.
// If heat drives the weather, the air that rises is the air that carries the cloud.
double Weather::cloudWhere(bool rising) const {
    const size_t n = cloud.v.size();
    if (!n) return 0;
    // The speed that only a tenth of the planet passes, found by sorting a copy of the map.
    std::vector<float> sorted(rise.v);
    std::sort(sorted.begin(), sorted.end());
    const float edge = sorted[rising ? n - n / 10 : n / 10];
    double sum = 0;
    int count = 0;
    for (size_t at = 0; at < n; ++at)
        if (rising ? rise.v[at] >= edge : rise.v[at] <= edge) {
            sum += coverOf(cloud.v[at]);
            ++count;
        }
    return count ? sum / count : 0;
}

// The rain on the slopes that the wind climbs, or on those it runs down, in mm a day. Only slopes
// that are steep enough to matter count: a slope of one metre in a kilometre lifts nothing.
double Weather::rainSlope(bool climbing) const {
    const int nx = rain.nx, ny = rain.ny;
    const double dphi = k::pi / ny, dlam = 2 * k::pi / nx, a = set.radius;
    double sum = 0;
    int n = 0;
    for (int j = 1; j < ny - 1; ++j) {
        const double c = std::max(std::cos(latOf(j, ny)), 1e-3);
        for (int i = 0; i < nx; ++i) {
            const size_t at = size_t(j) * nx + i;
            const double dhdx = (highMap.at(i + 1, j) - highMap.at(i - 1, j)) / (2 * a * c * dlam);
            const double dhdy = (highMap.at(i, j - 1) - highMap.at(i, j + 1)) / (2 * a * dphi);
            if (std::sqrt(dhdx * dhdx + dhdy * dhdy) < 2e-3) continue; // 2 m in each km
            const double climb = u.v[at] * dhdx + w.v[at] * dhdy;
            if (climbing ? climb <= .01 : climb >= -.01) continue;
            sum += rain.v[at];
            ++n;
        }
    }
    return n ? sum / n : 0;
}

// The difference between the warmest and the coldest ground of this kind, K. Land swings by tens of
// kelvin between day and night and a sea by less than one, because water holds so much more heat.
double Weather::groundSwing(bool overSea) const {
    double lo = 1e9, hi = -1e9;
    for (int j = 0; j < tGround.ny; ++j) {
        // Only the tropics: at the pole the night lasts for months and tells nothing about the ground.
        if (std::fabs(latOf(j, tGround.ny)) > .45) continue;
        for (int i = 0; i < tGround.nx; ++i) {
            const size_t at = size_t(j) * tGround.nx + i;
            if (overSea ? seaMap.v[at] < .8f : seaMap.v[at] > .2f) continue;
            lo = std::min(lo, double(tGround.v[at]));
            hi = std::max(hi, double(tGround.v[at]));
        }
    }
    return hi > lo ? hi - lo : 0;
}

// How much faster the air over warm ground rises than the air over cold ground. Only the tropics
// count: at a pole the ground is cold for months and says nothing about today's weather.
double Weather::warmRise() const {
    const int nx = tGround.nx, ny = tGround.ny;
    std::vector<float> warm;
    for (int j = 0; j < ny; ++j) {
        if (std::fabs(latOf(j, ny)) > .7) continue;
        for (int i = 0; i < nx; ++i) warm.push_back(tGround.v[size_t(j) * nx + i]);
    }
    if (warm.size() < 20) return 0;
    std::vector<float> sorted(warm);
    std::sort(sorted.begin(), sorted.end());
    const float cold = sorted[sorted.size() / 10], hot = sorted[sorted.size() - sorted.size() / 10];
    double up = 0, down = 0;
    int nUp = 0, nDown = 0;
    for (int j = 0; j < ny; ++j) {
        if (std::fabs(latOf(j, ny)) > .7) continue;
        for (int i = 0; i < nx; ++i) {
            const size_t at = size_t(j) * nx + i;
            if (tGround.v[at] >= hot) { up += rise.v[at]; ++nUp; }
            if (tGround.v[at] <= cold) { down += rise.v[at]; ++nDown; }
        }
    }
    return (nUp ? up / nUp : 0) - (nDown ? down / nDown : 0);
}

double Weather::windAt(double lat) const {
    if (!ready()) return 0;
    const int j = std::clamp(int((k::pi / 2 - lat) / (k::pi / u.ny)), 0, u.ny - 1);
    double sum = 0;
    for (int i = 0; i < u.nx; ++i) sum += u.v[size_t(j) * u.nx + i];
    return sum / u.nx;
}

// ---- The surface of a star ---------------------------------------------------------------------

void StarSurface::reset(const StarSetup &s, int nx, int ny) {
    set = s;
    clock = 0;
    nextSpot = 0;
    rng.s = uint64_t(s.seed * 1000) + 101;
    heat.make(nx, ny);
    dark.make(nx, ny);
    tmp.make(nx, ny);
    tmp2.make(nx, ny);
    pixels.assign(size_t(nx) * ny * 2, 128);
    spots.clear();
    // The pattern needs an uneven start, or the surface stays flat for ever. Two passes of averaging
    // bring the noise near the size of a cell, thus the pattern is ready after a few hundred steps.
    addNoise(heat, tmp, uint64_t(s.seed * 1000) + 55, 1.2f, 2);
    for (int n = 0; n < 220; ++n) onestep(.03);
    // A few groups of spots that are already part way through their life. Without them the star would
    // need minutes of watching before the first spot appears.
    if (set.temperature < 7500)
        for (int n = 0; n < 4; ++n) newSpot(rng.range(.05, .7)); // let the cells form before the first picture
    makeImage();
}

void StarSurface::step(double seconds, int maxSteps) {
    if (!ready() || seconds <= 0) return;
    // A cell of the Sun lives about 15 minutes, and the pattern needs about 12 steps of the equation
    // for each of those minutes. Thus one step is 75 seconds of star time. A fast clock gets the same
    // limit as the weather: the star then boils slower than the date, which nobody can see.
    const double want = std::min(seconds, maxSteps * 75.);
    const int steps = std::max(1, int(std::ceil(want / 75.)));
    const double dt = want / steps / 75. * .03; // 0.03 is the largest step that stays stable
    for (int n = 0; n < steps; ++n) onestep(dt);
    clock += want;
    makeImage();
}

// Makes one group of spots. `part` is how much of its life has already passed, thus a star that the
// camera reaches can show spots at once instead of an empty surface.
void StarSurface::newSpot(double part) {
    Spot s;
    s.lon = rng.range(-k::pi, k::pi);
    s.lat = (rng.uniform() < .5 ? 1 : -1) * rng.range(.08, .45); // 5 to 26 degrees
    s.peak = rng.range(.03, .10);                                // radius in radians
    s.life = rng.range(2, 22) * k::day;
    s.age = part * s.life;
    s.size = 0;
    spots.push_back(s);
}

double StarSurface::turnAt(double lat) const {
    // A star does not turn as one body. The equator of the Sun needs 25 days and the poles need 34.
    // The measured law is A + B sin^2 + C sin^4 degrees each day (Snodgrass and Ulrich, 1990).
    const double s2 = std::sin(lat) * std::sin(lat);
    const double rel = (14.713 - 2.396 * s2 - 1.787 * s2 * s2) / 14.713;
    return 2 * k::pi / (std::max(set.spinDays, .01) * k::day) * rel;
}

void StarSurface::onestep(double dt) {
    const int nx = heat.nx, ny = heat.ny;

    // 1. The pattern of the cells. This is the equation of Swift and Hohenberg (1977), which comes out
    //    of the equations of a fluid that is heated from below (Rayleigh and Benard) and keeps only
    //    what the pattern needs:
    //        du/dt = r u - (1 + laplace)^2 u + g u^2 - u^3
    //    The first term lets a hot place grow. The second one selects one width for the cells: wider
    //    and narrower patterns both lose. The last one stops the growth. Cells that come out of this
    //    equation grow, press on each other, join and fall apart again, exactly as the gas on the
    //    surface of a star does. A dark spot holds the plasma still, thus r falls below zero under the
    //    spot and the cells there die.
    //    The term with u^2 is the one that makes the pattern six-sided instead of a set of stripes. It
    //    stands for the difference between up and down: in a star the gas that rises is hot and wide
    //    and the gas that sinks is cool and narrow, thus a granule is a bright island in a dark net.
    laplaceCells(heat, tmp);  // laplace(u)
    laplaceCells(tmp, tmp2);  // laplace(laplace(u))
    for (size_t n = 0; n < heat.v.size(); ++n) {
        const double quiet = std::min(std::max(dark.v[n], 0.f), 1.f);
        const double r = .45 - 1.6 * quiet;
        const double u = heat.v[n];
        const double du = r * u - (u + 2 * tmp.v[n] + tmp2.v[n]) + .9 * u * u - u * u * u;
        heat.v[n] = float(std::clamp(u + du * dt, -3., 3.));
    }

    // 2. The turn of the star pulls the cells into long shapes, because the equator turns faster than
    //    the poles. The map of the cells travels with that difference.
    const double a = set.radius, dphi = k::pi / ny, dlam = 2 * k::pi / nx;
    const double ref = turnAt(0), sec = dt / .03 * 75.; // seconds of star time in this step
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny), c = std::max(std::cos(lat), 1e-3);
        const double shear = (turnAt(lat) - ref) * a * c; // m/s against the mean turn
        const float di = float(std::clamp(-shear * sec / (a * c * dlam), -nx * .25, nx * .25));
        if (std::fabs(di) < 1e-4f) continue;
        for (int i = 0; i < nx; ++i) tmp.v[size_t(j) * nx + i] = heat.sample(i + di, float(j));
        for (int i = 0; i < nx; ++i) heat.v[size_t(j) * nx + i] = tmp.v[size_t(j) * nx + i];
    }

    // 3. Spots. A group grows in about a quarter of its life and then becomes smaller again, and its
    //    area falls at a steady rate (Gnevyshev and Waldmeier). The groups appear in two belts beside
    //    the equator, where the magnetic field of the star comes out of the surface.
    // A star of more than about 7500 K carries no convection at its surface, thus it makes no magnetic
    // field in this way and has no spots.
    const double spotSec = sec * kSpotSpeed;
    if (set.temperature < 7500 && clock + sec >= nextSpot && spots.size() < 14) {
        newSpot(0);
        nextSpot = clock + sec + rng.range(.3, 1.6) * k::day / kSpotSpeed;
    }
    bool moved = false;
    for (size_t n = 0; n < spots.size();) {
        Spot &s = spots[n];
        s.age += spotSec;
        s.lon += (turnAt(s.lat) - ref) * spotSec; // the spot travels with its own latitude
        const double rise = s.life * .25;
        s.size = s.age < rise ? s.peak * (s.age / rise)
                              : s.peak * std::sqrt(std::max(0., 1 - (s.age - rise) / (s.life - rise)));
        moved = true;
        if (s.age >= s.life)
            spots.erase(spots.begin() + n);
        else
            ++n;
    }
    if (!moved && spots.empty()) return;
    // Draw the spots. A bright ring stands around each one: there the magnetic field holds the plasma
    // apart, and the light of deeper and hotter plasma comes out (faculae).
    std::fill(dark.v.begin(), dark.v.end(), 0.f);
    for (const Spot &s : spots) {
        if (s.size <= 0) continue;
        const int jc = int((k::pi / 2 - s.lat) / dphi), span = int(s.size * 2.2 / dphi) + 2;
        const int ic = int((s.lon + 3 * k::pi) / dlam); // + 3 pi keeps the number positive
        for (int j = std::max(0, jc - span); j < std::min(ny, jc + span + 1); ++j) {
            const double lat = latOf(j, ny);
            const int wide = int(span / std::max(std::cos(lat), .05)) + 2;
            for (int i = ic - wide; i <= ic + wide; ++i) {
                const double lon = lonOf(((i % nx) + nx) % nx, nx);
                const double cosd = std::sin(lat) * std::sin(s.lat) +
                                    std::cos(lat) * std::cos(s.lat) * std::cos(lon - s.lon);
                const double d = std::acos(std::clamp(cosd, -1., 1.)) / s.size;
                if (d > 2.2) continue;
                // A dark middle with a soft edge, and a bright ring outside it.
                const double x = std::clamp((d - .45) / .55, 0., 1.);
                const double v = 1 - x * x * (3 - 2 * x) - .45 * std::exp(-std::pow((d - 1.35) / .45, 2.));
                float &cell = dark.ref(i, j);
                if (std::fabs(float(v)) > std::fabs(cell)) cell = float(v);
            }
        }
    }
}


void StarSurface::makeImage() {
    // The model does not say how large the difference of temperature is, only where it is. Measurements
    // give the answer: a bright cell of the Sun is about 500 K hotter than the dark lane beside it, and
    // that is 8 % of 5772 K. Thus the picture puts two standard deviations of the field at half of the
    // range, and the shader turns the range into 8 % of the temperature of the star.
    double mean = 0, var = 0;
    for (float t : heat.v) mean += t;
    mean /= double(heat.v.size());
    for (float t : heat.v) var += (t - mean) * (t - mean);
    const double sigma = std::sqrt(var / double(heat.v.size()));
    const double scale = sigma > 1e-6 ? 64 / (2 * sigma) : 0;
    for (size_t n = 0; n < heat.v.size(); ++n) {
        // Red: the temperature of the plasma, 128 = the mean. Green: the spots. Above 128 they are
        // dark, below 128 they are bright.
        pixels[n * 2] = uint8_t(std::clamp(128 + int(std::lround((heat.v[n] - mean) * scale)), 0, 255));
        pixels[n * 2 + 1] = uint8_t(std::clamp(128 + int(std::lround(dark.v[n] * 127)), 0, 255));
    }
}

double StarSurface::spotArea() const {
    if (!ready()) return 0;
    double sum = 0, area = 0;
    for (int j = 0; j < dark.ny; ++j) {
        const double c = std::cos(latOf(j, dark.ny));
        for (int i = 0; i < dark.nx; ++i) sum += c * std::max(0.f, dark.v[size_t(j) * dark.nx + i]);
        area += c * dark.nx;
    }
    return sum / area;
}

double StarSurface::contrast() const {
    if (pixels.empty()) return 0;
    int lo = 255, hi = 0;
    for (size_t n = 0; n < pixels.size(); n += 2) {
        lo = std::min(lo, int(pixels[n]));
        hi = std::max(hi, int(pixels[n]));
    }
    // The shader turns the whole range of the byte into 8 % of the temperature of the star.
    return (hi - lo) / 127. * .08 * set.temperature;
}
// ---- The air of a real body ------------------------------------------------------------------

// Measured values that the tables of the bodies do not hold. The difference of temperature between the
// equator and the pole, the speed of the fastest wind, the gas, and how much of the surface can give
// water vapour. Sources: NASA planetary fact sheets, Cassini and Voyager wind measurements.
struct AirFacts {
    const char *name;
    double poleDrop; // K
    double jetSpeed; // m/s, 0 = calculate it from the difference of temperature
    double gasR;     // J/(kg K)
    double water;    // 0 = dry
    float cloudy;    // how strongly the cloud shows, 0 = no visible cloud
    bool banded;
    double spinDays; // 0 = take the turn of the body from its own data
    double relief;   // the height of the highest mountains, m
};

static const AirFacts *factsFor(const std::string &name) {
    static const AirFacts t[] = {
        // The last number is the height of the highest ground. Maxwell Montes stands 11 km over the
        // plains of Venus, Olympus Mons 22 km over those of Mars, and Everest 8.8 km over the sea.
        {"Venus", 10, 100, 188, 0, .55f, true, 243, 11000},
        {"Earth", 45, 0, 287, .71, 1, false, 0, 8848},
        {"Mars", 60, 0, 189, .02, .5f, false, 0, 22000}, // thin air, but it carries clouds of ice
        {"Jupiter", 3, 100, 3745, 0, 1, true, 0, 0},     // a giant has no ground at all
        {"Saturn", 3, 400, 3892, 0, 1, true, 0, 0},      // the fastest wind of all the planets
        {"Uranus", 2, 200, 3615, 0, 1, true, 0, 0},      //
        {"Neptune", 2, 300, 3615, 0, 1, true, 0, 0},     // the fastest wind of all: 400 m/s
        {"Titan", 3, 20, 290, 0, .8f, true, 15.95, 3340},// it always shows the same side to Saturn
    };
    for (auto &f : t)
        if (name == f.name) return &f;
    return nullptr;
}

// The ground of a body. Building it reads a file and fills a hundred thousand cells, thus each body
// builds it once and every frame after that shares the same one. The lock is needed because a scene
// may ask for two bodies at the same time from two threads.
std::shared_ptr<const Surface> groundFor(const std::string &name, const AirSetup &a, double relief) {
    static std::mutex lock;
    static std::map<std::string, std::shared_ptr<const Surface>> made;
    std::lock_guard<std::mutex> hold(lock);
    const auto it = made.find(name);
    if (it != made.end()) return it->second;
    auto g = std::make_shared<Surface>();
    if (name == "Earth") *g = Surface::earth(256, 128); // the measured heights of the real Earth
    // Any other world, and the Earth when its file is missing: continents from noise.
    if (!g->ready()) *g = Surface::invent(a.water, std::max(relief, 800.), uint64_t(a.seed) * 7919 + 13, 256, 128);
    made[name] = g;
    return g;
}

AirSetup airOf(const std::string &name, const BodyInfo &b, double gravity, float &cloudy) {
    AirSetup a;
    a.radius = b.radius * 1000;
    // wRate is the turn of the body in degrees for each day.
    a.spin = std::fabs(b.wRate) * k::pi / 180 / k::day;
    a.gravity = gravity > .01 ? gravity : 9.81;
    a.meanT = std::max(b.tempK, 40.);
    a.airDensity = b.airDensity;
    // The same number that the shaders use for this body, thus the noise of the model and the noise
    // of the picture belong together. See seedOf() in render/planet.cpp.
    a.seed = float(hash64(std::hash<std::string>{}(name)) % 97);
    const AirFacts *f = factsFor(name);
    if (f) {
        a.poleDrop = f->poleDrop;
        a.jetSpeed = f->jetSpeed;
        a.gasConstant = f->gasR;
        a.water = f->water;
        a.banded = f->banded;
        cloudy = f->cloudy;
        if (f->spinDays > 0) a.spin = 2 * k::pi / (f->spinDays * k::day);
    } else {
        // A body that the table does not hold. A thick atmosphere carries the heat to the pole and
        // makes the difference small; a thin one lets the pole become very cold.
        a.poleDrop = std::clamp(60 / (1 + b.airDensity), 3., 80.);
        a.water = b.tempK > 250 && b.tempK < 330 ? .5 : 0;
        cloudy = b.radius > 20000 ? 1.f : .45f;
        a.banded = b.radius > 20000;
        if (a.banded) a.gasConstant = 3700;
        // A body whose table holds no rotation always shows the same side to its planet. Ten days is
        // then a fair guess for the turn: most large moons need between two and twenty.
        if (a.spin < 1e-9) a.spin = 2 * k::pi / (10 * k::day);
    }
    // A giant planet has no ground, thus it needs no map of one.
    if (!a.banded) a.ground = groundFor(name, a, f ? f->relief : std::max(b.radius * .0015, 800.));
    return a;
}

} // namespace qc
