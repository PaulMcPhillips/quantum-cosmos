#include "weather.h"
#include "../core/constants.h"
#include <algorithm>
#include <cmath>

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

void SpherePoisson::prepare(int w, int h, double r) {
    nx = w;
    ny = h;
    radius = r;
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
        const double eps = m == 0 ? 1e-6 / (dphi * dphi) : 0;
        double prev = 0; // the factor of Thomas of the row above
        for (int j = 0; j < ny; ++j) {
            const double c = std::sin((j + .5) * dphi);
            const double diag = -(above[j] + below[j] + cm / (c * c)) - eps;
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

    solver.prepare(nx, ny, s.radius);
    vort.make(nx, ny);
    psi.make(nx, ny);
    air.make(nx, ny);
    cloud.make(nx, ny);
    u.make(nx, ny);
    w.make(nx, ny);
    tmp.make(nx, ny);
    tmp2.make(nx, ny);
    tmp3.make(nx, ny);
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

    // 2. The stream function, then the wind. A stream function cannot press air together, thus the
    //    wind that comes from it is the part of the flow that only turns.
    solver.solve(vort.v, psi.v);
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
            // u = -d(psi)/dy and v = +d(psi)/dx. Row j - 1 is the row to the north.
            const double ue = -(psi.at(i, j - 1) - psi.at(i, j + 1)) / (2 * a * dphi);
            double vn = (psi.at(i + 1, j) - psi.at(i - 1, j)) / (2 * a * c * dlam);
            // Near the pole the cells are very narrow, and 1 / cos makes the wind to the north large.
            // The limit here is the same step that every model takes at the poles.
            vn = std::clamp(vn, -3 * jet - 20., 3 * jet + 20.);
            u.v[at] = float(ue + uBar);
            w.v[at] = float(vn + vBar);
        }
    }

    // 3. Where the air comes together it must rise, and where it spreads out it must sink. This is the
    //    field that lifts the water up to the height at which it becomes cloud.
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny), c = std::cos(lat);
        const double cn = std::cos(latOf(j - 1, ny)), cs = std::cos(latOf(j + 1, ny));
        for (int i = 0; i < nx; ++i) {
            const double dudx = (u.at(i + 1, j) - u.at(i - 1, j)) / (2 * a * c * dlam);
            const double dvdy = (w.at(i, j - 1) * cn - w.at(i, j + 1) * cs) / (2 * a * c * dphi);
            tmp2.v[size_t(j) * nx + i] = float(dudx + dvdy);
        }
    }

    // 4. Move the spin, the water vapour and the cloud with the wind. Each cell looks back along the
    //    wind and takes what was there. This step is stable for any length of time step, which is the
    //    reason why the model can take half an hour at once.
    parallelFor(ny, [&](int from, int to) {
        for (int j = from; j < to; ++j) {
            const double c = std::max(std::cos(latOf(j, ny)), 1e-3);
            for (int i = 0; i < nx; ++i) {
                const size_t at = size_t(j) * nx + i;
                const float di = float(std::clamp(-u.v[at] * dt / (a * c * dlam), -nx * .25, nx * .25));
                const float dj = float(std::clamp(w.v[at] * dt / (a * dphi), -ny * .25, ny * .25));
                const float x = i + di, y = j + dj;
                tmp.v[at] = vort.sample(x, y);
                tmp3.v[at] = cloud.sample(x, y);
                psi.v[at] = air.sample(x, y); // the stream function is free again and holds the vapour
            }
        }
    }, 8);
    vort.v.swap(tmp.v);
    cloud.v.swap(tmp3.v);
    air.v.swap(psi.v);

    // 5. Water and spin. Everything in this loop happens inside one cell. The values that are the same
    //    in every cell stand here, outside the loop: the exponential function is slow.
    const double diurnal = 2 + 14 * (1 - set.water); // dry ground becomes much hotter at noon than sea
    const double sunSin = std::sin(sunLat), sunCos = std::cos(sunLat);
    const double cosSun = std::cos(sunLon), sinSun = std::sin(sunLon);
    const double rainKeep = std::exp(-1e-3 * dt);                   // part of the rain that stays
    const double dryUp = 1 - std::exp(-(1 / 10800. + 1 / 172800.) * dt); // cloud that sinks
    const double dryFlat = 1 - std::exp(-dt / 172800.);                  // cloud that stays
    parallelFor(ny, [&](int from, int to) {
        for (int j = from; j < to; ++j) {
            const double lat = latOf(j, ny), sinLat = std::sin(lat), cosLat = std::cos(lat);
            const double f = 2 * set.spin * sinLat, beta = 2 * set.spin * cosLat / a;
            double grow = eadyRate(set, lat); // the rate at which a storm grows
            if (set.banded) {
                // A giant planet is almost as warm at the pole as at the equator, thus the storms do not
                // come from that difference. They come from the jets: a jet whose curve bends more than the
                // planet turns is unstable (the criterion of Rayleigh and Kuo). Jupiter sits at this limit,
                // which is the reason for its many vortices.
                const double bend = jet * 4 * cells * cells / (a * a) * std::fabs(std::sin(2 * cells * lat));
                grow = bend > beta ? .08 * jet * 2 * cells / a : 0;
            }
            const double zmax = std::max(1.2 * std::fabs(f), 2e-5); // the air cannot turn faster than this
            const double tBase = set.meanT - set.poleDrop * sinLat * sinLat;
            // Friction at the ground. The wind in the lowest layer turns inwards in a storm and lifts the
            // air in its middle (Ekman). The air above is then pulled apart and turns slower: a storm on
            // the Earth loses its spin in about four days. A giant planet has no ground, thus its vortices
            // live much longer, and that is the reason why the Great Red Spot is older than the telescope.
            const double layer = std::sqrt(2 * 10. / std::max(std::fabs(f), lowF)); // m
            const double drag = set.banded ? dt / (10 * k::day) : std::fabs(f) * layer / (2 * 8000.) * dt;
            const double pump = set.banded ? 0 : (f > 0 ? 1 : -1) * layer / 2; // m/s of lift for each 1/s of spin
            for (int i = 0; i < nx; ++i) {
                const size_t at = size_t(j) * nx + i;
                const double div = tmp2.v[at];
                double q = air.v[at], cw = cloud.v[at], z = vort.v[at];

                // 5a. The temperature of the ground: the mean of this latitude and the height of the star.
                //     cos(longitude - sun) comes from the two tables, thus the loop needs no cosine.
                const double zen = sinLat * sunSin + cosLat * sunCos * (cosLon[i] * cosSun + sinLon[i] * sinSun);
                const double ts = tBase + diurnal * (std::max(zen, 0.) - .25);

                // 5b. Water leaves a sea or wet ground. The flux is rho C |V| (qs - q) for each square
                //     metre; divided by the mass of the column of air it becomes a rate for q. Ice gives
                //     almost no vapour, and that is the reason why the poles of the Earth are a desert.
                if (set.water > 0 && !set.banded) {
                    const double speed = std::sqrt(double(u.v[at]) * u.v[at] + double(w.v[at]) * w.v[at]) + 2;
                    const double open = std::clamp((ts - 258.) / 15., .06, 1.); // not frozen
                    q += 1.2e-3 * speed * (saturationMix(ts, p0) - q) * set.water * open / 2000. * dt;
                }

                // 5c. Cloud. Air that rises carries its water up with it, and air that is higher can hold
                //     less water: the amount falls to 1/e in every 2.5 km. The difference stays behind as
                //     drops, thus the rain of the Earth falls where the air rises: at the equator, where
                //     the trade winds meet, and in the storms. Air that sinks becomes warmer and the cloud
                //     in it goes away again, and that is the reason why the deserts lie under the sinking
                //     part of the cells of wind.
                const double rise = std::max(0., -div * 3000. + pump * z); // m/s upwards
                double cond;
                if (set.banded) {
                    // A giant planet has no ground and no sea, but its gas carries ammonia and water up
                    // from far below, thus the supply never ends: cloud forms wherever the gas rises.
                    // 2e-4 kg/kg is the amount of ammonia that Galileo measured in the air of Jupiter.
                    cond = rise * 2e-4 / 2500. * dt;
                } else {
                    const double qs = saturationMix(ts - 9.75, p0 * .83); // at the base of the cloud
                    cond = rise * std::min(q, qs) / 2500. * dt;
                    q -= cond;
                    // Air that sinks brings dry air from high above down with it. This is the reason why
                    // the air over a desert stays dry although the sea is not far away.
                    if (div > 0) q -= q * std::min(.5, div * 3. * dt);
                }
                cw += cond;
                // Rain: drops that are large enough fall out (Kessler, 1969). The exact answer of that
                // equation keeps the step stable, also with a step of half an hour.
                if (cw > 1.5e-4) cw = 1.5e-4 + (cw - 1.5e-4) * rainKeep;
                // Cloud that sinks evaporates in about three hours. Cloud that stays where it is needs a
                // day, because the air around it is almost saturated.
                const double back = cw * (div > 0 ? dryUp : dryFlat);
                cw -= back;
                if (!set.banded) q += back;

                // 5d. The spin of the air:
                //   - a wind to the north carries the spin of the planet with it (the beta term). This is
                //     the reason why storms travel and why they make long waves.
                //   - air that comes together is pressed up and turns faster, as a skater who pulls the
                //     arms in. This term makes a storm out of a shower.
                //   - the growth above feeds the storms, and it stops when the air turns as fast as the
                //     planet does.
                //   - friction at the ground takes the spin away again (see above).
                z -= w.v[at] * beta * dt;
                z -= (z + f) * div * dt;
                const double head = std::max(0., 1 - std::fabs(z) / zmax);
                const double kick = zmax * grow * head * dt;
                z += z * grow * head * dt;
                z += (double(hash64(tick * 7919 + at) >> 11) * 0x1.0p-53 - .5) * kick * 8;
                z -= z * drag;

                air.v[at] = float(std::max(q, 0.));
                cloud.v[at] = float(std::clamp(cw, 0., 5e-3));
                vort.v[at] = float(std::clamp(z, -4 * zmax, 4 * zmax));
            }
        }
    }, 8);

    // 6. The filter. The spin needs it most, because the term that makes storms grow works at every
    //    size, and without the filter the smallest waves would win.
    hyperFilter(vort, tmp, tmp2, .01f);
    hyperFilter(cloud, tmp, tmp2, .004f);
    for (auto &c : cloud.v) c = std::max(c, 0.f);
    ++tick;
    clock += dt;
}

// The part of a cell that cloud hides. A cell of this map is 150 km wide and the cloud inside it is
// never flat, thus the part grows fast while the cloud is thin and then slowly. The number 5e-5 kg/kg
// is chosen so that the model gives a mean near the measured mean of the Earth, about 0.6.
static double coverOf(float water) { return water / (water + 6e-5f); }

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
};

static const AirFacts *factsFor(const std::string &name) {
    static const AirFacts t[] = {
        {"Venus", 10, 100, 188, 0, .55f, true, 243},  // the air turns 60 times faster than the planet
        {"Earth", 45, 0, 287, .71, 1, false, 0},      //
        {"Mars", 60, 0, 189, .02, .5f, false, 0},     // thin air, but it carries clouds of water ice
        {"Jupiter", 3, 100, 3745, 0, 1, true, 0},     //
        {"Saturn", 3, 400, 3892, 0, 1, true, 0},      // the fastest wind of all the planets
        {"Uranus", 2, 200, 3615, 0, 1, true, 0},      //
        {"Neptune", 2, 300, 3615, 0, 1, true, 0},     // the fastest wind of all: 400 m/s
        {"Titan", 3, 20, 290, 0, .8f, true, 15.95},   // it always shows the same side to Saturn
    };
    for (auto &f : t)
        if (name == f.name) return &f;
    return nullptr;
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
    return a;
}

} // namespace qc
