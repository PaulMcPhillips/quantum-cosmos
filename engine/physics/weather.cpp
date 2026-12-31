#include "weather.h"
#include "tectonics.h"
#include "../core/constants.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <mutex>
#include <cstring>
#include <fstream>
#include <iterator>

namespace qc {

// A group of spots on the Sun lives for days or weeks, but the gas between the spots turns over in a
// quarter of an hour. A person who watches a star would therefore see the gas boil and never see a
// spot grow. The spots run on their own clock, this many times faster than the gas. The shape of the
// growth and the fall stays the law of Gnevyshev and Waldmeier; only the pace belongs to the game.
static constexpr double kSpotSpeed = 40;

// How much wider the anvil of a storm is than the column that feeds it. A mesoscale system with a
// column 50 km across spreads an anvil of 150 km or more at the tropopause, and that sheet of ice is
// most of what a satellite picture of the tropics shows.
static constexpr double kAnvil = 4.2;

// The largest optical depth the picture can carry. The byte holds the square root of the depth over
// this number, which spends most of its steps on the thin clouds, where the eye can tell one from the
// next. The shader holds the same number; change the two together.
static constexpr double kDepthMax = 256.;

// ---- From the water of the model to the picture the eye sees --------------------------------------
//
// Every step below is a published relation, followed in the same direction a satellite measurement is
// read backwards. None of it is chosen to look right, and the numbers it gives for the Earth are the
// numbers the instruments give.
//
// 1. Water path. The model carries cloud water as a part of the mass of the air. The water in a column
//    of one square metre is therefore that part times the mass of the column: about 1838 kg for the
//    Earth. A cell that is half covered holds all of its water in that half, so the water path inside
//    the cloud is the mean over the cell divided by the covered part. This matters more than anything
//    else here: a sky of a few deep clouds and a sky of one thin sheet can hold the same water and
//    look nothing alike, and only this division tells them apart.
//
// 2. Optical depth, which is how much light the water stops. For drops much larger than the
//    wavelength, tau = 3 W / (2 rho r), with W the water path, rho the density of water and r the
//    radius of the drops. Measured drops are 12 to 13 micrometres across the sea and 10 to 11 over
//    land, because land air carries more dust for the water to gather on and so makes more and smaller
//    drops out of the same water. Put the measured mean water path of the Earth, 80 g/m2, through this
//    with 12.9 micrometres: it gives tau = 9.3, and MODIS measures 9.9. Nothing is fitted.
//
// 3. Brightness, which the shader works out because it needs the angle of the Sun. A cloud of drops
//    does not swallow visible light, it only turns it round, so what it does not send back it lets
//    through. See albedoOf() in shaders/planet.frag.
//
// The old picture turned the water straight into a shade of grey, which is why the planet wore a white
// blanket: every cell with any water in it went nearly white. Brightness climbs far more slowly than
// that. A cloud needs tau near 30 to send back four fifths of the light, and most of the sea carries
// a tenth of that.

// Step 2: the optical depth of a cloud holding this much water, in kg, in a column of one square
// metre, with drops of this radius in metres.
static double opticalDepth(double waterPath, double radius) {
    return 1.5 * waterPath / (1000. * std::max(radius, 1e-9));
}

// A depth packed into one byte, and the reverse. The shader undoes this exactly.
static uint8_t packDepth(double tau) {
    return uint8_t(std::lround(255 * std::sqrt(std::clamp(tau, 0., kDepthMax) / kDepthMax)));
}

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

// ---- The measured climate of the Earth -------------------------------------------------------------

bool EarthClimate::load(const std::string &folder) {
    sst.clear();
    rain.clear();
    std::ifstream f(folder + "/earth_climate.bin", std::ios::binary);
    std::vector<char> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    // Header: four letters, then the number of months and the size of each of the two maps.
    if (d.size() < 24 || memcmp(d.data(), "QCC1", 4) != 0) return false;
    int32_t head[5];
    memcpy(head, d.data() + 4, sizeof(head));
    if (head[0] != months) return false;
    sstNx = head[1];
    sstNy = head[2];
    rainNx = head[3];
    rainNy = head[4];
    if (sstNx <= 0 || sstNy <= 0 || rainNx <= 0 || rainNy <= 0) return false;
    const size_t nSst = size_t(months) * sstNx * sstNy, nRain = size_t(months) * rainNx * rainNy;
    if (d.size() != 24 + (nSst + nRain) * 2) return false;
    sst.resize(nSst);
    rain.resize(nRain);
    memcpy(sst.data(), d.data() + 24, nSst * 2);
    memcpy(rain.data(), d.data() + 24 + nSst * 2, nRain * 2);
    return true;
}

// Reads one of the two maps. Row 0 of a map lies next to the north pole and column 0 starts at zero
// degrees east, which is how both files are stored. Two months are mixed, thus the sea warms through
// the spring instead of jumping on the first of each month. A cell with no measurement gives 0: over
// land the sea temperature has no meaning, and the caller must then use its own.
double EarthClimate::sample(const std::vector<int16_t> &v, int nx, int ny, double lon, double lat,
                       double part, double scale) const {
    if (v.empty()) return 0;
    // Each month stands for its own middle, thus 15 January is month 0 and 15 February is month 1.
    const double m = part * months - .5;
    const int m0 = int(std::floor(m));
    const double f = m - m0;
    const int a0 = ((m0 % months) + months) % months, a1 = ((m0 + 1) % months + months) % months;
    double x = (lon / (2 * k::pi) + 1) * nx;
    x -= std::floor(x / nx) * nx;
    const int i = std::clamp(int(x), 0, nx - 1);
    const int j = std::clamp(int((k::pi / 2 - lat) / k::pi * ny), 0, ny - 1);
    const int16_t v0 = v[(size_t(a0) * ny + j) * nx + i], v1 = v[(size_t(a1) * ny + j) * nx + i];
    if (v0 == -32768 || v1 == -32768) return 0;
    return (v0 * (1 - f) + v1 * f) * scale;
}

double EarthClimate::seaTemp(double lon, double lat, double part) const {
    const double c = sample(sst, sstNx, sstNy, lon, lat, part, .01);
    return c == 0 ? 0 : c + 273.15;
}

double EarthClimate::rainfall(double lon, double lat, double part) const {
    return sample(rain, rainNx, rainNy, lon, lat, part, .01);
}

// How much of a cell cloud hides, from the water it holds. Beer and Lambert: each gram of water
// stops a fixed part of what is left, thus the cover climbs quickly at first and then flattens.
static double coverOf(float water) { return 1 - std::exp(-water / 2.5e-5f); }

// ---- Weather ------------------------------------------------------------------------------------

// ---- The thermodynamics of a rising parcel ---------------------------------------------------------
//
// Everything that makes a cloud starts here: a piece of air near the ground is warmer than its
// neighbours, so it rises. As it rises the pressure round it falls and it cools. If it cools far
// enough, its water turns to drops, and that is the cloud. The heat the drops give back makes the
// parcel cool more slowly than before, thus it can keep rising. How far it keeps rising, and with how
// much energy, is the whole question, and the answer is CAPE.

// How fast a parcel full of water cools as it rises, K for each metre. A dry parcel cools at g/cp. A
// wet one cools more slowly, because every drop that forms gives its latent heat back to the air. At
// 300 K over a warm sea this gives 3.7 K for each kilometre, against 9.8 for dry air. This is the
// standard saturated adiabatic lapse rate; no part of it is a guess.
static double wetLapse(double t, double qs, double gravity, double gas) {
    const double cp = 3.5 * gas, L = 2.5e6, Rv = 461.5;
    return gravity * (1 + L * qs / (gas * t)) / (cp + L * L * qs / (Rv * t * t));
}

// The temperature at which this air would begin to make dew, K. It is the August, Roche and Magnus
// law read backwards: the mixing ratio gives the pressure of the vapour, and that gives the dew point.
static double dewPoint(double q, double p) {
    const double e = std::max(q * p / (.622 + q), 1.);
    const double g = std::log(e / 610.94);
    return 273.15 + 243.04 * g / (17.625 - g);
}

// The energy that one kilogram of rising air can use, J/kg, and the height of the cloud base.
//
// The sounding has two measured points: the air near the ground and the air in the middle. A straight
// line through them gives the temperature at every height. The parcel starts at the ground a little
// warmer than its neighbours, cools at the dry rate until its water condenses, and cools at the wet
// rate above that. The area between the two curves is the energy, and the integral is exact because
// both curves are straight:
//
//     CAPE = g / T * [ d0 * H + s * H^2 / 2 ]
//
// with d0 the gap at the cloud base, s how fast the gap opens, and H the height from the base to the
// tropopause. A negative answer means the parcel is colder than its surroundings the whole way: it
// cannot rise, there is no convection, and the sky stays clear. That is a desert.
//
// Over a warm tropical sea this gives about 2600 J/kg, which is what a weather balloon measures
// there. In the dry belts near 30 degrees it gives zero, which is why they are the deserts.
static double capeOf(double tSurface, double q, double tMiddle, double p, double zMid, double zTop,
                     double lapseDry, double gravity, double gas, double &cloudBase) {
    const double excess = 1.;                  // a thermal is about a kelvin warmer than the air round it
    const double tp = tSurface + excess;
    // The height of the cloud base. Espy's rule: 125 metres for each kelvin between the temperature
    // and the dew point. A wet tropical morning gives 600 m; dry air over a desert gives 3 km or more.
    const double zBase = std::clamp(125. * (tp - dewPoint(q, p)), 0., zTop * .9);
    cloudBase = zBase;
    const double env = (tSurface - tMiddle) / std::max(zMid, 1.); // the fall of the air round it, K/m
    // How fast the parcel cools must be read at the middle of the cloud, not at the ground. Cold air
    // holds far less water than warm air, thus a parcel five kilometres up gets much less heat back
    // from its drops and cools almost twice as fast as it did at the bottom: 6 K for each kilometre
    // against 3.7. Reading it at the ground would make the parcel climb far too easily, and every
    // sounding on the planet would look like a thunderstorm.
    const double tBase_ = tp - lapseDry * zBase;
    const double guess = std::max(tBase_ - .0045 * (zMid - zBase), 150.);
    const double wet = wetLapse(guess, saturationMix(guess, p * .6), gravity, gas);
    const double d0 = tBase_ - (tSurface - env * zBase); // the gap at the cloud base
    const double dMid = d0 + (env - wet) * std::max(zMid - zBase, 0.); // the gap at the middle
    // The shape of the buoyancy with height. It opens from the cloud base to the middle of the air,
    // then closes again to nothing at the tropopause, where the fall of temperature stops and the
    // parcel can rise no further. The area under that shape is the energy, and because the shape is
    // two straight lines the area is exact. The top of the positive part is the level of neutral
    // buoyancy, and it is where the anvil of a thunderstorm spreads out.
    const double area = (d0 + dMid) * .5 * std::max(zMid - zBase, 0.) +
                        dMid * .5 * std::max(zTop - zMid, 0.);
    return std::max(0., gravity / std::max(tSurface, 50.) * area);
}

void Weather::reset(const AirSetup &s, int nx, int ny) {
    // The Fourier transform needs a power of two. bit_floor gives the largest one that is not above nx.
    nx = int(std::bit_floor(unsigned(std::max(nx, 8))));
    ny = std::max(ny, 4);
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

    // The three heights of the sounding, as parts of the scale height of the gas. On the Earth they
    // come to 1.5 km for the top of the layer that the ground stirs, 5.5 km for the middle of the
    // weather, and 11 km for the tropopause, where the fall of temperature stops and a cloud spreads
    // out into an anvil. A planet with thicker air stretches all three in the same proportion.
    zLow = scaleH * .18;
    zMid = scaleH * .655;
    zTop = scaleH * 1.31;
    // How fast a dry parcel cools as it rises: g over the heat it takes to warm it. For a gas of two
    // atoms the heat is 7/2 of the gas constant, thus 1005 J/(kg K) for air and 13100 for hydrogen.
    lapseDry = s.gravity / (3.5 * s.gasConstant);
    lapseWet = lapseDry; // the wet value is worked out in each cell, where the water is known
    puff.clear();
    flashRate = 0;
    seaYear = -1;
    rng = uint64_t(s.seed * 1000) * 6364136223846793005ull + 1442695040888963407ull + 11;

    solver.prepare(nx, ny, s.radius);
    vort.make(nx, ny);
    divg.make(nx, ny);
    psi.make(nx, ny);
    chi.make(nx, ny);
    geo.make(nx, ny);
    tAir.make(nx, ny);
    tGround.make(nx, ny);
    tMid.make(nx, ny);
    cape.make(nx, ny);
    convRain.make(nx, ny);
    cover.make(nx, ny);
    seaT.make(nx, ny, 0.f);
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
            // The middle of the air starts on a standard sounding: 6.5 K colder for each kilometre,
            // which is the measured mean fall of temperature through the troposphere of the Earth.
            tMid.v[size_t(j) * nx + i] = float(T - .0065 * zMid);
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
            // The water of the air at the start. A dry belt holds about half of what it could and a
            // rain belt nearly all of it, thus the start already carries the shape that the model
            // would build for itself, and the model has only to sharpen it instead of making it from
            // nothing. A flat start of wet air everywhere would need a fortnight of weather before
            // the dry belts cleared, and the planet would wear a white blanket until then.
            air.v[size_t(j) * nx + i] = float(q0 * (.62 + .5 * std::pow(rise, .5)));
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
    // Nine days of weather before the first picture. A storm doubles in about a day, thus the waves
    // of the start are already swirls when the planet first appears, and nine days is long enough
    // for the dry belts to clear and for the first clouds to have formed, rained and gone. The cost
    // is about half a second, once, and only for a planet that the camera comes near.
    for (int n = 0; n < 432; ++n) onestep(1800, 0, 0);
    clock = 0; // the clock counts the weather that the caller asked for, not this start
    makeImage();
}

void Weather::step(double seconds, double sunLon, double sunLat, int maxSteps, double yearPart) {
    if (!ready() || seconds <= 0) return;
    year = yearPart;
    readSea(yearPart);
    // One step is half an hour. A longer step loses the small storms; a shorter one costs time without
    // a visible gain. A very fast clock does not get all of its steps, thus the weather then runs
    // slower than the date. Nobody can see that, because at such a speed the planet is a point.
    const double want = std::min(seconds, maxSteps * 1800.);
    const int steps = std::max(1, int(std::ceil(want / 1800.)));
    const double dt = want / steps;
    for (int n = 0; n < steps; ++n) {
        onestep(dt, sunLon, sunLat);
        convect(dt);
    }
    makeImage();
}

// Reads the measured sea on to the grid of the model. It only runs again when the date has moved by
// about three days, because the sea of one month is nearly the sea of the next.
void Weather::readSea(double yearPart) {
    if (!set.climate || !set.climate->ready() || set.banded) return;
    if (seaYear >= 0 && std::fabs(yearPart - seaYear) < .008) return;
    seaYear = yearPart;
    const int nx = seaT.nx, ny = seaT.ny;
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny);
        for (int i = 0; i < nx; ++i)
            seaT.v[size_t(j) * nx + i] = float(set.climate->seaTemp(lonOf(i, nx), lat, yearPart));
    }
}

void Weather::onestep(double dt, double sunLon, double sunLat) {
    const int nx = vort.nx, ny = vort.ny;
    const double a = set.radius, dphi = k::pi / ny, dlam = 2 * k::pi / nx;
    const double p0 = 1e5 * set.airDensity;
    const double c2 = wave * wave; // the square of the speed of a gravity wave in the layer
    // The density of the air near the ground, from the law of the ideal gas: p = rho R T.
    const double rhoAir = p0 / (set.gasConstant * std::max(set.meanT, 20.));
    // The mass of air in a column of one square metre that carries the water, in kg. Nearly all the
    // water vapour of an atmosphere sits in its lowest layer, the part that the ground stirs, thus
    // this is the density times the height of that layer: about 1800 kg for the Earth.
    //
    // One number, used everywhere. The water that the sea gives, the water that falls as rain and the
    // water that a storm carries up must all be measured against the same mass of air, or the model
    // would make water out of nothing. Dividing the rain by a different mass than the evaporation is
    // exactly the kind of error that makes a planet rain five times too much while every single line
    // of the physics looks right.
    const double wetMass = columnMass();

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
                // Wind that blows from warm air towards cold air must ride up over it. Cold air is
                // heavier, thus it stays below and the warm air slides up its sloping face, cooling
                // as it climbs and leaving its water behind as a long sheet of cloud. This is a warm
                // front, and it is where most of the rain of Britain, of the north Atlantic and of
                // every other belt of west winds comes from.
                //
                // How fast it climbs follows from the heat alone: the air cools at the dry rate as
                // it rises but must stay as warm as the air it is sliding over, thus the wind across
                // the temperature lines divided by the difference of the two rates gives the speed
                // upwards. Fifteen metres a second across a front gives four centimetres a second,
                // which is what the measurements of a real warm front show.
                const double dTdx = (tAir.at(i + 1, j) - tAir.at(i - 1, j)) / (2 * a * c * dlam);
                const double dTdy = (tAir.at(i, j - 1) - tAir.at(i, j + 1)) / (2 * a * dphi);
                const double envNow = std::clamp((tAir.v[at] - tMid.v[at]) / std::max(zMid, 1.),
                                                 .001, lapseDry * .92);
                up -= (u.v[at] * dTdx + w.v[at] * dTdy) / (lapseDry - envNow);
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
    // How fast the middle of the air cools to space. Left alone, with no convection under it, the air
    // five kilometres up would settle about 40 K colder than it really is, and it would take about a
    // month to get there. Convection is what holds it warm: every storm leaves its latent heat up
    // there. The two together must balance, and that balance is what sets the rain of the whole
    // planet. 40 K over 30 days is 1.3 K in a day; carrying that much heat needs about 3 mm of rain
    // in a day, and the measured figure for the Earth is 2.7. Nothing here is fitted to that; it
    // comes out of the cooling rate, which is measured, and the latent heat of water, which is known.
    const double midCool = set.banded ? 0 : 1 - std::exp(-dt / (30. * k::day));
    // If nothing stirred it, the middle of the air would settle colder than the line from the
    // ground allows, because it loses heat to space from every side and gains it only from below.
    // Thirty kelvin is the gap that measurements of the real sky show. The columns of cloud close it,
    // carrying heat up from the ground, and the gap is what drives them: open it too far and the
    // energy they hold climbs past anything the weather of a real planet reaches.
    const double midDeficit = 32.;
    parallelFor(ny, [&](int from, int to) {
        for (int j = from; j < to; ++j) {
            const double lat = latOf(j, ny), sinLat = std::sin(lat), cosLat = std::cos(lat);
            const double f = 2 * set.spin * sinLat, beta = 2 * set.spin * cosLat / a;
            const double zmax = std::max(1.2 * std::fabs(f), 2e-5);
            // The temperature the ground would hold with no weather, at this latitude. meanT is the
            // mean over the whole planet, thus the shape must be written so that its own mean is
            // meanT and not something colder. Weighted by area, the mean of the square of the sine
            // of the latitude is one third, so one third of the drop is added back. Written without
            // that third the equator would sit at the mean and every other row below it, and the
            // Earth would settle at 271 K instead of 288: fifteen degrees of ice.
            const double tBase = set.meanT + set.poleDrop * (1. / 3 - sinLat * sinLat);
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
                // Where the real sea has been measured, the measurement wins. The sea is the lower
                // edge of the whole atmosphere and it changes slowly, thus a model of it is a model of
                // the weather above it. The warm pool west of the Pacific, the cold tongue along the
                // equator, the warm Gulf Stream and the cold water off Peru all come in with this one
                // line, and with them the real place of the rain belt, the real monsoon, and the
                // reason a hurricane can grow in one ocean in September and not in another in March.
                if (seaT.v[at] > 100.f) tg = tg * (1 - sea) + seaT.v[at] * sea;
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
                    // The bulk formula: E = rho * C * |V| * (qs - q) kg through each square metre each
                    // second, with C = 1.2e-3, which is the measured exchange coefficient over the
                    // sea. Over the open tropical ocean this gives 4 to 5 mm a day, which is what
                    // ships measure; over the whole planet, with its land and its ice, about 2.7.
                    q += rhoAir * 1.2e-3 * speed * (saturationMix(tg, p0) - q) * wet / wetMass * dt;
                }

                // 5c. Cloud. Air that rises cools, and cool air holds less water: the difference stays
                //     behind as drops. The rise comes from part 3, thus cloud now forms in three
                //     places, and they are the three places where the Earth is cloudy: where the air
                //     flows into a low, inside a storm, and on the side of a mountain that faces the
                //     wind. Air that sinks becomes warmer and its cloud goes away again, which is the
                //     reason why every desert lies under sinking air.
                double cond, deep = 0; // water that the layer makes, and water that the columns make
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

                    // 5c-ii. Deep convection: the clouds that tower, not the ones that lie in sheets.
                    //
                    // The lines above make the cloud that a whole layer of air forms when it is lifted
                    // bodily: the flat grey sheet of a front, or the low cloud over a cold sea. They
                    // cannot make a thunderstorm, because a thunderstorm is not a layer. It is one
                    // narrow column, a thousandth of this cell wide, in which air shoots up at thirty
                    // metres a second while the air round it sinks slowly.
                    //
                    // Such a column exists only when a parcel from the ground, once pushed past its
                    // cloud base, keeps finding itself warmer than the air round it all the way to the
                    // tropopause. CAPE measures how much energy that gives it. The column then:
                    //   - carries water up and rains nearly all of it out,
                    //   - leaves its latent heat in the middle of the air, which warms it,
                    //   - takes water from the layer near the ground, which dries it.
                    // Both of those make CAPE smaller. Thus convection eats the very thing that feeds
                    // it, stops, and must wait for the sun and the sea to build it again. That cycle,
                    // and nothing else, is why clouds gather, pour and fade instead of standing still.
                    double base = 0;
                    const double E = capeOf(ta, q, tMid.v[at], p0, zMid, zTop, lapseDry, set.gravity,
                                            set.gasConstant, base);
                    cape.v[at] = float(E);
                    if (E > 15) {
                        // The speed in the column. A quarter of the energy becomes speed; the rest
                        // goes into lifting the water and into mixing with the dry air outside. That
                        // gives 25 to 40 m/s in a tall storm, which is what aircraft measure.
                        const double wUp = std::clamp(std::sqrt(2 * .25 * E), 2., 60.);
                        // How much of the cell is inside such a column. It grows with the energy and
                        // needs the large scale air to be rising as well: convection over a sinking
                        // high is killed by the warm dry air pressing down on it.
                        const double lift = std::clamp(.25 + up * 60, 0., 1.6);
                        // How much of the cell the columns fill. The closure of Arakawa and Schubert (1974): the
                    // columns carry away as much energy as the ground makes, thus the amount they carry
                    // grows with the energy and holds it near the value that the two balance at. The old
                    // ceiling on this line let the energy climb past any value once the columns were as
                    // many as it allowed; they must be free to grow until the balance is reached.
                    const double part = 8e-4 * std::clamp(E / 400., 0., 14.) * lift * gate;
                        const double mass = rhoAir * part * wUp * .15; // kg through each m2 each second
                        // Nearly all the water in the column rains out: what comes down at the top is
                        // the little that the cold air up there can still hold.
                        const double outq = saturationMix(tMid.v[at] - 20, p0 * .25);
                        const double fall = std::max(0., mass * (q - outq)); // kg/m2/s of rain
                        const double took = std::min(q * .5, fall * dt / wetMass);
                        q -= took;
                        // The heat of this water stays here, because it warms the middle of the air.
                        // The water itself does not: it goes into the clouds that convect() makes and
                        // into their rain. If it were added to the sheet as well it would be counted
                        // twice, and the planet would wear an even white blanket.
                        deep = took;
                        convRain.v[at] = float(fall * 86400.); // mm a day from the columns alone
                    } else {
                        convRain.v[at] = 0;
                    }
                    // Air that sinks brings dry air from high above down with it. The air one layer
                    // up holds about 40 % of what this layer holds, thus the speed downwards divided
                    // by the height of the wet layer gives the rate. This is the reason why the air
                    // over a desert stays dry although the sea is not far away.
                    //
                    // Air that does not sink is dried too, but gently. The top of the stirred layer
                    // churns, and every churn drags a little of the air above down into it. About
                    // five millimetres a second, which is slow: it takes a fortnight to turn the
                    // layer over. Without it the sea drives the air above it almost to its limit and
                    // holds it there, and a sea that cannot evaporate feeds no rain at all.
                    //
                    // Over a place where the air rises, the air above has just come out of this same
                    // layer and is as wet as it is, so there is nothing dry to pull down and the
                    // drying stops. That is why a front keeps its water while the sea beside it
                    // cannot.
                    //
                    // The water that goes up does not leave the world, and neither does its heat:
                    // both are given to the cloud of this cell, which is where the low grey sheets
                    // over the cold seas come from. Letting it vanish instead would take the heat of
                    // a third of the rain of the planet out with it.
                    const double above = std::clamp(.25 + up * 18., .25, .85);
                    const double swap = q * (1 - above) * std::min(1., .004 / std::max(zLow, 1.) * dt);
                    q -= swap;
                    cond += swap;
                    // Air that sinks also brings dry air down with it, far faster, which is why the
                    // air over a desert stays dry although the sea is not far away.
                    q -= q * std::min(.3, .6 * std::max(0., -up) / 2500. * dt);
                    // Sinking air burns the cloud away. It warms as it comes down, so its limit
                    // climbs, and drops that were cloud a moment ago go back to being vapour you
                    // cannot see. This is why the sky over a high is blue while the sea below it is
                    // the same sea that makes cloud a few hundred miles away, and it is what cuts
                    // the holes in the deck: without it the whole ocean is painted over.
                    const double burn = cw * std::min(.5, 1.0 * std::max(0., -up) / 2500. * dt);
                    cw -= burn;
                    q += burn;
                    // Turning a drop back into vapour costs exactly the heat that making it gave
                    // out, so the air cools by as much as it warmed. Leaving this line out makes
                    // heat out of nothing, enough of it to stop warm ground lifting its own air.
                    cond -= burn;
                }
                // Air cannot hold more water than its own warmth allows. Whatever stands above that
                // limit turns to drops at once, wherever it is and whether the air rises or not. This
                // is the plainest rule in the whole of weather, and it is what makes the fog of a cold
                // morning, the mist over a cold sea and the low grey sheet that lies on the east side
                // of every ocean. Without it the sea drives the air above it past its limit and holds
                // it there, and the model shows a planet whose every wet place is solid white.
                {
                    const double lid = saturationMix(ta, p0);
                    if (q > lid) {
                        // Not all of the excess turns to drops. Every drop gives up its latent heat to
                        // the air around it, the air gets warmer, and warmer air can hold more water,
                        // thus the limit itself rises to meet what is left. The two must be solved
                        // together or the heat is counted without the limit that it raises, and the
                        // air then warms step after step until it is far hotter than the sea below it.
                        //
                        // How fast the limit climbs with warmth is Clausius and Clapeyron: the limit
                        // times the latent heat over the gas constant of steam times the square of the
                        // temperature. About a quarter of the excess condenses and the rest stays as
                        // vapour in the warmer air (Bolton, 1980, solves it the same way).
                        const double climb = lid * 2.5e6 / (461.5 * std::max(ta * ta, 1.));
                        const double extra = (q - lid) / (1 + 2490 * climb);
                        q -= extra;
                        cond += extra; // the line below puts it into the cloud, and its heat into the air
                    }
                }
                cw += cond;
                // Rain: drops that are large enough fall out (Kessler, 1969). The exact answer of that
                // equation keeps the step stable, also with a step of half an hour.
                //
                // The threshold is a number for the inside of a cloud, not for a cell 150 km wide. A
                // cell that is a third cloud and two thirds clear sky holds, as a mean over the whole
                // of it, a third of what stands inside its cloud, thus it rains at a third of the
                // threshold. Sundqvist (1978) joins the two this way. The square root softens the
                // join: a straight one lets the cell fall into one of two states and stay there, a
                // white one and a clear one, with nothing between, and the planet then shows no
                // half-cloudy place at all.
                //
                // Where the threshold itself comes from needs saying, because it decides how thick
                // every cloud on the planet looks. Kessler quotes about half a gram of cloud water in
                // each cubic metre, but that is a measurement from inside a cloud, and the water here
                // is a mean over a layer 1500 m deep. Turning one into the other needs the depth of
                // the cloud inside that layer, which this model does not resolve, so the textbook
                // number cannot be carried across.
                //
                // It is therefore pinned where it can be pinned: at the value that leaves the measured
                // water path. MODIS reports 80 g in each square metre of liquid cloud over the whole
                // Earth, and 80 g over a column of 1838 kg is 4.35e-5 of its mass. That same 80 g is
                // what gives the measured optical depth of 9.9, so this one number ties the water the
                // model carries to the brightness the picture shows. Held at the old 1.5e-4 the Earth
                // carried four and a half times the measured water and the planet wore a white sheet.
                const double part = std::sqrt(std::clamp(double(cover.v[at]), .05, 1.));
                const double hold = 4.35e-5 * part;
                double fell = 0;
                if (cw > hold) {
                    const double after = hold + (cw - hold) * rainKeep;
                    fell = cw - after;
                    cw = after;
                }
                // Rain that falls through air below saturation evaporates on the way down, and in a
                // dry place a good part of it never lands. The grey streaks that hang under a cloud
                // and stop in mid air are rain doing exactly this; the name for them is virga. How
                // much arrives depends on how dry the air under the cloud is, and this model carries
                // one layer, so its own humidity has to stand for that air.
                //
                // It tells the belts apart, which is why it is here. Under a shallow cloud in the dry
                // belt the air is little over half saturated and two fifths of the drizzle is gone
                // before it lands; in the rain belt the air is nearly saturated and nearly all of it
                // arrives. Rain from a deep tower is left out of this: that falls down a column its
                // own downdraught has already saturated, so it reaches the ground.
                //
                // The water that does not arrive goes back into the air as vapour, and the latent
                // heat that making it gave out has to come back out of the air with it. Leaving
                // either of those out makes water, or heat, out of nothing.
                const double rhNow = q / std::max(saturationMix(ta, p0), 1e-9);
                const double gone = fell * (1 - std::exp(-1.2 * std::clamp(1 - rhNow, 0., 1.)));
                fell -= gone;
                q += gone;
                cond -= gone;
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
                // What falls is a depth of water: the part of the air that became drops, times the
                // mass of air that held it, in kg over each square metre, which is mm. The same
                // wetMass as the line that took the water out of the sea, and for the same reason.
                rain.v[at] = float(rain.v[at] * rainFade +
                                   (fell * wetMass * 86400. / dt + convRain.v[at]) * (1 - rainFade));

                // 5d. The heat of the air: the ground warms it from below, the latent heat of every
                //     drop warms it again, the rising cools it, and the whole planet loses heat to
                //     space. 2490 K for each kg/kg is the latent heat of water divided by the heat
                //     that a kilogram of air needs for one kelvin.
                const double fromGround = (tg - ta) * toAir;
                const double latent = 2490 * (cond + deep);
                const double lost = (ta - (tBase - 2)) * coolOff;
                // Air that rises cools and air that sinks warms, but neither belongs here. The layer
                // next to the ground is stirred from below all day: the ground heats its foot, the
                // warm part rises, the cool part falls, and the whole layer is mixed long before any
                // slow rise or fall could change it. Its warmth comes from the ground it touches and
                // from the drops that form in it, and nothing else. The lines below give the rise and
                // the fall to the middle layer, where there is no stirring and where they rule.
                //
                // An earlier form of this line gave the cooling to this layer and kept back most of
                // the warming. That looked right, because it stopped the air over a dry belt standing
                // ten degrees hotter than the sea below it, but rising and falling air balance over a
                // whole planet, so keeping one and not the other took heat out of the world that
                // nothing put back, and the planet settled seventeen degrees too cold.
                ta += fromGround + latent - lost;
                tAir.v[at] = float(std::clamp(ta, 2., 2000.));

                // 5d-ii. The middle of the air. Two things act on it and they nearly cancel:
                //   - every drop that forms in a tall column leaves its latent heat up here, which
                //     warms it by 2 to 5 K in a day over the rain belt;
                //   - the air of the whole planet radiates heat to space and cools by about 1.5 K in
                //     a day, everywhere, day and night alike.
                // Where convection runs, the first wins and the middle warms until the parcel from
                // the ground is no longer warmer than it. CAPE then falls to nothing and the storms
                // stop. Where no convection runs, the second wins, the middle cools, and CAPE builds
                // again. That is the clock of the weather, and it runs in hours, not days.
                double tm = tMid.v[at];
                // The air five kilometres up is about half as dense as the air at the ground, thus the
                // same heat warms it twice as much.
                const double heat = 2490. * (cond + deep) * zLow / std::max(zTop - zLow, 1.) / .55;
                const double tRad = tBase - .0065 * zMid - midDeficit; // where it would sit with no storms
                // Air that sinks is squeezed by the weight above it and warms as it comes down; air
                // that rises expands and cools. This one term is why the deserts of the world lie in
                // two belts near 25 degrees and not anywhere else. The air that rose over the equator
                // has dropped its water there; it travels north and south high up, then comes down
                // again, and on the way down it warms at ten kelvin a kilometre. Warm air five
                // kilometres up over cool ground is a lid: a parcel from the ground cannot get past
                // it, the energy falls to nothing, and no cloud forms. The Sahara, Arabia, the
                // Kalahari, Australia and both Atacama coasts all sit under that lid.
                const double envNow = (ta - tm) / std::max(zMid, 1.);
                tm -= up * (lapseDry - envNow) * dt;
                tm += heat - (tm - tRad) * midCool;
                tMid.v[at] = float(std::clamp(tm, 2., 2000.));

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

    // 7b. The air five kilometres up is flattened along each circle of latitude, quickly near the
    //     equator and hardly at all near the poles.
    //
    //     This is not a smoothing for the look of it. Where the planet turns slowly against the air,
    //     which is everywhere within about 15 degrees of the equator, a warm patch aloft cannot stay
    //     warm: gravity waves spread the heat around the whole tropics in a day or two, far faster
    //     than any storm can build it. The free air of the tropics is therefore almost the same
    //     temperature everywhere, and the measurements show it. This is the weak temperature gradient
    //     (Sobel, Nilsson and Polvani, 2001), and models of tropical convection are built on it.
    //
    //     It is also what keeps the storms honest. Without it a cell that rains warms only itself,
    //     its own energy falls to nothing, and it alone stops; with it the heat of every storm is
    //     shared, thus the whole belt is held close to the line at which convection just barely runs.
    //     That is why a tropical sky is never either empty or solid: it is always on the edge.
    if (!set.banded) {
        const double hold = 1 - std::exp(-dt / (.6 * k::day)); // at the equator
        for (int j = 0; j < ny; ++j) {
            const double lat = latOf(j, ny);
            // How well the waves can flatten this latitude. It goes as the square of the sine of the
            // latitude: at 15 degrees the planet turns a sixteenth as effectively as at 90.
            const double s2 = std::sin(lat) * std::sin(lat);
            const double rate = hold / (1 + 24 * s2);
            if (rate < 1e-4) continue;
            double mean = 0;
            for (int i = 0; i < nx; ++i) mean += tMid.v[size_t(j) * nx + i];
            mean /= nx;
            for (int i = 0; i < nx; ++i) {
                float &v = tMid.v[size_t(j) * nx + i];
                v = float(v + (mean - v) * rate);
            }
        }
    }

    // 7c. How much of each cell the flat cloud really hides.
    //
    //     A cell is 150 km wide. Cloud inside it is never spread evenly: part of the cell is white and
    //     the rest is clear sky, and which part depends on how near the air is to its limit, not on how
    //     much water the cell holds in all. Sundqvist (1978) measured that relation and every weather
    //     model since has used his curve: below about three fifths of the limit there is no cloud at
    //     all, and above that the covered part climbs steeply.
    //
    //     This is what keeps the subtropical oceans clear. The air there is wet in absolute terms,
    //     because the sea under it is warm and feeds it, but it is also warm air, and warm air can
    //     hold far more. Its humidity is two thirds of the limit, thus no cloud. The same amount of
    //     water over a cold sea at 50 degrees north is nearly at the limit, thus solid cloud. Without
    //     this curve a planet wears an even white blanket everywhere the air is not sinking hard.
    if (!set.banded) {
        parallelFor(ny, [&](int from, int to) {
            for (int j = from; j < to; ++j)
                for (int i = 0; i < nx; ++i) {
                    const size_t at = size_t(j) * nx + i;
                    // What decides it is how near the air is to its limit. Air inside a cell is not
                    // all alike: part of it is wetter than the mean and part is drier, and cloud
                    // stands in the wetter part only. The further the mean is from the limit, the
                    // smaller that part is, and below half of the limit there is none of it left.
                    // Sundqvist (1978) measured this curve and every weather model since has used it.
                    const double rh = std::min(air.v[at] / std::max(saturationMix(tAir.v[at], p0), 1e-9), 2.);
                    // Sundqvist uses one minus the root of the gap, which fits a model that carries
                    // the humidity of the air just below the cloud. This model carries the mean over
                    // a layer 1500 m deep, and the top of that layer is always wetter than its mean,
                    // so its numbers never come near the limit and that curve leaves the sky empty.
                    // For a layer mean the straight ramp of Smith (1990) is the right one: it takes
                    // the water inside the cell to be spread evenly between a wet end and a dry one.
                    //
                    // The two numbers of the ramp are pinned by measurement, and they have to be. A
                    // published critical humidity is a number for the air at cloud level, between .5
                    // and .9 depending on the scheme, and this ramp is fed a mean over 1500 m of
                    // depth, which stands well below the humidity at the top of that layer where the
                    // cloud actually is. No published figure can be carried across that gap, so the
                    // ramp is set where it can be checked: against the measured cloud of the Earth.
                    // These two give 0.68 of the planet covered, 0.72 over the sea and 0.57 over the
                    // land, against the 0.67, 0.72 and 0.55 that MODIS reports. See the earth group
                    // in tests/tests.cpp, which prints all three beside the measurements.
                    //
                    // One more thing decides it, and without it the picture is wrong however the two
                    // numbers above are set. Two cells can hold the same water and be a clear
                    // subtropical sky or a sheet of overcast, and what tells them apart is whether
                    // the air is going up or down. Air that sinks warms as it comes down, its limit
                    // climbs away from it and the cell clears; air that rises cools, meets its limit
                    // and goes over. So the foot of the ramp moves with the speed upwards.
                    //
                    // This is what gives the planet a photograph's look. A map of measured cloud is
                    // not evenly grey: a quarter of it is nearly clear and a quarter nearly solid,
                    // with less in between, and the clear quarter sits where the air of the great
                    // highs comes down - over the Sahara, over Australia, off Peru, and over the
                    // middle of a summer continent. A ramp fed humidity alone maps one narrow range
                    // onto another and covers the whole planet in the same half shade, which is the
                    // one thing a photograph of the Earth never shows.
                    const double lift = std::clamp(rise.v[at] / 5e-3, -1., 1.);
                    double c = std::clamp((rh - (.34 - .21 * lift)) / .38, 0., 1.);
                    // A cell with no drops in it has no cloud, however near the limit its air stands.
                    c *= std::clamp(cloud.v[at] / 4e-6, 0., 1.);
                    // The towers bring their own cloud, and the lines above cannot see it: a tall
                    // column takes its water straight out of the air and turns it to rain, so little
                    // of it is ever left lying in the cell as drops. What it leaves instead is the
                    // anvil, the flat sheet of ice that spreads from its top, and a cell that rains
                    // ten millimetres a day from towers is covered in that sheet. Without this line
                    // the rain belt of the equator reads as the clearest place on the planet.
                    c = std::max(c, std::clamp(convRain.v[at] / 10., 0., .95));
                    cover.v[at] = float(std::clamp(c, 0., .985));
                }
        }, 8);
    } else {
        // A giant planet has no ground, no sea and no limit that its gas can pass: its cloud is
        // ammonia and water carried up from far below, and there is always more of it. So the
        // covered part follows the water alone, by the law of Beer and Lambert.
        for (size_t at = 0; at < cover.v.size(); ++at) cover.v[at] = float(coverOf(cloud.v[at]));
    }

    // 8. The filter. The spin needs it most, because the term that makes storms grow works at every
    //    size, and without the filter the smallest waves would win.
    hyperFilter(vort, tmp, tmp2, .01f);
    hyperFilter(divg, tmp, tmp2, .02f);
    hyperFilter(geo, tmp, tmp2, .01f);
    hyperFilter(tAir, tmp, tmp2, .01f);
    hyperFilter(tMid, tmp, tmp2, .01f);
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


// Paints the picture that the planet wears.
//
// Four numbers go into every pixel, and the shader needs all four:
//   how much light the water drops stop  - the low cloud: sheets, fronts, the deck over a cold sea
//   how much light the ice crystals stop - the high cloud: the anvils of storms and the veil they leave
//   how much of the pixel is covered at all
//   how fast the wind there blows east
//
// The first two are optical depths, not shades of grey, and that is the whole difference. Depths add;
// brightness does not. Two thin layers one above the other hide more than either alone and never more
// than everything, and the law that says so is the law at the top of this file. Adding brightness
// instead made every place where a cloud crossed a sheet pure white, which is what wrapped the planet
// in an even blanket with no shape in it.
//
// The third is why there can be holes. The model works on cells 150 km wide, and a cell that is half
// covered must be drawn as half covered, not as half white, or a thin wide deck reads as a solid floor
// over a whole continent. The shader cuts the holes; this number tells it how much to cut.
//
// The fourth carries the fine detail along with the air. Without it the structure the shader adds
// stands still while the field moves under it, and nothing tells the eye "this is a texture" faster.
//
// The picture is finer than the physics: `detail` says how many pixels fall on one cell in each
// direction. The physics gains nothing from more pixels, but a cloud of 40 km cannot be drawn on a
// grid of 150 km cells, thus the picture needs them.
void Weather::paintFine(int nx, int ny) {
    const int cx = cover.nx, cy = cover.ny;
    const double a = set.radius, mass = columnMass();
    const bool anySea = seaMap.v.size() == cover.v.size();
    if (work.size() != size_t(nx) * ny * 4) work.assign(size_t(nx) * ny * 4, 0.f);

    // 1. The sheet: the flat cloud a whole layer of air makes when it is lifted. Each pixel takes the
    //    four cells round it.
    //
    //    The weights are smoothed before use. Straight linear weights on a grid this coarse leave a
    //    lattice of diamonds that the eye finds at once, because the slope of the field jumps at every
    //    cell edge. Smoothing the weight makes the slope match across the edge and the lattice goes.
    //    It is the same quintic step Perlin noise uses, for the same reason.
    parallelFor(ny, [&](int from, int to) {
        for (int j = from; j < to; ++j) {
            const double fy = (j + .5) / detail - .5;
            const int j0 = std::clamp(int(std::floor(fy)), 0, cy - 1);
            const int j1 = std::clamp(j0 + 1, 0, cy - 1);
            const double ry = std::clamp(fy - j0, 0., 1.), ty = ry * ry * (3 - 2 * ry);
            for (int i = 0; i < nx; ++i) {
                const double fx = (i + .5) / detail - .5;
                const int i0 = (int(std::floor(fx)) % cx + cx) % cx, i1 = (i0 + 1) % cx;
                const double rx = fx - std::floor(fx), tx = rx * rx * (3 - 2 * rx);
                const size_t o0 = size_t(j0) * cx, o1 = size_t(j1) * cx;
                auto mix4 = [&](const Field &f) {
                    const double p = f.v[o0 + i0] + (f.v[o0 + i1] - f.v[o0 + i0]) * tx;
                    const double q = f.v[o1 + i0] + (f.v[o1 + i1] - f.v[o1 + i0]) * tx;
                    return p + (q - p) * ty;
                };
                const double part = std::clamp(mix4(cover), 0., 1.);
                const double water = std::max(mix4(cloud), 0.);
                const double sea = anySea ? std::clamp(mix4(seaMap), 0., 1.) : 1.;
                // Drops are smaller over land, where the air carries more dust for the water to gather
                // on, so the same water makes more of them and stops more light (MODIS: 10 to 11
                // micrometres over land, 12 to 13 over the sea).
                const double rEff = (10.5 + 2.4 * sea) * 1e-6;
                // All of the water of the cell stands in its covered part, and nowhere else.
                const double inside = water * mass / std::max(part, .02);
                const size_t at = (size_t(j) * nx + i) * 4;
                work[at + 0] = float(opticalDepth(inside, rEff));
                work[at + 1] = 0;
                work[at + 2] = float(part);
                work[at + 3] = float(mix4(u));
            }
        }
    }, 8);

    // 2. The crowd of single clouds from convect(). Each is painted twice, because a storm is two
    //    clouds in one: the narrow column of drops and rain that feeds it, which is very thick, and the
    //    wide anvil of ice it spreads at its top, which is far thinner. The anvil is most of what a
    //    satellite picture of the tropics shows, and it is ice, not water, so it belongs in the other
    //    layer: ice crystals are large and send light back less strongly than drops, which is why a
    //    cirrus veil is a grey you can see through while a cumulus top is solid white.
    //
    //    The water falls off from the middle to the edge, thus the edge is soft and two that touch run
    //    into one. A young cloud is thin, a full one solid, and one that has rained itself out thin
    //    again: the radius over its life carries all three, so a mass fades from its edge inwards as
    //    it empties.
    const double pxLon = 2 * k::pi / nx, pxLat = k::pi / ny;
    for (const auto &c : puff) {
        if (c.r <= 0) continue;
        const double wide = c.r * kAnvil; // the anvil, which is what is seen
        const double cosLat = std::max(std::cos(double(c.lat)), .02);
        const int j0 = std::clamp(int((k::pi / 2 - c.lat - wide / a) / pxLat), 0, ny - 1);
        const int j1 = std::clamp(int((k::pi / 2 - c.lat + wide / a) / pxLat), 0, ny - 1);
        const int halfX = std::min(nx / 2, int(wide / (a * cosLat) / pxLon) + 1);
        const int mid = int((c.lon / (2 * k::pi) + .5) * nx);
        const double grown = std::clamp(double(c.r) / std::max(double(c.rMax), 1.), 0., 1.);
        // From the water of the air it is drinking to the water it holds up at this moment. A column
        // that lifts air holding 15 g in each kg through a layer of 1838 kg has 27 kg of water in each
        // square metre to work with, but nearly all of that falls out again as rain; measurements of
        // deep convection find 1 to 2 kg still hanging in the cloud, which is the twentieth part.
        const double corePath = std::min(c.water * mass * .05 * grown, 3.);
        const double coreTau = opticalDepth(corePath, 13e-6);
        // The anvil keeps about a fifth as much, in crystals 26 micrometres across. Measured ice cloud
        // carries 230 g in each square metre at that size, which is an optical depth near 13.
        const double iceTau = opticalDepth(std::min(c.water * mass * .01 * grown, .6), 26e-6);
        const double core = 1. / (kAnvil * kAnvil); // where the column ends and the anvil begins
        for (int j = j0; j <= j1; ++j) {
            const double dy = ((k::pi / 2 - (j + .5) * pxLat) - c.lat) * a;
            for (int d = -halfX; d <= halfX; ++d) {
                const int i = ((mid + d) % nx + nx) % nx;
                const double dx = d * pxLon * a * cosLat;
                const double rr = (dx * dx + dy * dy) / std::max(wide * wide, 1.);
                if (rr >= 1) continue;
                // Solid over the column, then thinning across the anvil to nothing at its edge. That
                // edge fades first as the cloud empties, which is why a mass seems to shrink inwards
                // while it rains.
                const double f = rr < core ? 1. : (1 - rr) * (1 - rr) / ((1 - core) * (1 - core));
                const size_t at = (size_t(j) * nx + i) * 4;
                if (rr < core) work[at + 0] += float(coreTau);
                work[at + 1] += float(iceTau * f);
                // A storm covers its own ground, so the cover of the cell has to rise where one
                // stands. The two are joined as two sheets laid down at random: the ground left
                // open is what both of them leave open. Taking the larger of the two instead
                // leaves a hard ring at the edge of every storm, and the shader turns a hard
                // ring into a staircase of square steps.
                work[at + 2] = float(1 - (1 - work[at + 2]) * (1 - f));
            }
        }
    }

    // 3. The four numbers into the four channels of the picture.
    parallelFor(ny, [&](int from, int to) {
        for (int j = from; j < to; ++j)
            for (int i = 0; i < nx; ++i) {
                const size_t at = (size_t(j) * nx + i) * 4;
                pixels[at + 0] = packDepth(work[at + 0]);
                pixels[at + 1] = packDepth(work[at + 1]);
                pixels[at + 2] = uint8_t(std::lround(255 * std::clamp(double(work[at + 2]), 0., 1.)));
                // The wind, to 60 m/s either way. A jet stream reaches the end of that range.
                pixels[at + 3] = uint8_t(
                    std::lround(127.5 + 127.5 * std::clamp(double(work[at + 3]) / 60., -1., 1.)));
            }
    }, 8);
}

// The mass of air in a column of one square metre that carries the water, in kg: about 1838 for the
// Earth. onestep() works it out the same way, and the two must agree, or the picture would show more
// water than the physics carries, or less.
double Weather::columnMass() const {
    const double p0 = 1e5 * set.airDensity;
    return std::max(p0 / (set.gasConstant * std::max(set.meanT, 20.)) * zLow, 1.);
}

double Weather::meanDepth() const {
    const int nx = width(), ny = height();
    if (pixels.size() != size_t(nx) * ny * 4) return 0;
    double sum = 0, weight = 0;
    for (int j = 0; j < ny; ++j) {
        const double c = std::cos(latOf(j, ny));
        for (int i = 0; i < nx; ++i) {
            const size_t at = (size_t(j) * nx + i) * 4;
            const double part = pixels[at + 2] / 255.;
            if (part < .05) continue;
            const double lo = pixels[at] / 255.;
            sum += lo * lo * kDepthMax * c * part;
            weight += c * part;
        }
    }
    return weight > 0 ? sum / weight : 0;
}

// The part of the planet a satellite would count as cloudy. It counts the covered part of every pixel,
// sheet and single clouds together, but only where the cloud is thick enough to be seen at all: a veil
// of optical depth a tenth is under the threshold of any instrument and of the eye. The measured value
// for the Earth is 0.67, of which about 0.55 over land and 0.72 over the sea (MODIS).
double Weather::meanPicture() const {
    const int nx = width(), ny = height();
    if (pixels.size() != size_t(nx) * ny * 4) return 0;
    double sum = 0, area = 0;
    for (int j = 0; j < ny; ++j) {
        const double c = std::cos(latOf(j, ny));
        for (int i = 0; i < nx; ++i) {
            const size_t at = (size_t(j) * nx + i) * 4;
            const double lo = pixels[at] / 255., hi = pixels[at + 1] / 255.;
            const double tau = (lo * lo + hi * hi) * kDepthMax;
            const double seen = std::clamp((tau - .15) / .85, 0., 1.);
            sum += c * (pixels[at + 2] / 255.) * seen * seen * (3 - 2 * seen);
        }
        area += c * nx;
    }
    return area > 0 ? sum / area : 0;
}

void Weather::makeImage() {
    const int nx = cloud.nx * detail, ny = cloud.ny * detail;
    if (!set.banded && detail > 1) {
        if (pixels.size() != size_t(nx) * ny * 4) pixels.assign(size_t(nx) * ny * 4, 0);
        paintFine(nx, ny);
        return;
    }
    makeCoarse();
}

// The picture with one pixel for each cell of the model: the old way. A giant planet uses it, because
// its cloud really is a smooth field of gas and has no single showers in it.
void Weather::makeCoarse() {
    const int nx = cloud.nx, ny = cloud.ny;
    if (pixels.size() != size_t(nx) * ny * 4) pixels.assign(size_t(nx) * ny * 4, 0);
    const double mass = columnMass();
    for (int j = 0; j < ny; ++j) {
        if (set.banded) {
            // A giant planet keeps its bands from its map, thus the model adds only what moves: the
            // vortices and the swirls. Take the mean of the row away and send the rest in the first
            // channel, which is the only one the band part of the shader reads.
            double mean = 0;
            for (int i = 0; i < nx; ++i) mean += coverOf(cloud.v[size_t(j) * nx + i]);
            mean /= nx;
            for (int i = 0; i < nx; ++i) {
                const double e = std::clamp(coverOf(cloud.v[size_t(j) * nx + i]) - mean, -1., 1.);
                pixels[(size_t(j) * nx + i) * 4] = uint8_t(std::lround(127.5 + 127.5 * e));
            }
        } else {
            for (int i = 0; i < nx; ++i) {
                const size_t c = size_t(j) * nx + i, at = c * 4;
                const double part = std::clamp(double(cover.v[c]), 0., 1.);
                const double inside = std::max(double(cloud.v[c]), 0.) * mass / std::max(part, .02);
                pixels[at + 0] = packDepth(opticalDepth(inside, 12.9e-6));
                pixels[at + 1] = 0;
                pixels[at + 2] = uint8_t(std::lround(255 * part));
                pixels[at + 3] = uint8_t(
                    std::lround(127.5 + 127.5 * std::clamp(double(u.v[c]) / 60., -1., 1.)));
            }
        }
    }
}


// ---- The crowd of single clouds --------------------------------------------------------------------
//
// Watching clouds form and go is like watching smoke gather on the wind and blow away after the fire
// is out. Small white masses appear, drift, run into each other and join, break apart again, and the
// small ones fade first. A mass shrinks from its edge as its rain falls, until nothing is left.
//
// None of that comes out of a smooth field of water on a grid. It comes out of counting the clouds.
// The model therefore keeps every convective system as an object of its own, born at a place and a
// moment, with a size, a life and a rain of its own. The large scale model says where and how often
// they may be born; after that each one lives its own life.
//
// How large they are follows a measured law. Cloud areas go as a power law with an exponent near 1.8
// (Cahalan and Joseph 1989; Benner and Curry 1998), thus very many small ones, a few huge ones, and
// no size that is the usual one. How long they last follows from how large they are: a single shower
// of 10 km lasts half an hour, which the Thunderstorm Project measured in 1949, while a mass of 300
// km across lasts most of a day. Both are the same rule, life rising with size.
//
// Why they appear beside each other is the rain itself. Rain falling into dry air cools it, and that
// cold air spreads out along the ground as a dense pool. Where its edge pushes into warm wet air, it
// lifts it, and a new cloud starts there. One cloud thus makes its neighbours; they join into a mass
// while the parent still rains, and when it dies the mass walks on, built of its children. A line of
// storms crosses a continent that way (Rotunno, Klemp and Weisman, 1988).

// One draw from the law of Poisson: how many events happen when `mean` are expected. For a small mean
// it multiplies random numbers until the product falls below e to the minus mean, which is exact. For
// a large one the bell curve is close enough and far faster.
static int poisson(double mean, uint64_t &rng) {
    const auto rand01 = [&rng] {
        rng = rng * 6364136223846793005ull + 1442695040888963407ull;
        return double(rng >> 11) / double(1ull << 53);
    };
    if (mean <= 0) return 0;
    if (mean > 20) {
        // Two uniform numbers give one bell curve value (Box and Muller, 1958).
        const double u = std::max(rand01(), 1e-12), v = rand01();
        const double g = std::sqrt(-2 * std::log(u)) * std::cos(2 * k::pi * v);
        return std::max(0, int(std::lround(mean + g * std::sqrt(mean))));
    }
    const double limit = std::exp(-mean);
    double p = 1;
    int n = 0;
    while ((p *= rand01()) > limit && n < 60) ++n;
    return n;
}

void Weather::convect(double dt) {
    if (set.banded || !ready()) return; // a giant planet has no ground and no showers of this kind
    const int nx = cape.nx, ny = cape.ny;
    const double a = set.radius;
    const double cellLon = 2 * k::pi / nx, cellLat = k::pi / ny;
    const auto rand01 = [this] {
        rng = rng * 6364136223846793005ull + 1442695040888963407ull;
        return double(rng >> 11) / double(1ull << 53);
    };
    // The rain inside the column itself, where it is heaviest: 60 mm a day, which is what radar
    // measures in the core of a mesoscale system over the tropics.
    const double inside = 60. / 86400.;
    // What the model keeps for each cloud is the column, the part that rains. What you see from above
    // is the anvil: the flat sheet of ice that spreads out at the top where the column meets the
    // tropopause and can rise no further. An anvil is about three times as wide as the column that
    // feeds it, and it is most of what a satellite picture of the tropics shows.
    //
    // The smallest column is therefore set by the picture: one whose anvil would be smaller than a
    // pixel can only waste water that a larger one should carry. The largest is a whole storm system.
    const double smallest = std::max(a * 2 * k::pi / (cloud.nx * detail) * .55 / kAnvil, 8e3);
    const double largest = std::max(a * .035, 3e4); // 220 km on the Earth: a whole storm system
    std::vector<Puff> born;
    // How many clouds the model may carry. A finer grid resolves smaller ones, thus it needs more.
    const int limit = std::min(40000, nx * ny / 2);

    // ---- 1. Every cloud that exists grows, drifts, rains and dies.
    double flash = 0;
    for (size_t n = 0; n < puff.size();) {
        Puff &c = puff[n];
        c.age += float(dt);
        if (c.age >= c.life) { // it has rained itself out
            c = puff.back();
            puff.pop_back();
            continue;
        }
        const double t = c.age / c.life;
        // The shape of a life. A cloud builds quickly and fades slowly: the square root rises fast at
        // the start, and the other factor lets go gently at the end. A small cloud runs through the
        // whole of this in half an hour, a large one over most of a day, thus the small ones are the
        // ones that come and go while you watch.
        const double shape = std::sqrt(t) * std::pow(1 - t, .8) / .46;
        c.r = float(c.rMax * std::clamp(shape, 0., 1.));
        // The rain comes later than the cloud: the drops must first grow large enough to fall. It is
        // the rain that empties the cloud, which is why a mass shrinks from its edge while it pours.
        c.rain = float(45. * std::clamp(std::sin(k::pi * std::pow(t, 1.4)), 0., 1.));

        // Where the wind carries it. The wind comes from the cell it stands in.
        const int i = std::clamp(int((c.lon / (2 * k::pi) + .5) * nx), 0, nx - 1);
        const int j = std::clamp(int((k::pi / 2 - c.lat) / k::pi * ny), 0, ny - 1);
        const size_t at = size_t(j) * nx + i;
        const double cosLat = std::max(std::cos(double(c.lat)), .02);
        c.lon += float(u.v[at] / (a * cosLat) * dt);
        c.lat += float(w.v[at] / a * dt);
        if (c.lat > k::pi / 2) { c.lat = float(k::pi - c.lat); c.lon += float(k::pi); }
        if (c.lat < -k::pi / 2) { c.lat = float(-k::pi - c.lat); c.lon += float(k::pi); }
        c.lon -= float(std::floor(c.lon / (2 * k::pi) + .5) * 2 * k::pi);

        // Lightning. The rate climbs with the fifth power of the height of the top over land and with
        // under the second power over the sea, which is why half of all the lightning of the Earth
        // falls on a twentieth of its surface (Price and Rind, 1992). The formula is for a storm of
        // about 10 km across, thus a wider one counts for more.
        if (c.rain > 5) {
            const double H = c.top / 1000.;
            const double perStorm = seaMap.v[at] > .5 ? 6.4e-4 * std::pow(H, 1.73)
                                                      : 3.44e-5 * std::pow(H, 4.9);
            // The formula is for one storm about 10 km across. A wide cloud holds more of them, but
            // not in proportion to the whole of it: most of what you see from above is the anvil,
            // the flat sheet of ice that spreads out at the top, and no lightning is made there. The
            // part that makes it is the column underneath, about a seventh of the area.
            flash += perStorm * (c.r * c.r * .15) / (1e4 * 1e4);
        }

        // A raining cloud lifts the warm air at the edge of its cold pool and starts a new cloud
        // there. This is how one shower becomes a line of them, and how a mass holds together for
        // hours although no single cloud in it lasts longer than one.
        if (c.rain > 20 && c.r > smallest * 1.5 && int(puff.size() + born.size()) < limit &&
            rand01() < dt / 5400. * std::clamp(cape.v[at] / 1200., 0., 2.)) {
            Puff kid = c;
            // Just outside the edge, on the side the wind blows to: that is where the pool is thickest.
            const double ang = std::atan2(w.v[at], std::max(1e-6f, u.v[at])) + (rand01() - .5) * 1.4;
            const double away = c.r * (1.05 + .5 * rand01());
            kid.lon = float(c.lon + away * std::cos(ang) / (a * cosLat));
            kid.lat = float(std::clamp(c.lat + away * std::sin(ang) / a, -1.55, 1.55));
            kid.age = 0;
            kid.rain = 0;
            kid.rMax = float(std::clamp(c.rMax * (.5 + .55 * rand01()), smallest, largest));
            kid.life = float(std::clamp(3600. * std::pow(kid.rMax / 3e4, .8), 1800., 43200.));
            kid.r = 0;
            born.push_back(kid);
        }
        ++n;
    }
    flashRate = flash;

    // ---- 2. New clouds, where the tall columns are running.
    //
    // The number is not a choice. The large scale model says how much rain the columns of this cell
    // must deliver in this step; one system of radius R delivers its own rain over its own life; the
    // first divided by the second is how many must be born. The count is then drawn from the law of
    // Poisson, because clouds stand at random and do not queue.
    for (int j = 0; j < ny && int(puff.size() + born.size()) < limit; ++j) {
        const double lat = latOf(j, ny), cosLat = std::max(std::cos(lat), .02);
        const double area = (a * cellLat) * (a * cellLon * cosLat); // m2 of one cell
        for (int i = 0; i < nx; ++i) {
            const size_t at = size_t(j) * nx + i;
            const double rainHere = convRain.v[at];
            if (rainHere < .05) continue;
            const double owed = rainHere / 86400. * area * dt; // kg of water this cell must deliver
            // The size of the next one. A power law of exponent 1.8 on the area, drawn straight: most
            // are near the smallest, a few are very large, and no size is the usual one.
            const double U = std::min(rand01(), .999999);
            double R = smallest * std::pow(1 - U, -1.25);
            R = std::clamp(R, smallest, largest);
            const double life = std::clamp(3600. * std::pow(R / 3e4, .8), 1800., 43200.);
            const double holds = k::pi * R * R * life * inside;  // kg that one of them delivers
            const int n = poisson(owed / std::max(holds, 1.), rng);
            for (int m = 0; m < n && int(puff.size() + born.size()) < limit; ++m) {
                Puff c;
                c.lon = float(lonOf(i, nx) + (rand01() - .5) * cellLon);
                c.lat = float(std::clamp(lat + (rand01() - .5) * cellLat, -1.55, 1.55));
                c.rMax = float(R);
                c.life = float(life);
                c.age = 0;
                c.r = 0;
                // How high its top stands. With plenty of energy it reaches the tropopause and spreads
                // into an anvil; with little it stops far below. The height is what makes lightning.
                c.top = float(zTop * std::clamp(.42 + .58 * cape.v[at] / 2000., .3, 1.15));
                c.water = float(air.v[at]);
                puff.push_back(c);
            }
        }
    }
    for (const auto &c : born) puff.push_back(c);
}

double Weather::meanCape(double latFrom, double latTo) const {
    if (!ready()) return 0;
    double sum = 0, area = 0;
    for (int j = 0; j < cape.ny; ++j) {
        const double lat = latOf(j, cape.ny) * 180 / k::pi;
        if (lat < latFrom || lat > latTo) continue;
        const double c = std::cos(latOf(j, cape.ny));
        for (int i = 0; i < cape.nx; ++i) sum += c * cape.v[size_t(j) * cape.nx + i];
        area += c * cape.nx;
    }
    return area > 0 ? sum / area : 0;
}

double Weather::widestCloud() const {
    double r = 0;
    for (const auto &c : puff) r = std::max(r, double(c.r));
    return r;
}

double Weather::flashes() const { return flashRate; }

double Weather::strongestStorm() const {
    double best = 0;
    if (!ready()) return 0;
    for (size_t n = 0; n < u.v.size(); ++n)
        best = std::max(best, std::sqrt(double(u.v[n]) * u.v[n] + double(w.v[n]) * w.v[n]));
    return best;
}

int Weather::storms() const {
    int n = 0;
    for (const auto &c : puff) n += c.spin > 0;
    return n;
}

double Weather::measuredRain(double lon, double lat) const {
    if (!set.climate || !set.climate->ready()) return -1;
    return set.climate->rainfall(lon, lat, year);
}

double Weather::meanCloud() const {
    if (!ready()) return 0;
    double sum = 0, area = 0;
    for (int j = 0; j < cloud.ny; ++j) {
        const double c = std::cos(latOf(j, cloud.ny));
        for (int i = 0; i < cloud.nx; ++i) sum += c * cover.v[size_t(j) * cloud.nx + i];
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

// The mean of a field over the whole planet, weighted by area: a row near a pole holds fewer square
// kilometres than a row at the equator, thus each row counts by the cosine of its latitude.
static double areaMean(const Field &f) {
    if (f.nx <= 0 || f.ny <= 0) return 0;
    double sum = 0, area = 0;
    for (int j = 0; j < f.ny; ++j) {
        const double c = std::cos(latOf(j, f.ny));
        for (int i = 0; i < f.nx; ++i) sum += c * f.v[size_t(j) * f.nx + i];
        area += c * f.nx;
    }
    return area > 0 ? sum / area : 0;
}

// The mean temperature of the ground and of the sea. Together with meanAir() this is the pair that
// says whether the planet as a whole has settled too cold or too warm.
double Weather::meanGround() const {
    return ready() ? areaMean(tGround) : 0;
}

double Weather::meanAir() const {
    return ready() ? areaMean(tAir) : 0;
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
            sum += cover.v[at] * c;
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
            sum += cover.v[size_t(j) * cloud.nx + i] * c;
            weight += c;
        }
    }
    return weight > 0 ? sum / weight : 0;
}

// The mean rain between two latitudes, weighted by the area that each cell covers.
// The mean rain between two latitudes in degrees. The two are signed: -30 to -10 is the south and
// 10 to 30 the north, and in July they are not the same, because the sun stands over the north.
double Weather::rainBetween(double latFrom, double latTo) const {
    double sum = 0, weight = 0;
    for (int j = 0; j < rain.ny; ++j) {
        const double lat = latOf(j, rain.ny), deg = lat * 180 / k::pi;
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
            sum += cover.v[at];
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
// Warm ground lifts the air above it. The test of that rule must be made over the sea and nowhere
// else. Over land it does not hold, and the Earth itself is the counter-example: the hottest ground
// between the tropics is the Sahara, where the air comes down and not up. A desert is hot because
// the air above it sinks, which clears the sky and lets the sun through, and it stays a desert for
// the same reason. Over water there is no such knot: the warm pool of the west Pacific lifts its
// air and the cold tongue of the east holds its air down, which is the rule in its clean form.
double Weather::warmRise() const {
    const int nx = tGround.nx, ny = tGround.ny;
    const bool anySea = seaMap.v.size() == tGround.v.size();
    auto atSea = [&](size_t at) { return !anySea || seaMap.v[at] > .6f; };
    std::vector<float> warm;
    for (int j = 0; j < ny; ++j) {
        if (std::fabs(latOf(j, ny)) > .7) continue;
        for (int i = 0; i < nx; ++i)
            if (atSea(size_t(j) * nx + i)) warm.push_back(tGround.v[size_t(j) * nx + i]);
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
            if (!atSea(at)) continue;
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

// The measured climate of the Earth, loaded once. A failed load gives an empty pointer, and the model
// then works out its own sea temperature from the sun, as it does for every other planet.
std::shared_ptr<const EarthClimate> earthClimate() {
    static std::mutex lock;
    static std::shared_ptr<const EarthClimate> made;
    static bool tried = false;
    std::lock_guard<std::mutex> hold(lock);
    if (!tried) {
        tried = true;
        auto c = std::make_shared<EarthClimate>();
        if (c->load(findPath("data"))) made = c;
    }
    return made;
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
    // Only the Earth has measurements of its own sea. They are loaded once and shared by every frame.
    if (name == "Earth") a.climate = earthClimate();
    return a;
}

} // namespace qc
