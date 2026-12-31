#include "bands.h"
#include <algorithm>
#include <cmath>

namespace qc {

// How much of the ground the cloud of a cell hides, 0 to 1. Light that goes through cloud falls away by a
// constant part for each metre it travels (Beer and Lambert), thus the cover climbs quickly at first and
// then flattens.
static double coverOf(float water) { return 1 - std::exp(-water / 2.5e-5f); }

void BandedAir::reset(const AirSetup &s, int nx, int ny, const std::atomic<bool> *stop) {
    set = s;
    tick = 0;
    helmDt = 0;
    // The speed of the wind. A planet with a measured value (Jupiter, Saturn) brings it with it; for all
    // others the thermal wind gives the jet at the top, and the wind lower down is about a quarter.
    const double top = s.jetSpeed > 0 ? s.jetSpeed : thermalWind(s);
    jet = std::clamp(s.jetSpeed > 0 ? top : top * .25, 2., 150.);
    // How many bands of wind fit on this planet. The scale of Rhines is the widest wave that a turning
    // fluid allows, thus the way from the equator to the pole divided by it gives the number of cells in
    // each half of the planet: 3 for Neptune, 4 for Saturn, 8 for Jupiter.
    const double L = rhinesScale(top, s.spin, s.radius);
    cells = std::clamp(int(std::ceil(k::pi * s.radius / (2 * L))), 1, 16);
    // The gravity wave of the layer and its height. The height is the scale height of the gas, R T / g:
    // 27 km for Jupiter.
    wave = std::clamp(.18 * std::sqrt(s.gasConstant * s.meanT), 8., 400.);
    scaleH = std::clamp(s.gasConstant * s.meanT / std::max(s.gravity, .1), 1000., 60000.);

    solver.prepare(nx, ny, s.radius);
    for (Field *f : {&vort, &divg, &psi, &chi, &geo, &warm, &cloud, &u, &v, &tmp, &tmp2}) f->make(nx, ny);
    rhs.assign(size_t(nx) * ny, 0.f);

    // The start: cloud where the gas rises between two bands, broken into waves that lean with the wind.
    const uint64_t seed = uint64_t(s.seed * 1000) + 7;
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny);
        const double rise = std::max(0., std::cos(2 * cells * lat));
        const double belt = .08 + .66 * std::pow(rise, .45);
        for (int i = 0; i < nx; ++i) {
            const double lon = lonOf(i, nx);
            const double wavy = .42 * std::sin(4 * lon + 3.1 * lat + s.seed) +
                                .30 * std::sin(7 * lon - 5.0 * lat + 2.1 * s.seed) +
                                .22 * std::sin(11 * lon + 8.0 * lat);
            const double cover = std::clamp(belt * (1 + wavy) + .04 * wavy, .004, .93);
            const size_t at = size_t(j) * nx + i;
            cloud.v[at] = float(6e-5 * cover / (1 - cover));
            warm.v[at] = float(s.meanT - s.poleDrop * std::sin(lat) * std::sin(lat));
        }
    }
    addNoise(cloud, tmp, seed, 5e-5f, 4); // noise on two scales breaks the waves into single vortices
    addNoise(cloud, tmp, seed + 17, 3e-5f, 2);
    addNoise(vort, tmp, seed + 991, 6e-5f, 2);
    for (float &c : cloud.v) c = std::max(c, 0.f);
    // Nine days before the first picture: a vortex doubles in about a day.
    for (int n = 0; n < 432 && !(stop && *stop); ++n) step(1800);
}

// The longest waves of the planet go round it in one of its days. This model takes simple steps forward, and
// such a step must be short against the day, or these waves grow without an end. Half an hour is just short
// enough for Jupiter, which turns in 10 hours. When the user lets a giant turn faster, the step has some
// parts.
void BandedAir::step(double seconds) {
    const int parts = std::clamp(int(std::ceil(seconds * set.spin / .32)), 1, 24);
    for (int n = 0; n < parts; ++n) advance(seconds / parts);
}

void BandedAir::advance(double dt) {
    const int nx = vort.nx, ny = vort.ny;
    const double a = set.radius, dphi = k::pi / ny, dlam = 2 * k::pi / nx, c2 = wave * wave;
    if (std::fabs(dt - helmDt) > helmDt * .01) { // the half-implicit step needs a solver for this dt
        helmDt = dt;
        helmer.prepare(nx, ny, a, 1 / (dt * dt * c2));
    }

    // 1. Take the mean of each circle of latitude out of the spin. The mean wind is the pattern of bands
    //    below, which comes from measurements; the model adds the vortices on top of it. Without this
    //    step the two would count the same wind twice.
    for (int j = 0; j < ny; ++j) {
        double row = 0;
        for (int i = 0; i < nx; ++i) row += vort.v[size_t(j) * nx + i];
        const float mean = float(row / nx);
        for (int i = 0; i < nx; ++i) vort.v[size_t(j) * nx + i] -= mean;
    }

    // 2. The wind. A flow on a sphere is always the sum of a part that only turns and a part that only
    //    spreads out (Helmholtz). Each part comes from one equation of Poisson.
    solver.solve(vort.v, psi.v);
    solver.solve(divg.v, chi.v);
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny), c = std::cos(lat);
        const double uBar = -jet * std::sin(2 * cells * std::fabs(lat)); // the bands
        const double vBar = -jet * .18 * std::sin(2 * cells * lat);
        for (int i = 0; i < nx; ++i) {
            const size_t at = size_t(j) * nx + i;
            const double ue = -(psi.at(i, j - 1) - psi.at(i, j + 1)) / (2 * a * dphi) +
                              (chi.at(i + 1, j) - chi.at(i - 1, j)) / (2 * a * c * dlam);
            const double vn = (psi.at(i + 1, j) - psi.at(i - 1, j)) / (2 * a * c * dlam) +
                              (chi.at(i, j - 1) - chi.at(i, j + 1)) / (2 * a * dphi);
            u.v[at] = float(ue + uBar);
            v.v[at] = float(std::clamp(vn, -3 * jet - 20., 3 * jet + 20.) + vBar);
        }
    }

    // 3. Move everything with the wind: each cell looks back and takes what was there.
    Field *fields[5] = {&vort, &divg, &geo, &warm, &cloud};
    for (auto &m : moved) m.resize(vort.v.size());
    parallelFor(
        ny,
        [&](int from, int to) {
            for (int j = from; j < to; ++j) {
                const double c = std::max(std::cos(latOf(j, ny)), 1e-3);
                for (int i = 0; i < nx; ++i) {
                    const size_t at = size_t(j) * nx + i;
                    const float x =
                        i + float(std::clamp(-u.v[at] * dt / (a * c * dlam), -nx * .25, nx * .25));
                    const float y = j + float(std::clamp(v.v[at] * dt / (a * dphi), -ny * .25, ny * .25));
                    for (int f = 0; f < 5; ++f) moved[f][at] = fields[f]->sample(x, y);
                }
            }
        },
        8);
    for (int f = 0; f < 5; ++f) fields[f]->v.swap(moved[f]);

    // 4. Heat, cloud and spin inside each cell.
    const double toBase = 1 - std::exp(-dt / (1.1 * k::day)); // warm gas from below
    const double toSpace = 1 - std::exp(-dt / (16 * k::day)); // heat that the layer loses to space
    const double geoKeep = std::exp(-dt / (4 * k::day)), rainKeep = std::exp(-1e-3 * dt);
    const double drag = dt / (10 * k::day);
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny), sinLat = std::sin(lat);
        const double f = 2 * set.spin * sinLat, beta = 2 * set.spin * std::cos(lat) / a;
        const double zmax = std::max(1.2 * std::fabs(f), 2e-5);
        const double base = set.meanT + set.poleDrop * (1. / 3 - sinLat * sinLat);
        for (int i = 0; i < nx; ++i) {
            const size_t at = size_t(j) * nx + i;
            // The gas rises where it flows together: -height times the spreading.
            const double up = std::clamp(-scaleH * divg.v[at], -.5, .5);
            double cw = cloud.v[at], z = vort.v[at], t = warm.v[at];
            // Cloud. The gas carries ammonia and water up from far below, thus the supply never ends and
            // cloud forms wherever the gas rises. 2e-4 kg/kg is the ammonia that Galileo measured in the
            // air of Jupiter. Large drops fall out again (Kessler, 1969), and the rest goes in about six
            // hours, or faster where the gas sinks.
            const double made = std::max(0., up) * 2e-4 / 2500 * dt;
            cw += made;
            const double hold = 4.35e-5 * std::sqrt(std::clamp(coverOf(float(cw)), .05, 1.));
            if (cw > hold) cw = hold + (cw - hold) * rainKeep;
            cw *= std::exp(-(std::max(0., -up) / 2000 + 1 / 21600.) * dt);
            // Heat. A warm layer expands, and its geopotential falls (Gill, 1980).
            const double gain = (base - t) * toBase + 2490 * made - (t - (base - 2)) * toSpace;
            warm.v[at] = float(std::clamp(t + gain, 2., 2000.));
            geo.v[at] = float(geo.v[at] * geoKeep - c2 * gain / set.meanT);
            // Spin: a wind to the north carries the spin of the planet with it, and gas that flows
            // together turns faster, as a skater who pulls the arms in.
            z -= v.v[at] * beta * dt;
            z -= (z + f) * divg.v[at] * dt;
            z -= z * drag;
            vort.v[at] = float(std::clamp(z, -4 * zmax, 4 * zmax));
            cloud.v[at] = float(std::clamp(cw, 0., 5e-3));
        }
    }

    // 5. The vortices. A jet is unstable where its bend is stronger than the change of the spin of the
    //    planet with the latitude (Rayleigh and Kuo). There the vortices grow.
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny);
        const double f = 2 * set.spin * std::sin(lat), beta = 2 * set.spin * std::cos(lat) / a;
        const double zmax = std::max(1.2 * std::fabs(f), 2e-5);
        const double bend = jet * 4 * cells * cells / (a * a) * std::fabs(std::sin(2 * cells * lat));
        const double grow = bend > beta ? .08 * jet * 2 * cells / a : 0;
        if (grow <= 0) continue;
        for (int i = 0; i < nx; ++i) {
            const size_t at = size_t(j) * nx + i;
            double z = vort.v[at];
            const double head = std::max(0., 1 - std::fabs(z) / zmax); // the growth stops at zmax
            z += z * grow * head * dt;
            // A small push, only to start a vortex: the model needs some unevenness to grow upon.
            z += (double(hash64(tick * 7919 + at) >> 11) * 0x1.0p-53 - .5) * zmax * grow * head * dt;
            vort.v[at] = float(std::clamp(z, -4 * zmax, 4 * zmax));
        }
    }

    // 6. The spreading, half implicit. A gravity wave crosses a cell in a few minutes, thus an open step
    //    of half an hour would blow up. With the geopotential of the end of the step, the pair becomes
    //    one equation of Helmholtz, and the step is stable.
    laplaceSphere(geo, psi, a);
    const double eps = 1 - std::exp(-dt / (1.2 * k::day)); // friction on the spreading flow
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny);
        const double f = 2 * set.spin * std::sin(lat), beta = 2 * set.spin * std::cos(lat) / a;
        const double uBar = -jet * std::sin(2 * cells * std::fabs(lat));
        for (int i = 0; i < nx; ++i) {
            const size_t at = size_t(j) * nx + i;
            // Only the vortices may change the spreading. The bands are the steady state of the planet,
            // and they would feed a spreading that never stops.
            const double star =
                divg.v[at] + dt * (f * vort.v[at] - beta * (u.v[at] - uBar)) - divg.v[at] * eps;
            rhs[at] = float((dt * psi.v[at] - star) / (dt * dt * c2));
        }
    }
    helmer.solve(rhs, tmp.v);
    // Over a whole sphere the spreading must add up to nothing, and only differences of the
    // geopotential push the gas. Thus both fields lose their mean.
    const float net = float(areaMean(tmp));
    for (size_t at = 0; at < divg.v.size(); ++at) {
        divg.v[at] = std::clamp(tmp.v[at] - net, -5e-6f, 5e-6f);
        geo.v[at] = std::clamp(geo.v[at] - float(dt * c2) * divg.v[at], -4e4f, 4e4f);
    }
    double mean = 0;
    for (float g : geo.v) mean += g;
    for (float &g : geo.v) g -= float(mean / double(geo.v.size()));

    // 7. The filter. The term that makes vortices grow works at every size, and without the filter the
    //    smallest waves would win.
    hyperFilter(vort, tmp, tmp2, .01f);
    hyperFilter(divg, tmp, tmp2, .02f);
    hyperFilter(geo, tmp, tmp2, .01f);
    hyperFilter(warm, tmp, tmp2, .01f);
    hyperFilter(cloud, tmp, tmp2, .006f);
    for (float &c : cloud.v) c = std::max(c, 0.f);
    ++tick;
}

void BandedAir::paint(std::vector<uint8_t> &pixels) const {
    const int nx = cloud.nx, ny = cloud.ny;
    pixels.assign(size_t(nx) * ny * 4, 0);
    for (int j = 0; j < ny; ++j) {
        double mean = 0;
        for (int i = 0; i < nx; ++i) mean += coverOf(cloud.v[size_t(j) * nx + i]);
        mean /= nx;
        for (int i = 0; i < nx; ++i) {
            const double e = std::clamp(coverOf(cloud.v[size_t(j) * nx + i]) - mean, -1., 1.);
            pixels[(size_t(j) * nx + i) * 4] = uint8_t(std::lround(127.5 + 127.5 * e));
        }
    }
}

double BandedAir::meanCloud() const {
    double sum = 0, area = 0;
    for (int j = 0; j < cloud.ny; ++j) {
        const double c = std::cos(latOf(j, cloud.ny));
        for (int i = 0; i < cloud.nx; ++i) sum += c * coverOf(cloud.v[size_t(j) * cloud.nx + i]);
        area += c * cloud.nx;
    }
    return area > 0 ? sum / area : 0;
}

double BandedAir::windAt(double lat) const {
    if (u.nx <= 0) return 0;
    const int j = std::clamp(int((k::pi / 2 - lat) / k::pi * u.ny), 0, u.ny - 1);
    double sum = 0;
    for (int i = 0; i < u.nx; ++i) sum += u.v[size_t(j) * u.nx + i];
    return sum / u.nx;
}

double BandedAir::fastest() const {
    double best = 0;
    for (size_t n = 0; n < u.v.size(); ++n) best = std::max(best, double(std::hypot(u.v[n], v.v[n])));
    return best;
}
} // namespace qc
