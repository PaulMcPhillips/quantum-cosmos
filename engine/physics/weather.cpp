#include "atmosphere.h"
#include "bands.h"
#include "tectonics.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>

namespace qc {

// A group of spots on the Sun lives for days or weeks, but the gas between the spots turns over in a
// quarter of an hour. A person who watches a star would therefore see the gas boil and never see a
// spot grow. The spots run on their own clock, this many times faster than the gas. The shape of the
// growth and the fall stays the law of Gnevyshev and Waldmeier; only the pace belongs to the game.
static constexpr double kSpotSpeed = 40;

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

// ---- The star over the planet -----------------------------------------------------------------------

StarLight StarLight::after(double seconds, double spin) const {
    StarLight s = *this;
    const double year = std::max(yearSeconds, 1.);
    s.season += 2 * k::pi * seconds / year;
    // The planet turns to the east under its star, thus the point below the star goes to the west. One
    // turn against the star is a little longer than one turn against the sky, because the planet also
    // moves on along its orbit.
    s.lon -= (spin - 2 * k::pi / year) * seconds;
    s.lon -= std::floor((s.lon + k::pi) / (2 * k::pi)) * 2 * k::pi;
    s.lat = std::asin(std::clamp(std::sin(tilt) * std::sin(s.season), -1., 1.));
    s.yearPart += seconds / (365.2422 * k::day);
    s.yearPart -= std::floor(s.yearPart);
    return s;
}

StarLight starLight(dvec3 toStar, dvec3 velocity, double mu, const dmat3 &axes, double sunlight, double jd) {
    StarLight s;
    const double r = std::max(glm::length(toStar), 1.);
    const dvec3 star = toStar / r, pole = glm::normalize(axes[2]);
    // The energy of the orbit gives its half axis: v^2 / 2 - mu / r = -mu / 2a. A planet that leaves its
    // star for ever has no half axis; its present distance then stands for it.
    const double inverse = 2 / r - glm::dot(velocity, velocity) / std::max(mu, 1.);
    const double half = inverse > .02 / r ? 1 / inverse : r;
    s.yearSeconds = 2 * k::pi * std::sqrt(half * half * half / std::max(mu, 1.));
    s.light = half * half / (r * r);
    s.flux = 1361. / 4 * sunlight / s.light; // 1361 W/m^2 is the light of the Sun at 1 au
    // The plane of the orbit. `up` stands on it. `lean` lies in it and points to the side to which the
    // north pole leans: when the star stands on that side, the north has its summer.
    dvec3 up = glm::cross(-toStar, velocity);
    up = glm::length(up) > 0 ? glm::normalize(up) : pole;
    s.tilt = std::acos(std::clamp(glm::dot(pole, up), -1., 1.));
    dvec3 lean = pole - up * glm::dot(pole, up);
    if (glm::length(lean) < 1e-6)
        lean = glm::cross(up, std::fabs(up.x) < .9 ? dvec3(1, 0, 0) : dvec3(0, 1, 0));
    lean = glm::normalize(lean);
    // The season angle that belongs to a direction from the planet to its star
    auto angleOf = [&](dvec3 d) { return std::atan2(glm::dot(d, lean), -glm::dot(d, glm::cross(up, lean))); };
    s.season = angleOf(star);
    // The shape of the orbit. This vector points from the star to the place where the planet comes nearest to
    // it, and its length says how far the orbit is from a circle (Laplace, Runge and Lenz).
    const double m = std::max(mu, 1.);
    const dvec3 shape =
        (-toStar * (glm::dot(velocity, velocity) - m / r) - velocity * glm::dot(-toStar, velocity)) / m;
    // An open orbit has no half axis, see above. The light must then not change with the season angle, thus
    // it counts as a circle. (With .9 and the present distance the light would come out 100 times too
    // strong.)
    s.ecc = inverse > .02 / r ? std::min(glm::length(shape), .9) : 0;
    s.nearAt = s.ecc > 1e-6 ? angleOf(-glm::normalize(shape)) : 0;
    // The point of the ground below the star.
    const dvec3 b = glm::transpose(axes) * star;
    s.lon = std::atan2(b.y, b.x);
    s.lat = std::asin(std::clamp(b.z, -1., 1.));
    const double years = (jd - 2451544.5) / 365.2422; // from the first moment of the year 2000
    s.yearPart = years - std::floor(years);
    s.day = std::floor(jd);
    return s;
}

// Two bodies that go round each other: the half axis of the orbit (km), how far the orbit is from a circle (0
// = a circle, 1 = a line), and the time of one turn (s). Two bodies that fly apart never come back, and all
// numbers are endless.
struct Round {
    double half, ecc, seconds;
};

// `r` and `v` are the distance and the speed of the two bodies against each other, km and km/s
static Round roundOf(dvec3 r, dvec3 v, double mu) {
    constexpr double kNever = std::numeric_limits<double>::infinity();
    const double d = glm::length(r), speed2 = glm::dot(v, v), inverse = 2 / d - speed2 / mu; // 1 / half axis
    if (inverse <= 0) return {kNever, kNever, kNever};
    // The length of this vector says how far the orbit is from a circle, see starLight()
    const double ecc = glm::length((r * (speed2 - mu / d) - v * glm::dot(r, v)) / mu);
    return {1 / inverse, ecc, 2 * k::pi / std::sqrt(mu * inverse * inverse * inverse)};
}

StarLight yearOf(const std::vector<Mass> &all, int me, const dmat3 &axes, double jd) {
    const size_t n = all.size(), self = size_t(me);
    const Mass &planet = all[self];
    const double own = std::max(planet.gm, 1e-6); // also a planet without mass has a centre
    // The light of a star at some distance, 1 = the Sun at 1 au
    auto lightAt = [](double suns, dvec3 to) { return suns * k::au_km * k::au_km / glm::dot(to, to); };
    // Goes from 0 to 1 while x goes from 0 to 1, with a soft start and a soft end. All limits below are soft,
    // thus the climate never jumps when a star crosses one of them.
    auto soft = [](double x) {
        x = std::clamp(x, 0., 1.);
        return x * x * (3 - 2 * x);
    };

    // 1. The light of each star at the planet now. `from` is the mean direction to all stars, and each star
    //    counts with its light. Thus nothing jumps when one of two similar stars becomes the brighter one.
    //    The small part of the brightest star is for two equal stars on both sides of the planet: they have
    //    no mean direction.
    std::vector<double> light(n, 0.);
    double total = 0;
    dvec3 from{0};
    size_t bright = n;
    for (size_t i = 0; i < n; ++i) {
        if (i == self || all[i].suns <= 0 || all[i].gm <= 0) continue;
        const dvec3 to = all[i].at - planet.at;
        light[i] = lightAt(all[i].suns, to);
        total += light[i];
        from += glm::normalize(to) * light[i];
        if (bright == n || light[i] > light[bright]) bright = i;
    }
    if (bright == n) return {}; // no star
    from = glm::normalize(from + glm::normalize(all[bright].at - planet.at) * (.001 * total));

    // 2. A star with its close companions. A planet can go round two stars only when their distance is less
    //    than 0.4 to 0.6 of its own (Holman and Wiegert 1999). Between these limits the share of a companion
    //    goes from 1 to 0.
    struct Group {
        Mass sum;                  // the common centre, the whole pull and the whole light
        std::vector<double> share; // which part of each body belongs to this group
    };

    auto groupOf = [&](size_t star) {
        Group g;
        g.share.assign(n, 0.);
        const double far = glm::distance(all[star].at, planet.at);
        for (size_t i = 0; i < n; ++i) {
            if (i == self || all[i].gm <= 0) continue;
            const double w = g.share[i] = soft((.6 - glm::distance(all[i].at, all[star].at) / far) / .2);
            g.sum.at += all[i].at * (w * all[i].gm);
            g.sum.way += all[i].way * (w * all[i].gm);
            g.sum.gm += w * all[i].gm;
            g.sum.suns += w * all[i].suns;
        }
        g.sum.at /= g.sum.gm;
        g.sum.way /= g.sum.gm;
        return g;
    };

    // 3. The planet with its companions: a heavy moon, or the giant planet that it goes round. Round both
    //    lies their Hill sphere, where their own pull beats the tides of the star (Hill 1878). An orbit that
    //    stays inside of one half of this sphere lasts. The companions must also be much nearer than the
    //    star, because the light at the common centre stands for the light at the planet.
    struct Pair {
        Mass sum;               // the common centre and the whole pull
        std::vector<char> with; // the bodies that belong to it
    };

    auto pairOf = [&](const Group &star) {
        const double away = glm::distance(star.sum.at, planet.at);
        Pair p{{planet.at * own, planet.way * own, own, 0}, std::vector<char>(n, 0)};
        p.with[self] = 1;
        for (size_t i = 0; i < n; ++i) {
            if (i == self || all[i].gm <= 0 || star.share[i] > 0) continue;
            const double both = own + all[i].gm,
                         reach = away * std::min(std::cbrt(both / (3 * star.sum.gm)) / 2, .3);
            const Round path = roundOf(all[i].at - planet.at, all[i].way - planet.way, both);
            if (path.half * (1 + path.ecc) > reach) continue; // the largest distance of both
            p.with[i] = 1;
            p.sum.at += all[i].at * all[i].gm;
            p.sum.way += all[i].way * all[i].gm;
            p.sum.gm += all[i].gm;
        }
        p.sum.at /= p.sum.gm;
        p.sum.way /= p.sum.gm;
        return p;
    };

    // 4. Does an orbit of this pair round a group of stars mean something? It is worked out from one moment,
    //    as if no other body existed. The others pull the pair and its star into different directions, and
    //    the difference bends the path. It counts against the pull of the star, and it counts more when the
    //    planet hardly stays with its star: the same push then changes the orbit more. In a test with 60
    //    pairs of bodies, the orbit gave a better mean light of the year than the light of the moment up to
    //    a disturbance of about 0.4. The other planets disturb the orbit of the Earth by less than 0.0001.
    //    Beside the usual black hole of the Forge, the orbit round the Sun has more than 2: this false orbit
    //    would change each day.
    //
    //    A body that is lighter than the planet does not count. It can pull strongly for some hours when it
    //    passes closely, like the Moon on a long ellipse, but it cannot change the orbit much.
    auto disturbance = [&](const Group &g, const Pair &pair, const Round &path) {
        if (!std::isfinite(path.half)) return path.half; // the pair flies past this star
        // The pull of one body at a distance, km/s^2
        auto pull = [](double gm, dvec3 to) {
            const double r2 = std::max(glm::dot(to, to), 1.);
            return to * (gm / (r2 * std::sqrt(r2)));
        };
        // The real pull on the pair, minus the pull on the star, minus the pull that makes the orbit. This
        // also holds the pull of a second star that turns close to the first one.
        const dvec3 toStar = g.sum.at - pair.sum.at;
        const double r = glm::length(toStar);
        dvec3 push = -pull(g.sum.gm, toStar);
        for (size_t i = 0; i < n; ++i) {
            if (pair.with[i] || all[i].gm <= 0 || all[i].gm < planet.gm) continue;
            push += pull(all[i].gm, all[i].at - pair.sum.at) -
                    pull((1 - g.share[i]) * all[i].gm, all[i].at - g.sum.at);
        }
        return glm::length(push) * r * r / g.sum.gm * std::max(path.half / r, 1.);
    };

    // 5. The stars that can make the year. A star counts when the orbit round it is calm. It must also give
    //    most of the light. A star with less light counts when its year is long enough for snow to grow and
    //    melt, because it then holds the planet: the Sun does this in front of a far blue giant. On a very
    //    narrow orbit the planet is near its star for some days and then far away for years. The mean light
    //    of such a year says nothing about the weather, thus this orbit counts as a wild path too.
    struct Home {
        Group star;
        Pair pair;
        double pull, part; // `part` = how much its orbit says about the year, 0 to 1
    };

    std::vector<Home> homes;
    for (size_t i = 0; i < n; ++i) {
        if (light[i] <= 0) continue;
        Home h{groupOf(i), {}, 0, 0};
        h.pair = pairOf(h.star);
        const Mass &a = h.pair.sum, &b = h.star.sum;
        const Round path = roundOf(a.at - b.at, a.way - b.way, a.gm + b.gm);
        const double of = lightAt(b.suns, a.at - b.at) / total, days = path.seconds / k::day;
        const double counts = std::max(soft((of - .5) / .2), soft((of - .01) / .02) * soft((days - 80) / 40));
        h.part = counts * soft((.4 - disturbance(h.star, h.pair, path)) / .3) * soft((.98 - path.ecc) / .08);
        h.pull = b.gm / glm::dot(a.at - b.at, a.at - b.at);
        if (h.part > 0) homes.push_back(std::move(h));
    }

    // 6. The sum of all orbits. The star with the strongest pull comes first, and the others get only what it
    //    leaves: the Sun can go round a far star too, but the Earth feels the year of the Sun. Two stars can
    //    change places in this order. Thus the order is soft while the pull of both differs by less than 10
    //    per cent. Each part is like the chance of a player to win against all others. Only one can win, thus
    //    all parts together are never more than 1.
    //
    //    The tilt and the season are two angles of one arrow, the north pole, and x and y are the parts of it
    //    that lie in the plane of the orbit. y is also the sine of the latitude below the star. Thus the sum
    //    of such arrows always has the right latitude. The mean of two angles can point to a wrong side.
    dvec3 pole{0}, nearest{0};
    double rest = 1, year = 0, now = 0, ours = 0;
    auto add = [&](const StarLight &l, double part, double itsLight, const Group &star) {
        const double lean = std::max(std::sin(l.tilt), 1e-9); // an upright axis keeps its season angle
        pole += part * dvec3(lean * std::cos(l.season), lean * std::sin(l.season), std::cos(l.tilt));
        nearest += part * l.ecc * dvec3(std::cos(l.nearAt - l.season), std::sin(l.nearAt - l.season), 0);
        year += part * std::log(l.yearSeconds);
        now += part * itsLight;
        for (size_t i = 0; i < n; ++i) ours += part * star.share[i] * light[i];
    };
    for (const Home &h : homes) {
        double part = h.part;
        for (const Home &o : homes)
            if (&o != &h) part *= 1 - o.part * soft(.5 + std::log(o.pull / h.pull) / .2);
        const Mass &a = h.pair.sum, &b = h.star.sum;
        const double itsLight = lightAt(b.suns, b.at - a.at);
        add(starLight(b.at - a.at, a.way - b.way, a.gm + b.gm, axes, itsLight, jd), part, itsLight, h.star);
        rest -= part;
    }

    // 7. What no orbit explains is a wild path. There the planet counts as on a circle in the plane of the
    //    planets: the light of this moment stands for the whole year, and the season comes from the direction
    //    of the stars alone. The length of the year is the mean of a circle round each star.
    if (rest > 0) {
        double turn = 0, itsLight = 0;
        const Group star = groupOf(bright);
        for (size_t i = 0; i < n; ++i) {
            if (light[i] <= 0) continue;
            const double d = glm::distance(all[i].at, planet.at);
            turn += light[i] / total * std::log(2 * k::pi * std::sqrt(d / (all[i].gm + own)) * d);
            itsLight += star.share[i] * light[i];
        }
        const double rate = 2 * k::pi / std::exp(turn), radius = k::au_km;
        dvec3 along = glm::cross(dvec3(0, 0, 1), -from);
        along = glm::length(along) > 1e-6 ? glm::normalize(along) : dvec3(0, 1, 0);
        add(starLight(from * radius, along * (rate * radius), rate * rate * radius * radius * radius, axes, 1,
                      jd),
            rest, itsLight, star);
    }

    // 8. The answer. For the other stars the light of this moment counts for the whole year. The day belongs
    //    to all stars, thus the first line asks only for the place below them and for the date. `light` must
    //    follow from the shape of the orbit (see YearPath::lightAt), and the mean of the year from `light`.
    //    Then the climate gets the true light of this moment, also in the middle between two orbits.
    StarLight s = starLight(from, dvec3(0), 1, axes, 0, jd);
    const double mean = 1361. / 4; // W/m^2 on the globe at 1 au from the Sun
    s.tilt = std::asin(std::min(std::hypot(pole.x, pole.y), 1.));
    if (pole.z < 0) s.tilt = k::pi - s.tilt; // it turns backwards. Its seasons are the same
    s.season = std::atan2(pole.y, pole.x);
    s.ecc = glm::length(nearest);
    s.nearAt = s.ecc > 1e-6 ? std::remainder(s.season + std::atan2(nearest.y, nearest.x), 2 * k::pi) : 0;
    s.yearSeconds = std::exp(year);
    const double closer = (1 + s.ecc * std::cos(s.season - s.nearAt)) / (1 - s.ecc * s.ecc); // a / r
    s.light = closer * closer;
    s.others = mean * std::max(total - ours, 0.); // rounding can leave a number just below zero
    s.flux = mean * now / s.light + s.others;
    return s;
}

StarLight realEarth(double yearPart) {
    // The Earth is nearest to the Sun on 4 January. From there it goes round almost evenly; the equation of
    // the centre gives the small difference, because the orbit is not quite a circle (e = 0.0167).
    const double e = .0167, even = 2 * k::pi * (yearPart - 3 / 365.2422);
    const double angle = even + 2 * e * std::sin(even) + 1.25 * e * e * std::sin(2 * even);
    const double closer = (1 + e * std::cos(angle)) / (1 - e * e); // half axis over distance
    StarLight s; // the other values with which this struct starts are the ones of the Earth
    s.yearPart = yearPart;
    s.season =
        std::remainder(angle + 282.94 * k::pi / 180, 2 * k::pi); // from the spring equinox to this point
    s.light = closer * closer;
    return s;
}

// ---- Weather: one front for both kinds of air --------------------------------------------------------

// The two models are only named in the header, thus the file that knows them must make and destroy them.
Weather::Weather() = default;
Weather::~Weather() = default;

void Weather::reset(const AirSetup &s, const StarLight &sun, int fine, const std::atomic<bool> *stop) {
    done = false;
    clock = 0;
    land.reset();
    gas.reset();
    if (s.banded) {
        // The vortices of a giant planet are wider than half of its bands, thus a coarse map is enough.
        const int nx = fine >= 4 ? 256 : 128;
        gas = std::make_unique<BandedAir>();
        gas->reset(s, nx, nx / 2, stop);
    } else {
        land = std::make_unique<Atmosphere>();
        land->reset(s, sun, fine, stop);
    }
    if (stop && *stop) return; // nobody wants this weather any more
    done = true;
    paint();
}

void Weather::step(const StarLight &sun) {
    if (!done) return;
    if (land)
        land->step(sun);
    else
        gas->step(kStep);
    clock += kStep;
    paint();
}

void Weather::refine(int fine) {
    if (!done || !land) return;
    land->refine(fine);
    paint();
}

void Weather::paint() {
    if (land) {
        land->paint(pixels, winds);
        w = land->width();
        h = land->height();
        wide = Atmosphere::kWide;
        high = Atmosphere::kHigh;
    } else {
        gas->paint(pixels);
        winds.clear();
        w = gas->width();
        h = gas->height();
        wide = high = 0;
    }
}

InkPicture Weather::ink() { return done && land ? land->inkPicture() : InkPicture{}; }

WeatherReport Weather::report() const {
    WeatherReport r;
    if (!done) return r;
    if (land) return land->report();
    r.cloudy = gas->meanCloud();
    r.wind = gas->fastest();
    return r;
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

// ---- The air of a real body --------------------------------------------------------------------------

// Measured values that the tables of the bodies do not hold. The difference of temperature between the
// equator and the pole, the speed of the fastest wind, the gas, and how much of the surface can give
// water vapour. Sources: NASA planetary fact sheets, Cassini and Voyager wind measurements.
struct AirFacts {
    const char *name;
    double poleDrop; // K
    double jetSpeed; // m/s, 0 = calculate it from the difference of temperature
    double gasR;     // J/(kg K)
    double water;    // 0 = dry
    float cloudy;    // 1 = the weather of this body shows clouds. 0 = nothing to see, thus no model runs
    bool banded;
    double spinDays; // 0 = take the turn of the body from its own data
    double relief;   // the height of the highest mountains, m
    double orbit;    // half axis of the orbit in au. The temperature was measured at this distance
};

static const AirFacts *factsFor(const std::string &name) {
    static const AirFacts t[] = {
        // The number before the last is the height of the highest ground. Maxwell Montes stands 11 km over
        // the plains of Venus, Olympus Mons 22 km over those of Mars, and Everest 8.8 km over the sea.
        // Venus and Titan lie under thick haze. In the light that the eye sees, this haze has no storms and
        // almost no pattern, thus a model would cost time and show nothing.
        {"Venus", 10, 100, 188, 0, 0, true, 243, 11000, .723},
        {"Earth", 45, 0, 287, .71, 1, false, 0, 8848, 1},
        {"Mars", 60, 0, 189, .02, 1, false, 0, 22000, 1.5237}, // thin air with a few thin clouds
        {"Jupiter", 3, 100, 3745, 0, 1, true, 0, 0, 5.203},    // a giant has no ground at all
        {"Saturn", 3, 400, 3892, 0, 1, true, 0, 0, 9.54},      // the fastest wind of all the planets
        {"Uranus", 2, 200, 3615, 0, 1, true, 0, 0, 19.2},      //
        {"Neptune", 2, 300, 3615, 0, 1, true, 0, 0, 30.1},     // the fastest wind of all: 400 m/s
        {"Titan", 3, 20, 290, 0, 0, true, 15.95, 3340, 9.54},  // it always shows the same side to Saturn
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
        a.flux = 1361. / 4 / (f->orbit * f->orbit);
        cloudy = f->cloudy;
        if (f->spinDays > 0) a.spin = 2 * k::pi / (f->spinDays * k::day);
    } else {
        // A body that the table does not hold. A thick atmosphere carries the heat to the pole and
        // makes the difference small; a thin one lets the pole become very cold. A small body gets no
        // weather, because nothing of it would be visible: the air of Pluto is 100 000 times thinner than
        // ours.
        a.poleDrop = std::clamp(60 / (1 + b.airDensity), 3., 80.);
        a.water = b.tempK > 250 && b.tempK < 330 ? .5 : 0;
        a.banded = b.radius > 20000;
        cloudy = a.banded ? 1.f : 0.f;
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
