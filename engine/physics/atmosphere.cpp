#include "atmosphere.h"
#include <algorithm>
#include <cmath>

namespace qc {

// ---- Numbers of the model --------------------------------------------------------------------------
//
// Each number below is a measured value, or it was set once so that the Earth of the model agrees with a
// measurement. The comment says which one. The group "earth" of the tests holds the model against the
// rain gauges (GPCP), against the measured winds and against a satellite picture of the cloud.

static constexpr double kHour = 3600;
// Heat. The middle air takes the warmth of the ground in 5 days, because columns of warm air rise into it.
// Over cold ground nothing rises, and only radiation cools the air: this needs 25 days.
static constexpr double kWarmTime = 5 * k::day, kCoolTime = 25 * k::day;
// Friction. A wind of 10 m/s pulls on the sea with 0.16 N/m^2, and the low layer holds 5100 kg of air over
// each square metre. Thus the sea needs about 5 days to stop this layer. Land and mountains are rougher
// and need less, up to a quarter. Tall clouds mix the wind of the two layers.
static constexpr double kRubTime = 5 * k::day, kMixTime = 3 * k::day;
// The filter against waves of one and two cells, for each half hour. It must stay weak: at .02 it also
// wiped out the storms, and only 4 weak ones were left on the planet instead of 15.
static constexpr double kFilter = .002;
// Rain of wide rising air: it starts when the column holds 80 % of the water that it can hold, or 70 % in
// air that rises fast, and it takes 4 hours (Betts and Miller, 1986, use the same form).
static constexpr double kRainAt = .80, kRainRise = .10, kRainTime = 4 * kHour;
// Rain of tall clouds: from 78 % over warm ground, in 5 hours. `kGroups` is the part that groups of
// thunderstorms bring; the rest falls as single showers.
static constexpr double kTallAt = .78, kTallTime = 5 * kHour, kGroups = .65;
// The moving pattern that says where the groups stand. In the tropics it changes in 7 hours, which is the
// life of a group of thunderstorms. A group stands where the pattern is more than one width above its mean,
// thus on 16 % of the wet area. In the belts of the storms the pattern lives for 40 hours: the wind then has
// the time to pull each patch into a long streak, and this gives a front its threads.
static constexpr double kCrowdTime = 7 * kHour, kStreakTime = 40 * kHour, kCrowdCut = 1.0;
// A rate of 3e-6 /s (a rise of about one centimetre in a second) counts as a full rise in the rules of
// the cloud.
static constexpr double kFullRise = 3e-6;
// Optical depth of the ice that one millimetre of rain leaves high up: from wide rain, from groups of
// thunderstorms, from hurricanes. Single showers leave a sixth of the first one.
static constexpr float kIceWide = 7.5f, kIceTall = 3.5f, kIceStorm = 3.f;
// Ice lives 7 hours in rising air and half as long in air that sinks fast. In the tropics a thick cloud of
// ice ends sooner: its crystals grow large, and large crystals fall out of it. At the optical depth kIceThick
// it lives half as long. The front of a storm lifts new air all the time, thus this rule does not count
// there.
static constexpr float kIceLife = float(7 * kHour), kIceThick = 5.f;
// Ice that evaporates from the edge of a veil: optical depth .25 in one hour in dry air.
static constexpr float kIceDry = .25f / 3600;
// Low cloud: its greatest optical depth, the deck under warm dry air, and the part of the full water
// from which it can form. In still air it reaches only an eighth of its depth.
static constexpr float kLowMost = 10.f, kDeck = 3.5f, kLowFrom = .78f, kLowStill = .12f;
static constexpr double kLowTime = 3 * kHour;
// Where the air above the sea is more than kLid kelvins warmer than the sea, it closes the damp air below it
// like a lid. The low cloud then grows together to one closed sheet with the optical depth kSheet. Such
// sheets lie west of Peru, Namibia and California, where cold water comes up from the deep.
static constexpr float kSheet = 9.f, kLid = 2.5f;
// The weather that runs before the first picture: days with a coarse map of the water, then days with a map
// of twice that width, then one day with the finest map. The storms grow in the wind, and the wind does not
// need the fine map.
static constexpr int kDaysCoarse = 14, kDaysMiddle = 2, kDaysFine = 1;
// The fastest wind that the model allows, m/s. It only acts when a user asks for an extreme world.
static constexpr double kMostWind = 170;
// The mean temperature of the seas of the Earth within 30 degrees of the equator, K. It is 298.8 K in August
// and 299.7 K in April; the warmest month stands here. See moveCyclones().
static constexpr double kTropics = 299.7;

// ---- The climate of the star -----------------------------------------------------------------------

double SunClimate::tiltPattern(double tilt) {
    // The light of a whole year on each latitude, written in the shapes of Legendre. The first number is
    // -5/16 (3 cos^2 - 1) (North, 1975). Ice and low cloud at the pole send more light back, and this
    // makes the pattern a tenth stronger.
    const double c = std::cos(tilt);
    return 1.1 * 5. / 16 * (3 * c * c - 1);
}

double SunClimate::dayLight(double lat, double dec) {
    // The angle through which the planet turns between noon and sunset. 0 = polar night, pi = the star
    // does not set.
    const double x = -std::tan(lat) * std::tan(dec);
    const double half = x >= 1 ? 0 : x <= -1 ? k::pi : std::acos(x);
    return (half * std::sin(lat) * std::sin(dec) + std::cos(lat) * std::cos(dec) * std::sin(half)) / k::pi;
}

void SunClimate::make(const AirSetup &s, const StarLight &sun) {
    const double B = 2; // heat that the planet loses for each kelvin, W/m^2/K. Measured by satellites
    const double w = 2 * k::pi / std::max(sun.yearSeconds, 1.), Q = sun.flux;
    const double strength = s.flux > 0 ? Q / s.flux : 1; // the light against the light of the real planet
    const bool wetWorld = s.water > .1;
    // More light makes the planet warmer. A dry planet follows the law of Stefan and Boltzmann: the
    // fourth root of the light. Water vapour is a greenhouse gas, and warm air holds more of it, thus a
    // wet planet follows more strongly: one per cent of light gives 1.2 K on the Earth.
    const double power = wetWorld ? .41 : .25;
    T0 = s.meanT * std::pow(std::max(strength, .01), power);
    lapse = .665 * s.gravity / (3.5 * s.gasConstant); // two thirds of the dry value: 6.5 K/km for the Earth
    ice = wetWorld ? 10 : 0;

    // How well the air carries heat to the poles follows from the measured difference between equator and
    // pole at the real tilt. The formula then gives the difference for any other tilt and light.
    const double real = s.poleDrop / 1.5; // P2 falls by 1.5 from the equator to the pole
    const double pattern = tiltPattern(s.tilt), first = std::max(std::fabs(pattern), .03);
    spread = std::clamp((Q / strength * first / std::max(real, .5) - B) / 6, .02, 8.);
    // More light makes this difference larger, but not without end: with 50 times the light the pole would
    // become colder than absolute zero. From four times the light on, the thick and wet air of such a planet
    // carries the rest away.
    T2 = -std::min(real, 60.) * std::min(strength, 4.) * tiltPattern(sun.tilt) / first;

    // The season. Land: 1 m of soil and the air above it. Sea: the upper 60 m of water, which the waves
    // stir. The numbers are the heat that each square metre stores for one kelvin, J/m^2/K. A star that the
    // planet does not go round stands over the same latitude all year. Thus it makes no summer and no winter.
    const double land = 1e7 * s.airDensity + 2e6, sea = 2.5e8;
    const double push = (Q - sun.others) * 2 * std::sin(sun.tilt) * .546, loss = B + 2 * spread;
    landLag = std::atan2(w * land, loss);
    seaLag = std::atan2(w * sea, loss);
    landSwing = .85 * push / std::hypot(loss, w * land);
    seaSwing = push / std::hypot(loss, w * sea);
    landNow = landSwing * std::sin(sun.season - landLag);
    seaNow = seaSwing * std::sin(sun.season - seaLag);
    // An orbit that is not a circle makes the whole planet warmer when it is near the star. For the Earth
    // this is small; Mars gets 45 % more light at its nearest point than at its farthest. The light of this
    // moment needs the same lower limit as the light of the year in T0, or a planet on a very long orbit
    // becomes hundreds of kelvin too hot. Only the Earth, whose climate is measured, follows its light more
    // strongly. The mean temperature of a made planet comes from the fourth root of the light, see airOf().
    const double now = std::max(strength * sun.withOthers(sun.light), .01) / std::max(strength, .01);
    const double near_ = T0 * (std::pow(now, s.climate ? power : .25) - 1) * B;
    seaNear = near_ / std::hypot(B, w * sea);
    // The land follows much faster than the sea. On a long, narrow orbit the difference would become 100 K,
    // but the wind that such a difference starts carries the heat across the coast.
    landNear = seaNear + std::clamp(near_ / std::hypot(B, w * land) - seaNear, -30., 30.);
}

double SunClimate::land(double x, double height) const {
    // Ice that does not melt sends the light back and makes itself colder (Budyko, 1969). It stays where
    // the mean of the year is below about -10 degrees C, thus on Greenland, on Antarctica and on high
    // mountains.
    const double year = yearMean(x), frozen = std::clamp((267 - (year - lapse * height)) / 8, 0., 1.);
    return std::max(year - ice * frozen + landNow * (1 - .5 * frozen) * x + landNear, kColdest);
}

// ---- Tables ----------------------------------------------------------------------------------------

// All tables start at 100 K and have one value for each quarter of a kelvin. The loops ask for these
// values millions of times in a second, and a table is ten times faster than the formulas behind it.
static constexpr int kTable = 1400;

static float lookUp(const std::vector<float> &t, float kelvin) {
    const float x = std::min(std::max((kelvin - 100.f) * 4.f, 0.f), float(kTable) - .01f);
    const int i = int(x);
    return t[i] + (t[i + 1] - t[i]) * (x - float(i));
}

double Atmosphere::wet(double kelvin) const { return lookUp(wetTable, float(kelvin)); }

double Atmosphere::hold(double middleT) const { return lookUp(holdTable, float(middleT)); }

double Atmosphere::parcel(double groundT) const { return lookUp(parcelTable, float(groundT)); }

// Vapour at saturation, kg/kg. Near the boiling point the vapour would push all other gas away. The
// equations of the wind do not hold for such air, thus the vapour never becomes more than a quarter of it.
static double saturation(double kelvin, double pressure) {
    const double e = saturationPressure(kelvin);
    return std::min(.25, .622 * e / std::max(pressure - .378 * e, pressure * .05));
}

void Atmosphere::makeParcels() {
    wetTable.resize(kTable + 1);
    holdTable.resize(kTable + 1);
    parcelTable.resize(kTable + 1);
    const double Lv = 2.5e6, Rv = 461.5;
    for (int n = 0; n <= kTable; ++n) {
        const double t = 100 + n * .25;
        wetTable[n] = float(saturation(t, p0));
        // The column. The ground is `drop` warmer than the middle air, and the vapour falls by e in each
        // Rv T^2 / (Lv lapse) metres: 2.4 km for the Earth. Density times this height times the vapour at
        // the ground is the whole column.
        const double ground = t + drop, height = Rv * ground * ground / (Lv * lapse);
        holdTable[n] = float(saturation(ground, p0) * p0 / (R * ground) * height);
        // A parcel of air from the ground, 80 % full of vapour, rises to half of the pressure. It cools
        // by its own expansion. When its vapour turns into drops, the drops give their heat back, and it
        // cools only half as fast. A parcel that arrives warmer than the air there keeps rising: this is
        // a thunderstorm.
        double p = p0, air = t;
        const double vapour = .8 * saturation(t, p0), dp = p0 / 100;
        for (int q = 0; q < 50; ++q) {
            const double full = saturation(air, p);
            const double fall =
                vapour < full ? R / cp * air / p
                              : (R * air + Lv * full) / (p * (cp + Lv * Lv * full * .622 / (R * air * air)));
            air -= fall * dp;
            p -= dp;
        }
        parcelTable[n] = float(air);
    }
}

// ---- The start -------------------------------------------------------------------------------------

std::vector<Atmosphere::Row> Atmosphere::rowsOf(int ny) {
    std::vector<Row> r(ny);
    for (int j = 0; j < ny; ++j) {
        const double lat = latOf(j, ny);
        r[j] = {float(lat), float(std::sin(lat)), float(std::cos(lat)), float(std::tan(lat))};
    }
    return r;
}

// Averages a field with its neighbours. A few passes make a coast and a mountain as wide as the smallest
// thing that the model can carry; a sharper edge would show the cells in the cloud above it.
static void soften(Field &f, Field &work, int passes) {
    work.make(f.nx, f.ny);
    for (int p = 0; p < passes; ++p) {
        for (int j = 0; j < f.ny; ++j)
            for (int i = 0; i < f.nx; ++i)
                work.v[size_t(j) * f.nx + i] =
                    (4 * f.at(i, j) +
                     2 * (f.at(i - 1, j) + f.at(i + 1, j) + f.at(i, j - 1) + f.at(i, j + 1)) +
                     f.at(i - 1, j - 1) + f.at(i + 1, j - 1) + f.at(i - 1, j + 1) + f.at(i + 1, j + 1)) /
                    16;
        f.v.swap(work.v);
    }
}

// Puts the ground on a map of any size: each cell takes the mean of the part of the ground below it.
void Atmosphere::ground(Field &s, Field &h, int nx, int ny) const {
    s.make(nx, ny, float(set.water));
    h.make(nx, ny, 0.f);
    if (!set.ground || !set.ground->ready()) return;
    const Surface &g = *set.ground;
    const int bx = std::max(1, g.nx / nx), by = std::max(1, g.ny / ny);
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            double water = 0, height = 0;
            for (int q = 0; q < by; ++q)
                for (int p = 0; p < bx; ++p) {
                    const int gi = std::min(g.nx - 1, i * g.nx / nx + p),
                              gj = std::min(g.ny - 1, j * g.ny / ny + q);
                    water += g.seaAt(gi, gj);
                    height += g.heightAt(gi, gj);
                }
            s.v[size_t(j) * nx + i] = float(water / (bx * by));
            h.v[size_t(j) * nx + i] = float(height / (bx * by));
        }
    // The map has seas of its own, and `set.water` says how much water there really is. A user who takes
    // water away dries out the seas: a part of their floor is then land. More water than the map has
    // floods the land. The coast of the map is soft, thus a dry world would also keep some water.
    const double own = areaMean(s), part = set.water / std::max(own, 1e-6);
    if (std::fabs(part - 1) > .02)
        for (float &v : s.v) v = float(part < 1 ? v * part : v + (1 - v) * std::min(part - 1, 1.));
    if (nx > kWide) {
        Field work;
        soften(s, work, 2);
        soften(h, work, 4);
    }
    // The mean temperature of a planet is the temperature at the level of its sea. A world without a sea
    // has no such level: there it holds for the mean height, and the valleys get heights below zero.
    if (set.water < .1) {
        const float middle = float(areaMean(h));
        for (float &v : h.v) v -= middle;
    }
}

// The temperature of the sea. The Earth has measurements; every other world takes the climate of its star.
void Atmosphere::readSea(Field &f, const StarLight &sun) const {
    const bool measured = set.climate && set.climate->ready();
    // The measurements hold for the real Earth. When the user gives it more light, another tilt, another
    // orbit or another mean temperature, the sea must follow. The model works out the climate of both worlds
    // on this date, and the difference between the two goes on top of the measured value.
    SunClimate real;
    if (measured) {
        AirSetup earth; // the values with which this struct starts are the ones of the Earth
        earth.flux = 1361. / 4;
        earth.climate = set.climate; // the real Earth follows the same law, see SunClimate::make()
        real.make(earth, realEarth(sun.yearPart));
    }
    std::vector<uint8_t> empty(f.v.size(), 0);
    for (int j = 0; j < f.ny; ++j) {
        const double lat = latOf(j, f.ny), x = std::sin(lat), other = climate.sea(x);
        const double change = climate.openSea(x) - real.openSea(x);
        for (int i = 0; i < f.nx; ++i) {
            const double t = measured ? set.climate->seaTemp(lonOf(i, f.nx), lat, sun.yearPart) : 0;
            const size_t n = size_t(j) * f.nx + i;
            f.v[n] = float(t > 0 ? SunClimate::withIce(t + change) : other);
            empty[n] = measured && t <= 0;
        }
    }
    if (!measured) return;
    // The measurements stop at the coast. A cell that is half land needs the temperature of the water
    // beside it, thus the sea grows on to the land from cell to cell.
    Field old;
    for (int pass = 0; pass < 6; ++pass) {
        old = f;
        std::vector<uint8_t> was = empty;
        for (int j = 0; j < f.ny; ++j)
            for (int i = 0; i < f.nx; ++i) {
                const size_t n = size_t(j) * f.nx + i;
                if (!was[n]) continue;
                float sum = 0;
                int count = 0;
                for (int q = -1; q <= 1; ++q)
                    for (int p = -1; p <= 1; ++p)
                        if (const int at = f.index(i + p, j + q); !was[at]) {
                            sum += old.v[at];
                            ++count;
                        }
                if (count == 0) continue;
                f.v[n] = sum / float(count);
                empty[n] = 0;
            }
    }
    if (f.nx > kWide) soften(f, old, 2);
}

// How much water the ground gives to the air, 1 = as much as open water.
//
// A forest that stands in wet soil gives almost as much water back to the air as the sea does, and a desert
// gives nothing. Without this, no rain falls far from the coast: half of the rain of the Amazon comes from
// the forest itself. The soil keeps the water of some weeks. For the Earth the measured rain of this month
// and of the month before says how wet it is. Every other world gets the dry belts that sinking air makes on
// both sides of its warmest latitude.
void Atmosphere::readSoil(Field &f, const StarLight &sun) const {
    const bool measured = set.climate && set.climate->ready();
    const double wetWorld = std::clamp(set.water / .3, 0., 1.);
    parallelFor(
        f.ny,
        [&](int from, int to) {
            for (int j = from; j < to; ++j) {
                const double lat = latOf(j, f.ny);
                const double off = (std::fabs(lat - .4 * sun.lat) * 180 / k::pi - 25) / 10;
                const double belt = wetWorld * (.75 - .65 * std::exp(-off * off));
                for (int i = 0; i < f.nx; ++i) {
                    const size_t n = size_t(j) * f.nx + i;
                    const float water = fSea.v[n];
                    double land = belt;
                    if (measured && water < .99f) {
                        const double lon = lonOf(i, f.nx);
                        const double rain_ = .5 * (set.climate->rainfall(lon, lat, sun.yearPart) +
                                                   set.climate->rainfall(lon, lat, sun.yearPart - 1. / 12));
                        land = std::min(1., rain_ / 5) * wetWorld; // 5 mm in one day keep the soil wet
                    }
                    f.v[n] = water + (1 - water) * float(.7 * land);
                }
            }
        },
        16);
}

void Atmosphere::reset(const AirSetup &s, const StarLight &sun, int fine, const std::atomic<bool> *stop) {
    set = s;
    a = std::max(s.radius, 1e5);
    omega = std::max(s.spin, 1e-7);
    R = s.gasConstant;
    cp = 3.5 * R; // a gas of molecules with two atoms: nitrogen, oxygen, hydrogen
    p0 = 1e5 * std::max(s.airDensity, .001);
    climate.make(s, sun);

    // The numbers of the two layers. The middle of the air stands at half of the pressure of the ground,
    // 5 km up on the Earth, and the two winds at a quarter and at three quarters.
    const double gravity = std::max(s.gravity, .1), T0 = climate.meanNow();
    lapse = climate.lapse;
    drop = lapse * .61 * R * T0 / gravity;
    S = (T0 - drop) * (R / cp) * (1 - .665);
    G = R * std::log(3.) / 2;
    latent = 2.5e6 / (cp * p0 / gravity);
    iceHeight = 461.5 * T0 * T0 / (2.5e6 * lapse);
    daySwing = std::clamp(14 / std::sqrt(std::max(s.airDensity, .001)), 4., 60.);
    // Light that evaporates water: 3 mm in one day use 87 W/m^2, a quarter of the light of the Earth.
    evapMost = 3 * std::clamp(sun.flux * sun.withOthers(sun.light) / 341, .05, 4.);
    // The longest step that follows the fastest wave of the planet. This wave goes round in one day.
    // On a small planet the cells are narrow. In one long step the wind then crosses too much of a cell: it
    // jumps to 500 m/s and falls back to zero, again and again. Three short steps hold it still. The limits
    // were found by test: the wind of wet planets still jumped at 3790 km. Dry air is calmer, and the wind of
    // Mars (3396 km) did not jump.
    const double least = a < (s.water > .1 ? 4.2e6 : 3.39e6) ? 3 : 1;
    inner = std::clamp(int(std::ceil(std::max(kStep * omega / .35, least))), 1, 12);
    dt = kStep / inner;
    makeParcels();
    // The heat of the rain works against the stability S: air that rises brings its vapour with it, and
    // the rain warms it. If this heat is larger than S, the rise feeds itself and never stops. In nature
    // this cannot last. The tall clouds of a warm wet world leave air behind that follows the wet curve,
    // and such air is more stable. The Earth already uses this second value: 27 K, and dry air has 24 K.
    if (s.water > .1) {
        const double equator = std::min(climate.yearMean(0) + climate.seaNear, T0 + 20);
        S = std::max(S, std::min(1.4 * latent * hold(equator - drop), 8 * S));
    }

    airRow = rowsOf(kHigh);
    poisson.prepare(kWide, kHigh, a);
    // The equation of the half-implicit step, see moveAir().
    std::vector<double> helm(kHigh);
    for (int j = 0; j < kHigh; ++j) {
        const double f = 2 * omega * airRow[j].sin;
        helm[j] = (1 + f * f * dt * dt) / (G * S * dt * dt);
    }
    helmholtz.prepare(kWide, kHigh, a, helm);
    for (Field *f : {&z1,       &z2,    &D,     &T,     &psi1, &psi2,  &chi,   &u1,    &v1,   &u2,     &v2,
                     &wasU1,    &wasV1, &wasU2, &wasV2, &wasD, &ahead, &rough, &seaT,  &heat, &shower, &tall,
                     &unstable, &n1,    &n2,    &nD,    &nT,   &tmp,   &tmp2,  &flowU, &flowV})
        f->make(kWide, kHigh);
    rhs.assign(size_t(kWide) * kHigh, 0.f);
    ground(sea, high, kWide, kHigh);
    for (size_t n = 0; n < rough.v.size(); ++n)
        rough.v[n] = float(1 + (1 - sea.v[n]) + std::clamp(high.v[n] / 1500, 0.f, 2.f));

    clock = 0;
    storm.clear();
    birthRate = 0;
    cUsed = false;
    evapPart = 1;
    rainNow = evapNow = flashNow = 0;
    dice.s = uint64_t(s.seed * 1000) * 7919 + 77 + uint64_t(std::max(sun.day, 0.)) * 104729;

    // The weather needs about two weeks until the storms have their full strength. The planet turns and
    // the season goes on during these days, thus at the end the star stands where it stands now.
    const int coarse = kDaysCoarse * 48, middle = coarse + kDaysMiddle * 48, all = middle + kDaysFine * 48;
    for (int n = 0; n < all; ++n) {
        if (stop && *stop) return;
        const StarLight then = sun.after((n - all) * kStep, omega);
        climate.make(set, then);
        if (n == 0) start(then);
        if (n == coarse) refine(std::min(fine, 2));
        if (n == middle) refine(fine);
        step(then);
    }
    clock = 0; // the clock counts the weather that the caller asked for, not these days
}

// The first state: no storms, only the mean wind that belongs to the difference of temperature between
// the equator and the poles, and some weak vortices to start the storms with.
void Atmosphere::start(const StarLight &sun) {
    m = 1;
    wx = wy = 0;
    refine(1);
    readSea(seaT, sun);
    std::vector<double> mean(kHigh), jet(kHigh);
    for (int j = 0; j < kHigh; ++j) {
        double sum = 0;
        for (int i = 0; i < kWide; ++i) {
            const size_t n = size_t(j) * kWide + i;
            sum += sea.v[n] * seaT.v[n] + (1 - sea.v[n]) * climate.land(airRow[j].sin, 0);
        }
        mean[j] = sum / kWide - drop;
    }
    const double dphi = k::pi / kHigh;
    for (int j = 0; j < kHigh; ++j) {
        // The thermal wind: u = -G dT/dy / f. At the equator f goes to zero, and the second term keeps
        // the wind small there.
        const double f = 2 * omega * airRow[j].sin, f0 = 2 * omega * .26, y = airRow[j].lat / .3;
        const double slope = (mean[std::max(0, j - 1)] - mean[std::min(kHigh - 1, j + 1)]) / (2 * dphi * a);
        jet[j] = std::clamp(-G * slope * f / (f * f + f0 * f0 * std::exp(-y * y)), -60., 60.);
    }
    for (int j = 0; j < kHigh; ++j) {
        const double north = j ? jet[j - 1] * airRow[j - 1].cos : 0;
        const double south = j < kHigh - 1 ? jet[j + 1] * airRow[j + 1].cos : 0;
        const double spin = -(north - south) / (2 * dphi * a * airRow[j].cos);
        for (int i = 0; i < kWide; ++i) {
            const size_t n = size_t(j) * kWide + i;
            T.v[n] = float(mean[j]);
            z1.v[n] = float(2 * spin); // all of the wind stands in the high layer
            z2.v[n] = D.v[n] = 0;
        }
    }
    for (int q = 0; q < 60; ++q) {
        const double lat = dice.range(-1.1, 1.1), lon = dice.range(-k::pi, k::pi);
        const double strength = dice.range(-.17, .17) * 2 * omega, wide = dice.range(.12, .25);
        for (int j = 0; j < kHigh; ++j)
            for (int i = 0; i < kWide; ++i) {
                double dl = lonOf(i, kWide) - lon;
                dl -= std::round(dl / (2 * k::pi)) * 2 * k::pi;
                const double dy = airRow[j].lat - lat, dx = dl * std::sqrt(airRow[j].cos * std::cos(lat));
                const double d2 = (dy * dy + dx * dx) / (wide * wide);
                if (d2 > 9) continue;
                const float e = float(strength * std::exp(-d2));
                z1.v[size_t(j) * kWide + i] += e;
                z2.v[size_t(j) * kWide + i] += e;
            }
    }
    // The air starts with six tenths of the water that it can hold. A world without water starts dry, or
    // this first water would fall as rain for months.
    const double damp = .6 * std::min(1., set.water / .1);
    for (int j = 0; j < wy; ++j)
        for (int i = 0; i < wx; ++i) {
            const size_t n = size_t(j) * wx + i;
            W.v[n] = float(damp * hold(T.v[n])) * fThin.v[n];
        }
    for (Field *f : {&ice, &liquid, &rain, &crowd}) std::fill(f->v.begin(), f->v.end(), 0.f);
    first = mFirst = true;
}

// Changes the cells of the water. Each field goes from the old map to the new one with the cubic curve,
// thus the storms stay where they are.
void Atmosphere::refine(int fine) {
    fine = fine >= 4 ? 4 : fine >= 2 ? 2 : 1; // the width of the map must stay a power of two
    if (wx == kWide * fine) return;
    m = fine;
    const int nx = kWide * m, ny = kHigh * m;
    for (Field *f : {&W, &ice, &liquid, &rain, &crowd}) {
        Field o;
        o.make(nx, ny);
        if (!f->v.empty())
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    const float x = (i + .5f) * float(f->nx) / float(nx) - .5f;
                    const float y = (j + .5f) * float(f->ny) / float(ny) - .5f;
                    o.v[size_t(j) * nx + i] = cubic(*f, stencilAt(x, y), true);
                }
        *f = std::move(o);
    }
    wx = nx;
    wy = ny;
    waterRow = rowsOf(wy);
    for (Field *f : {&fu1, &fv1, &fu2, &fv2, &fD, &fT, &fShower, &nW, &nIce, &nLiquid, &nCrowd, &cRain, &cOwn,
                     &cIn, &fThin, &fSeaT, &fSoil})
        f->make(wx, wy);
    cUsed = false;
    if (m > 1)
        flow.resize(wx, wy);
    else
        flow.reset(a, omega, dice.s * 31 + 5); // the cells are too wide for the small eddies
    ground(fSea, fHigh, wx, wy);
    for (size_t n = 0; n < fThin.v.size(); ++n) fThin.v[n] = float(std::exp(-fHigh.v[n] / iceHeight));
    seaYear = -1; // the maps of the sea must be read again
}

// ---- One step --------------------------------------------------------------------------------------

void Atmosphere::step(const StarLight &sun) {
    climate.make(set, sun);
    // The sea changes slowly, thus the map of its temperature lasts for three days.
    if (seaYear < 0 || std::fabs(sun.yearPart - seaYear) > .008) {
        seaYear = sun.yearPart;
        readSea(seaT, sun);
        readSea(fSeaT, sun);
        readSoil(fSoil, sun);
        // The mean of the sea within 30 degrees of the equator, for the hurricanes.
        double sum = 0, area = 0;
        for (int j = 0; j < kHigh; ++j)
            for (int i = 0; i < kWide && std::fabs(airRow[j].sin) < .5f; ++i) {
                const size_t n = size_t(j) * kWide + i;
                sum += double(sea.v[n]) * airRow[j].cos * seaT.v[n];
                area += double(sea.v[n]) * airRow[j].cos;
            }
        warmer = area > 0 ? std::max(0., sum / area - kTropics) : 0;
    }
    for (int n = 0; n < inner; ++n) advance(sun, n == 0);
}

void Atmosphere::advance(const StarLight &sun, bool stir) {
    findWinds();
    convect(sun);
    if (set.water > .1) moveCyclones();
    spreadOut(u1, fu1, true);
    spreadOut(v1, fv1, true);
    spreadOut(u2, fu2, true);
    spreadOut(v2, fv2, true);
    spreadOut(ahead, fD, false);
    spreadOut(T, fT, false);
    spreadOut(shower, fShower, false);
    addCycloneWinds();
    // The small eddies. They live for many hours, thus one step of them in each half hour is enough, also on
    // a planet that turns fast and needs shorter steps. From here on the water feels their wind too.
    if (stir) flow.move(kStep, fu1, fv1, fu2, fv2, z1, z2);
    for (const Gust &g : gusts) { // now the water gets the full wind of the hurricanes
        fu1.v[g.n] += g.u1;
        fv1.v[g.n] += g.v1;
        fu2.v[g.n] += g.u2;
        fv2.v[g.n] += g.v2;
    }
    flow.addWind(fu1, fv1);
    flow.addWind(fu2, fv2);
    moveWater(sun);
    sowPattern();
    moveAir(sun);
    remember();
    clock += dt;
}

// ---- The wind --------------------------------------------------------------------------------------

// A flow on a sphere is always the sum of a part that only turns and a part that only spreads out
// (Helmholtz). The stream function psi carries the first and the velocity potential chi the second. Each
// comes from one equation of Poisson. The two layers spread out against each other: +D above, -D below.
void Atmosphere::findWinds() {
    for (Field *f : {&z1, &z2, &D}) { // over a whole sphere, spin and spreading add up to nothing
        const float mean = float(areaMean(*f));
        for (float &x : f->v) x -= mean;
    }
    poisson.solve(z1.v, psi1.v);
    poisson.solve(z2.v, psi2.v);
    poisson.solve(D.v, chi.v);
    const double dl = 2 * k::pi / kWide, dp = k::pi / kHigh;
    float fast = 0;
    bool broken = false;
    for (int j = 0; j < kHigh; ++j) {
        const float ex = float(1 / (a * airRow[j].cos * 2 * dl)), ey = float(1 / (a * 2 * dp));
        for (int i = 0; i < kWide; ++i) {
            const size_t n = size_t(j) * kWide + i;
            // u = -d(psi)/dy + d(chi)/dx and v = d(psi)/dx + d(chi)/dy. Row j - 1 lies to the north.
            const float cx = (chi.at(i + 1, j) - chi.at(i - 1, j)) * ex;
            const float cy = (chi.at(i, j - 1) - chi.at(i, j + 1)) * ey;
            u1.v[n] = -(psi1.at(i, j - 1) - psi1.at(i, j + 1)) * ey + cx;
            v1.v[n] = (psi1.at(i + 1, j) - psi1.at(i - 1, j)) * ex + cy;
            u2.v[n] = -(psi2.at(i, j - 1) - psi2.at(i, j + 1)) * ey - cx;
            v2.v[n] = (psi2.at(i + 1, j) - psi2.at(i - 1, j)) * ex - cy;
            const float most = std::max(std::max(std::fabs(u1.v[n]), std::fabs(v1.v[n])),
                                        std::max(std::fabs(u2.v[n]), std::fabs(v2.v[n])));
            // A number that is not a number fails every comparison, thus the test asks for "smaller".
            broken =
                broken ||
                !(std::fabs(u1.v[n]) + std::fabs(v1.v[n]) + std::fabs(u2.v[n]) + std::fabs(v2.v[n]) < 1e4f) ||
                !(T.v[n] > 1 && T.v[n] < 1e4f);
            fast = std::max(fast, most);
        }
    }
    // Two brakes for extreme worlds. The Earth never comes near them: its jet stream blows at 40 to 90
    // m/s. The first one makes a wind slower that no planet has. The second one is a net for the case
    // that the numbers leave every sensible range: the wind starts again from zero.
    if (broken) {
        for (Field *f : {&z1, &z2, &D, &u1, &v1, &u2, &v2}) std::fill(f->v.begin(), f->v.end(), 0.f);
        for (float &x : T.v) x = x > 1 && x < 1e4f ? x : float(climate.meanNow() - drop);
        for (Field *f : {&W, &ice, &liquid, &crowd})
            for (float &x : f->v) x = x > -1e6f && x < 1e6f ? x : 0.f;
        storm.clear();
        evapPart = 1;
        first = true;
    } else if (fast > kMostWind) {
        for (Field *f : {&z1, &z2, &D, &u1, &v1, &u2, &v2})
            for (float &x : f->v) x *= float(kMostWind) / fast;
    }
    // The mean wind during the step, from the last three steps (Adams and Bashforth, third order). The
    // longest wave of a planet goes round it in one day. With the wind of the start of the step this wave
    // would grow without a limit. With only two steps it still grows a little, and on a planet that turns
    // 2.6 times as fast as the Earth it became a storm of 180 m/s over the poles. With three it cannot grow.
    if (first) {
        wasU1 = oldU1 = u1;
        wasV1 = oldV1 = v1;
        wasU2 = oldU2 = u2;
        wasV2 = oldV2 = v2;
        wasD = oldD = D;
        first = false;
    }
    ahead.v = D.v;
    auto middle = [](Field &now, Field &was, Field &old) {
        for (size_t n = 0; n < now.v.size(); ++n) {
            const float x = now.v[n];
            now.v[n] = (23 * x - 16 * was.v[n] + 5 * old.v[n]) / 12;
            old.v[n] = was.v[n];
            was.v[n] = x;
        }
    };
    middle(u1, wasU1, oldU1);
    middle(v1, wasV1, oldV1);
    middle(u2, wasU2, oldU2);
    middle(v2, wasV2, oldV2);
    middle(ahead, wasD, oldD);
}

// Brings a field from the cells of air to the finer cells of water, with the cubic curve. A straight line
// between the cells would give the wind a kink at each coarse row, and the kinks would draw a pattern of
// squares into the cloud.
void Atmosphere::spreadOut(const Field &coarse, Field &fine, bool wind) const {
    if (m == 1) {
        fine.v = coarse.v;
        return;
    }
    // The weights repeat after m cells, thus they are worked out once.
    Stencil at[4];
    for (int p = 0; p < m; ++p) at[p] = stencilAt((p + .5f) / m - .5f, (p + .5f) / m - .5f);
    parallelFor(
        wy,
        [&](int from, int to) {
            std::vector<float> row(kWide + 4);
            for (int j = from; j < to; ++j) {
                const Stencil &s = at[j % m];
                // 1. The four coarse rows around this row become one.
                for (int i = 0; i < kWide; ++i) {
                    float sum = 0;
                    for (int q = 0; q < 4; ++q) {
                        const int r = j / m + s.j0 - 1 + q;
                        // On the other side of a pole, "to the east" points the other way.
                        const float sign = wind && (r < 0 || r >= kHigh) ? -1.f : 1.f;
                        sum += sign * s.wy[q] * coarse.at(i, r);
                    }
                    row[i + 2] = sum;
                }
                row[0] = row[kWide];
                row[1] = row[kWide + 1];
                row[kWide + 2] = row[2];
                row[kWide + 3] = row[3];
                // 2. The four columns around each cell become one.
                float *out = &fine.v[size_t(j) * wx];
                for (int p = 0; p < m; ++p) {
                    const float *c = &row[2 + at[p].i0 - 1];
                    const float *w = at[p].wx;
                    for (int i = 0; i < kWide; ++i)
                        out[i * m + p] = w[0] * c[i] + w[1] * c[i + 1] + w[2] * c[i + 2] + w[3] * c[i + 3];
                }
            }
        },
        16);
}

// The way that the air of a cell came from, in cells of a map: it stood at (i + di, j + dj) one step ago.
// x and y are the way in radians. The planet is round, thus a wind to the east also moves the air a little
// toward the equator; the terms with the tangent hold this.
static inline void cameFrom(float x, float y, float tanLat, float cosLat, float perLon, float perLat,
                            float &di, float &dj) {
    // No wind crosses more than 86 degrees of latitude in one step. The limit keeps the place on the map,
    // also when a number is wrong: Field::index() can step over a pole only once.
    const float most = 1.5f * perLat;
    dj = std::min(std::max(-most, (y + .5f * x * x * tanLat) * perLat), most); // row 0 is in the north
    di = -(x / cosLat) * (1 - y * tanLat) * perLon;
}

// ---- Tall clouds ----------------------------------------------------------------------------------

// Works out how much rain the tall clouds of each cell of air must bring. They need two things: water,
// and ground so warm that a parcel of air from it arrives in the middle air warmer than its neighbours.
void Atmosphere::convect(const StarLight &sun) {
    const float sinSun = float(std::sin(sun.lat)), cosSun = float(std::cos(sun.lat));
    double lightning = 0;
    for (int j = 0; j < kHigh; ++j) {
        const Row &r = airRow[j];
        const float dayMean = float(SunClimate::dayLight(r.lat, sun.lat));
        const double area = r.cos * (2 * k::pi / kWide) * (k::pi / kHigh) * a * a;
        for (int i = 0; i < kWide; ++i) {
            const size_t n = size_t(j) * kWide + i;
            double water = 0;
            for (int q = 0; q < m; ++q)
                for (int p = 0; p < m; ++p) water += W.v[size_t(j * m + q) * wx + i * m + p];
            water /= m * m;
            tmp.v[n] = float(water); // moveAir() needs it again
            // Dry land is warmest two hours after noon, and most thunderstorms start then.
            const float noon =
                r.sin * sinSun + r.cos * cosSun * std::cos(float(lonOf(i, kWide) - sun.lon) - .6f);
            const double land =
                climate.land(r.sin, high.v[n]) + daySwing * sun.swing * (std::max(noon, 0.f) - dayMean);
            const double warmth = sea.v[n] * seaT.v[n] + (1 - sea.v[n]) * land;
            const double more = parcel(warmth) - T.v[n];
            unstable.v[n] = float(std::max(more, 0.));
            const double full = hold(T.v[n]) * std::exp(-high.v[n] / iceHeight);
            const double from = kTallAt - .02 * std::clamp(more, 0., 8.);
            shower.v[n] =
                more > 0 ? float(std::max(0., (water - from * full) / kTallTime * std::min(1., more / 2)))
                         : 0.f;
            // Lightning follows the rain of the tall clouds times the energy of the rising air (Romps and
            // others, 2014): each joule gives 1.3e-11 flashes. A cloud over the sea makes ten times fewer
            // flashes than one over land.
            const double energy = set.gravity * more / T.v[n] * .8 * R * climate.meanNow() / set.gravity;
            if (more > 0) lightning += tall.v[n] / 86400 * energy * (1 - .9 * sea.v[n]) * area;
        }
    }
    // Two layers of air know the energy only roughly. The factor .45 brings the Earth to the measured 44
    // flashes in each second (Christian and others, 2003).
    flashNow = lightning * 1.3e-11 * .45 * 60;
}

// How long a patch of the moving pattern lives at this latitude, s
static double crowdLife(double lat) { return kCrowdTime + (kStreakTime - kCrowdTime) * stormBelt(lat); }

// The pattern of wet and dry places.
//
// Tall clouds never stand evenly over a warm sea. They gather in groups, with clear air between them:
// one storm moistens the air for the next one and dries the air around it. The map of the air cannot
// carry this, thus a moving pattern does. Round patches of more and of less water appear at random places
// on the sphere, in three sizes. The wind carries them and pulls them apart, and they fade in some hours.
// The sum has no squares in it, because every patch is round and can stand anywhere.
void Atmosphere::sowPattern() {
    static const double sizes[3] = {950e3, 445e3, 200e3}, share[3] = {.47, .38, .15};
    // The sizes belong to the depth of the weather and not to the size of the planet: a cloud system is
    // some dozens of times as wide as it is deep. 8.4 km is the scale height of the Earth.
    const double deep = std::clamp(R * climate.meanNow() / std::max(set.gravity, .1) / 8400, .2, 4.);
    const double dp = k::pi / wy, dl = 2 * k::pi / wx, cell = a * dp;
    const double overlap = 3; // patches of one size over each point: enough to hide the single patch
    for (int s = 0; s < 3; ++s) {
        const double size = std::min(sizes[s] * deep, .5 * a);
        if (size < 1.3 * cell) continue; // smaller than the map can show
        const double each = overlap * 4 * a * a / (size * size) * dt / kCrowdTime; // new ones in this step
        const int count = int(each) + (dice.uniform() < each - std::floor(each) ? 1 : 0);
        const float strength = float(std::sqrt(10 * share[s] / overlap));
        for (int c = 0; c < count; ++c) {
            const double sinLat = dice.range(-1, 1), lat = std::asin(sinLat), lon = dice.range(-k::pi, k::pi);
            const double cosLat = std::cos(lat), wide = size * dice.range(.7, 1.3) / a;
            const float add = dice.uniform() < .5 ? -strength : strength;
            // A patch that lives longer needs fewer new ones to replace it.
            if (dice.uniform() > kCrowdTime / crowdLife(lat)) continue;
            const float perWide = float(1 / (wide * wide));
            const int j0 = std::max(0, int((k::pi / 2 - lat - wide) / dp)),
                      j1 = std::min(wy - 1, int((k::pi / 2 - lat + wide) / dp));
            for (int j = j0; j <= j1; ++j) {
                const Row &r = waterRow[j];
                // How far the patch reaches along this row, in cells.
                const double x = (std::cos(wide) - r.sin * sinLat) / std::max(1e-6, r.cos * cosLat);
                const double reach = x >= 1 ? 0 : x <= -1 ? k::pi : std::acos(x);
                const int half = int(reach / dl), mid = int((lon + k::pi) / dl);
                float *row = &crowd.v[size_t(j) * wx];
                const float dy = float(r.lat - lat), both = float(r.cos * cosLat);
                for (int i = mid - half; i <= mid + half && i < mid - half + wx; ++i) {
                    const float dx = float((i + .5) * dl - (lon + k::pi));
                    // The square of the distance on the sphere (haversine), for angles that are not large.
                    const float sx = std::sin(dx * .5f), sy = std::sin(dy * .5f);
                    const float d2 = 4 * (sy * sy + both * sx * sx) * perWide;
                    if (d2 < 1) row[i & crowd.mask] += add * (1 - d2) * (1 - d2);
                }
            }
        }
    }
    // The rules of the rain expect a pattern with the mean 0 and the width 1.
    double sum = 0, sum2 = 0, area = 0;
    for (int j = 0; j < wy; ++j) {
        double r1 = 0, r2 = 0;
        const float *row = &crowd.v[size_t(j) * wx];
        for (int i = 0; i < wx; ++i) {
            r1 += row[i];
            r2 += double(row[i]) * row[i];
        }
        sum += r1 * waterRow[j].cos;
        sum2 += r2 * waterRow[j].cos;
        area += double(waterRow[j].cos) * wx;
    }
    const double mean = sum / area, width = std::sqrt(std::max(sum2 / area - mean * mean, 1e-6));
    const float shift = float(-mean), scale = float(std::min(1 / width, 3.));
    for (float &x : crowd.v) x = (x + shift) * scale;
}

// ---- Hurricanes -----------------------------------------------------------------------------------

void Atmosphere::addCyclone(double lon, double lat, double wind) {
    storm.push_back({lon, lat, wind, std::clamp(180 + 6.5 * wind, 200., 650.) * 1e3, 0, wind, ++bornAll});
}

void Atmosphere::moveCyclones() {
    auto shearAt = [&](double lon, double lat) { // difference between the wind of the two layers, m/s
        return std::hypot(u1.where(lon, lat) - u2.where(lon, lat), v1.where(lon, lat) - v2.where(lon, lat));
    };
    // 1. Births. The index of Emanuel and Nolan (2004) says where a hurricane can start: warm sea, wet
    //    air, a low layer that already turns, and little difference between the winds of the two layers,
    //    because a strong difference blows the top off a young storm. The index is a rate; its scale is
    //    set so that the Earth gets about 85 storms in a year, as it does. "Warm" means warm in comparison
    //    with the other seas of the tropics, because these set the temperature of the high air everywhere
    //    (Vecchi and Soden, 2007). Thus a warmer planet has stronger hurricanes, but not more of them.
    double total = 0;
    static thread_local std::vector<double> part;
    part.assign(size_t(kWide) * kHigh, 0);
    for (int j = 0; j < kHigh; ++j) {
        const Row &r = airRow[j];
        const double deg = std::fabs(r.lat) * 180 / k::pi;
        if (deg < 5 || deg > 35) continue; // at the equator the planet does not turn under the air
        for (int i = 0; i < kWide; ++i) {
            const size_t n = size_t(j) * kWide + i;
            const double warmth = seaT.v[n] - warmer;
            if (sea.v[n] < .9f || warmth < 299.65) continue; // 26.5 degrees C on the Earth
            const double humid = std::min(1., tmp.v[n] / std::max(hold(T.v[n]), 1.));
            const double spin = 1e5 * std::fabs(2 * omega * r.sin + z2.v[n]);
            const double shear = std::hypot(u1.v[n] - u2.v[n], v1.v[n] - v2.v[n]);
            const double index = std::pow(spin, 1.5) * std::pow(humid * .7 / .5, 3.) *
                                 std::pow(Cyclone::limit(warmth) / 70, 3.) / std::pow(1 + .1 * shear, 2.);
            total += index * r.cos;
            part[n] = total;
        }
    }
    birthRate = total * .055 * (a / 6.371e6) * (a / 6.371e6);
    if (total > 0 && storm.size() < kMostCyclones && dice.uniform() < birthRate * dt / (365.25 * k::day)) {
        const double pick = dice.uniform() * total;
        for (size_t n = 0; n < part.size(); ++n)
            if (part[n] > 0 && part[n] >= pick) {
                const double lon = lonOf(int(n % kWide), kWide), lat = latOf(int(n / kWide), kHigh);
                bool close = false; // two storms cannot share the same sea
                for (const Cyclone &c : storm)
                    close |= std::hypot(c.lat - lat, std::remainder(c.lon - lon, 2 * k::pi)) < .25;
                if (!close) addCyclone(lon, lat, 14);
                break;
            }
    }

    // 2. Life. Each storm travels with the wind around it, and it also drifts slowly to the west and to
    //    the pole, because the turn of the planet is stronger on its polar side.
    for (size_t q = 0; q < storm.size();) {
        Cyclone &c = storm[q];
        const double side = c.lat > 0 ? 1 : -1;
        const double u = .4 * u1.where(c.lon, c.lat) + .6 * u2.where(c.lon, c.lat) - 1.2;
        const double v = .4 * v1.where(c.lon, c.lat) + .6 * v2.where(c.lon, c.lat) + side * 2.2;
        const double shear = shearAt(c.lon, c.lat), hours = dt / kHour;
        c.east = u;
        c.north = v;
        c.lat += v * dt / a;
        c.lon += u * dt / (a * std::cos(c.lat));
        c.lon -= std::floor((c.lon + k::pi) / (2 * k::pi)) * 2 * k::pi;
        c.age += dt;
        if (fSea.where(c.lon, c.lat) < .5) {
            // Over land the heat of the water is gone. The part of the wind above 13.7 m/s falls by half in
            // 7 hours (Kaplan and DeMaria, 1995). The rubbing at the ground takes 0.15 m/s more in each hour.
            // Only the part above 13.7 m/s may fall in this way. Without the max(), the rule would pull a
            // weak wind up again to 12.1 m/s, and the storm would never end.
            c.wind -= std::max(c.wind - 13.7, 0.) * (1 - std::exp(-.095 * hours)) + .15 * hours;
        } else {
            // Over water it grows toward the limit of this sea (DeMaria, 2009). A strong difference between
            // the two winds tears it apart: above 18 m/s the storm becomes weaker.
            // A sea below 26 degrees C feeds the storm less and less, and one of 22 degrees C not at all. But
            // the storm then ends in one or two days and not at once: its own turning keeps it alive, thus
            // it loses at most 5 % of its wind in one hour.
            const double t = fSeaT.where(c.lon, c.lat), fed = std::clamp((t - warmer - 295.15) / 4, 0., 1.);
            const double top = 12 + (Cyclone::limit(t, warmer) - 12) * fed;
            const double grow = std::clamp(.026 - .0022 * std::max(0., shear - 6), -.03, .026);
            c.wind += hours * c.wind * std::max(grow - .0417 * std::pow(c.wind / top, 2.5), -.05);
        }
        c.peak = std::max(c.peak, c.wind);
        const double want = std::clamp(180 + 6.5 * c.wind, 200., 650.) * 1e3;
        c.size += (want - c.size) * (1 - std::exp(-dt / (1.5 * k::day)));
        if (!(c.wind > 12) || std::fabs(c.lat) > 1.05) // too weak, or too far from the warm sea
            storm.erase(storm.begin() + q);
        else
            ++q;
    }
}

// Adds the wind, the rain and the inflow of the hurricanes to the maps of the water.
void Atmosphere::addCycloneWinds() {
    if (cUsed) {
        for (Field *f : {&cRain, &cOwn, &cIn}) std::fill(f->v.begin(), f->v.end(), 0.f);
        cUsed = false;
    }
    gusts.clear();
    const double dp = k::pi / wy, dl = 2 * k::pi / wx;
    for (const Cyclone &c : storm) {
        cUsed = true;
        const double side = c.lat > 0 ? 1 : -1, reach = 1.6 * c.size / a;
        const double sinLat = std::sin(c.lat), cosLat = std::cos(c.lat);
        // The wind round the eye at the distance r: fast near the middle, then falling slowly. The ring of
        // the fastest wind is only 40 km wide in nature; 70 km is the smallest ring that the map can hold.
        auto windAt = [&](double r) {
            const double q = r / 70e3;
            return c.wind * std::pow(2 * q / (1 + q * q), .62) *
                   std::clamp((1.6 * c.size - r) / (.6 * c.size), 0., 1.);
        };
        const double power = std::clamp((c.wind - 10) / 45, .1, 1.3);
        const double turned = clock * 2 * k::pi / (14 * kHour); // the arms go round in 14 hours
        const int j0 = std::max(0, int((k::pi / 2 - c.lat - reach) / dp)),
                  j1 = std::min(wy - 1, int((k::pi / 2 - c.lat + reach) / dp));
        for (int j = j0; j <= j1; ++j) {
            const Row &r = waterRow[j];
            const int half = std::min(wx / 2 - 1, int(reach / (dl * std::max(.05f, r.cos))) + 1);
            const int mid = int((c.lon + k::pi) / dl);
            for (int i = mid - half; i <= mid + half; ++i) {
                const double dx = (i + .5) * dl - (c.lon + k::pi), dy = r.lat - c.lat;
                const double h =
                    std::pow(std::sin(dy / 2), 2) + r.cos * cosLat * std::pow(std::sin(dx / 2), 2);
                const double dist = 2 * a * std::asin(std::min(1., std::sqrt(h)));
                if (dist > 1.6 * c.size) continue;
                // The direction from the middle of the storm to this cell, as parts to the east and to the
                // north in the middle. At the cell north points a little to another side, by 3 degrees at 600
                // km on 30 degrees north.
                double east = r.cos * std::sin(dx), north = r.sin * cosLat - r.cos * sinLat * std::cos(dx);
                const double len = std::max(1e-9, std::hypot(east, north));
                east /= len;
                north /= len;
                const double V = windAt(dist), in = .08 * V, out = .15 * V;
                const size_t n = size_t(j) * wx + size_t(i & crowd.mask);
                // Round the middle against the clock in the north, with the clock in the south. The low
                // wind also goes in, and the high wind goes out.
                const float u1_ = float(-north * side * V * .55 + east * out),
                            v1_ = float(east * side * V * .55 + north * out),
                            u2_ = float(-north * side * V - east * in),
                            v2_ = float(east * side * V - north * in);
                // The maps get only the wind of the shield, because the ink moves with it. advance() then
                // adds the rest, which waits in `gusts`. Read shieldTurn() in the header.
                const double part = dist / (kShieldWide * c.size),
                             turn = shieldTurn(c.wind) * dist / (1 + part * part) *
                                    std::clamp((1.6 * c.size - dist) / (.6 * c.size), 0., 1.);
                // What carries the ink here without the storm, see InkMaps::move()
                const float lift = .5f * float(stormBelt(r.lat)),
                            hold = float(shieldHold(c.strength(), dist / c.size));
                const float uInk = fu2.v[n] + lift * (fu1.v[n] - fu2.v[n]),
                            vInk = fv2.v[n] + lift * (fv1.v[n] - fv2.v[n]);
                const float us = hold * (float(c.east) - uInk) +
                                 float(turn * (-north * side + east * kShieldOut)),
                            vs = hold * (float(c.north) - vInk) +
                                 float(turn * (east * side + north * kShieldOut));
                fu1.v[n] += us;
                fv1.v[n] += vs;
                fu2.v[n] += us;
                fv2.v[n] += vs;
                gusts.push_back({n, u1_ - us, v1_ - vs, u2_ - us, v2_ - vs});
                // How fast the low air comes together here, 1/s: it brings the water for the rain.
                const double step = 10e3, wide = std::max(dist, 60e3);
                cIn.v[n] +=
                    float(.08 * (V / wide + (windAt(wide + step) - windAt(wide - step)) / (2 * step)));
                // Rain: a dense middle, and two arms that wind inward like the arms of a galaxy.
                const double b = dist / c.size, round_ = std::atan2(north, east) * side;
                const double arm = std::pow(
                    .5 + .5 * std::cos(2 * (round_ + 2.6 * std::log(std::max(dist, 3e4) / 1e5)) - turned),
                    2.);
                const double middle = std::exp(-std::pow(dist / (.33 * c.size), 2.)),
                             rest = std::exp(-b * b) * (1 - middle);
                // A strong storm also throws cloud outward: its arms go on beyond the edge of the shield.
                const double cast = 1 + power * glm::smoothstep(.6, 1.1, b);
                cRain.v[n] += float(power * (110 * middle + 55 * rest * arm * cast) / 86400);
                cOwn.v[n] = std::max(cOwn.v[n], float(std::min(1., 1.3 * std::exp(-b * b))));
            }
        }
    }
}

// ---- Water and cloud ------------------------------------------------------------------------------

void Atmosphere::moveWater(const StarLight &sun) {
    const float step = float(dt), way = float(dt / a);
    const float perLon = float(wx / (2 * k::pi)), perLat = float(wy / k::pi);
    const float sinSun = float(std::sin(sun.lat)), cosSun = float(std::cos(sun.lat));
    const float rainPart = float(1 - std::exp(-dt / kRainTime)),
                lowPart = float(1 - std::exp(-dt / kLowTime));
    const float share = 1.f / float(m * m), swing = float(daySwing * sun.swing), cold = float(lapse),
                under = float(drop);
    const float evapRate = float(p0 / R * 1.3e-3 * evapPart);
    const float perDay = 86400.f / step;
    // The mean of max(0, N - cut) for a pattern N of the width 1. Dividing by it makes the groups bring
    // exactly the rain that convect() asked for.
    const double cut = kCrowdCut;
    const float unit = float(
        1 / (std::exp(-cut * cut / 2) / std::sqrt(2 * k::pi) - cut * .5 * std::erfc(cut / std::sqrt(2.))));
    hour.resize(wx);
    for (int i = 0; i < wx; ++i) hour[i] = float(std::cos(lonOf(i, wx) - sun.lon - .52)); // two hours late
    std::fill(heat.v.begin(), heat.v.end(), 0.f);
    std::fill(tall.v.begin(), tall.v.end(), 0.f);
    std::vector<double> rowRain(wy, 0), rowEvap(wy, 0);

    // Each worker takes whole rows of air, because the rows of water below them add to the same cells.
    parallelFor(
        kHigh,
        [&](int from, int to) {
            for (int j = from * m; j < to * m; ++j) {
                const Row &r = waterRow[j];
                const float dayMean = float(SunClimate::dayLight(r.lat, sun.lat));
                const float year = float(climate.yearMean(r.sin)), season = float(climate.landNow) * r.sin;
                const float near_ = float(climate.landNear), frost = float(climate.ice);
                const float up0 = r.sin * sinSun, up1 = r.cos * cosSun;
                // In the tropics the pattern moves with the low wind. In the storm belts it moves with the
                // mean of both layers, which is also the speed of a storm.
                const float belt = float(stormBelt(r.lat)),
                            crowdKeep = float(std::exp(-dt / crowdLife(r.lat)));
                for (int i = 0; i < wx; ++i) {
                    const size_t n = size_t(j) * wx + i, over = size_t(j / m) * kWide + i / m;
                    const float U1 = fu1.v[n], V1 = fv1.v[n], U2 = fu2.v[n], V2 = fv2.v[n], air = fT.v[n];
                    const float water = fSea.v[n], height = fHigh.v[n], thin = fThin.v[n];

                    // 1. The wind brings the water, the cloud and the pattern. The low wind carries the
                    //    vapour and the drops, the high wind carries the ice. Low air that flows together
                    //    piles its water up.
                    float di, dj;
                    cameFrom(U2 * way, V2 * way, r.tan, r.cos, perLon, perLat, di, dj);
                    const Stencil low = stencilAt(i + di, j + dj);
                    cameFrom(U1 * way, V1 * way, r.tan, r.cos, perLon, perLat, di, dj);
                    const Stencil top = stencilAt(i + di, j + dj);
                    const float gather = std::min(std::max((fD.v[n] + cIn.v[n]) * step, -.2f), .2f);
                    float w = cubic(W, low, true) * (1 + gather);
                    float drops = linear(liquid, low);
                    float frozen = cubic(ice, top, true);
                    float N;
                    if (belt > 0) {
                        const float lift = .5f * belt;
                        cameFrom((U2 + lift * (U1 - U2)) * way, (V2 + lift * (V1 - V2)) * way, r.tan, r.cos,
                                 perLon, perLat, di, dj);
                        N = cubic(crowd, stencilAt(i + di, j + dj), true) * crowdKeep;
                    } else
                        N = cubic(crowd, low, true) * crowdKeep;
                    nCrowd.v[n] = N;
                    // The same pattern as a factor for the cloud, with the mean 1: more than a quarter of the
                    // area gets nothing, and the wet patches get two or three times as much.
                    const float patch = std::min(std::max(.62f + .95f * N, 0.f), 3.2f) * 1.305f;

                    // 2. The ground: the measured sea, or land that the sun heats by day.
                    const float always = std::min(std::max((267 - (year - cold * height)) * .125f, 0.f), 1.f);
                    const float land = year - frost * always + season * (1 - .5f * always) + near_ -
                                       cold * height + swing * (std::max(up0 + up1 * hour[i], 0.f) - dayMean);
                    const float warmth =
                        std::max(water * fSeaT.v[n] + (1 - water) * land, float(SunClimate::kColdest));
                    // The most water that this column can hold, and the part of it that is there.
                    const float full = lookUp(holdTable, air) * thin, part = w / std::max(full, 1e-6f);

                    // 3. Evaporation. The wind takes more water from a warm sea into dry air. Land gives what
                    //    its soil and its plants have (see readSoil).
                    const float speed = std::sqrt(.5f * (U2 * U2 + V2 * V2) + 42.f);  // 6.5 m/s of gusts
                    const float near2 = .5f * (warmth + air + under - cold * height); // the air at the ground
                    const float want = lookUp(wetTable, warmth) -
                                       (.5f + .42f * std::min(part, 1.f)) * lookUp(wetTable, near2);
                    const float evap =
                        evapRate / warmth * speed * fSoil.v[n] * std::max(want, 0.f); // kg/m^2/s
                    w += evap * step;

                    // 4. Rain of tall clouds. Groups of thunderstorms stand where the pattern is wet; the
                    //    rest falls as showers everywhere. A hurricane owns the air around it.
                    const float rises =
                        std::min(std::max((fD.v[n] + cIn.v[n]) / float(kFullRise), -1.f), 1.f);
                    const float free = 1 - cOwn.v[n],
                                ask = std::min(std::max(fShower.v[n], 0.f) * step, .1f * w);
                    const float groups = float(kGroups) * std::min(std::max((full - 25) / 25, 0.f), 1.f);
                    const float group =
                        std::min(ask * groups * unit * std::max(0.f, N - float(cut)), .3f * w) * free;
                    const float single =
                        ask * (1 - groups) * std::min(std::max((part - .6f) * 5, 0.f), 1.5f) * free;
                    const float cyclone = std::min(cRain.v[n] * step, .3f * w);
                    float fall = group + single + cyclone;
                    w -= fall;

                    // 5. Rain of wide rising air: fronts, the middle of a low, the side of a mountain that
                    //    faces the wind.
                    const float limit = (float(kRainAt) - float(kRainRise) * std::max(rises, 0.f)) * full;
                    float wide = 0;
                    if (w > limit) {
                        wide = (w - limit) * rainPart;
                        w -= wide;
                        fall += wide;
                    }

                    // 6. High cloud: the ice that the rain leaves. Air that sinks dries it out faster.
                    //    A front lifts the air to the top of the weather and leaves much ice, in threads that
                    //    the wind has pulled. A mountain lifts only the low air, thus its rain leaves a
                    //    quarter of that. The last thin veil evaporates, in dry air within an hour or two.
                    const float falls = 1 + std::max(frozen, 0.f) * free * (1 - belt) / kIceThick;
                    const float life = kIceLife * (rises > 0 ? 1.f : 1 + .5f * rises) / falls;
                    frozen = frozen / (1 + step / life) - kIceDry * step * (1.2f - std::min(part, 1.f));
                    const float up = std::max(rises, 0.f), thread = patch + up * .4f * (1 - patch);
                    frozen = std::max(frozen, 0.f) + kIceTall * group + kIceStorm * cyclone +
                             kIceWide * (wide * (.25f + .75f * up) * thread + .17f * single * patch);

                    // 7. Low cloud. Drops stand where the column is nearly full, most of all where it rises.
                    //    A second kind lies over a cold sea under warm sinking air: the air above works as a
                    //    lid, and the damp air below it cannot escape (Klein and Hartmann, 1993). The moving
                    //    pattern breaks both kinds into fields. Cold air holds little water, thus its cloud
                    //    is thin.
                    const float near3 = w / std::max(float(kRainAt) * full, 1e-6f);
                    const float x = std::min(std::max((near3 - kLowFrom) / (1 - kLowFrom), 0.f), 1.f);
                    float have = kLowMost * x * x *
                                 (rises > 0 ? kLowStill + (1 - kLowStill) * rises : kLowStill * (1 + rises));
                    const float lid = air + under - fSeaT.v[n];
                    have += water * kDeck * std::min(std::max(.1f + .1f * lid, 0.f), 1.f) *
                            std::min(std::max(.6f - .8f * rises, 0.f), 1.f) * std::min(near3 / .6f, 1.f);
                    have *= patch * std::min(1.f, std::sqrt(full / 12));
                    // The closed sheet. The pattern only makes it a little thicker or thinner.
                    have = std::max(have, water * kSheet * std::min(std::max((lid - kLid) * .25f, 0.f), 1.f) *
                                              std::min(std::max(.3f - 1.2f * rises, 0.f), 1.f) *
                                              std::min(near3 / .6f, 1.f) * std::max(.85f + .2f * N, .4f));
                    drops += (have - drops) * lowPart;

                    nW.v[n] = w;
                    nIce.v[n] = frozen;
                    nLiquid.v[n] = drops;
                    rain.v[n] = fall * perDay;
                    heat.v[over] += fall / step * float(latent) * share;
                    tall.v[over] += (group + single) * perDay * share;
                    rowRain[j] += rain.v[n];
                    rowEvap[j] += evap;
                }
            }
        },
        2);
    W.v.swap(nW.v);
    liquid.v.swap(nLiquid.v);
    crowd.v.swap(nCrowd.v);
    // Ice spreads out a little by itself: the wind inside a cell is not the same everywhere.
    laplaceCells(nIce, ice);
    for (size_t n = 0; n < ice.v.size(); ++n) ice.v[n] = nIce.v[n] + .04f * ice.v[n];

    double area = 0;
    rainNow = evapNow = 0;
    for (int j = 0; j < wy; ++j) {
        rainNow += rowRain[j] * waterRow[j].cos;
        evapNow += rowEvap[j] * 86400 * waterRow[j].cos;
        area += double(waterRow[j].cos) * wx;
    }
    rainNow /= area;
    evapNow /= area;
    // The light of the star can evaporate only so much water. When the wind asks for more, every place
    // gets a smaller part in the next step.
    evapPart = std::clamp(evapPart * evapMost / std::max(evapNow, 1e-9), .05, 1.);
}

// ---- The air --------------------------------------------------------------------------------------

void Atmosphere::moveAir(const StarLight &sun) {
    (void)sun;
    const float step = float(dt), way = float(dt / a);
    const float perLon = float(kWide / (2 * k::pi)), perLat = float(kHigh / k::pi);
    const double dl = 2 * k::pi / kWide, dp = k::pi / kHigh;

    // 1. Heat. `heat` already holds the heat of the rain. No cell of air may gain more than 40 K in one
    //    day from it; the wettest cell of the Earth gains 25 K. The ground adds the rest: the middle air
    //    goes toward the temperature that belongs to the ground below it.
    for (float &x : heat.v) x = std::min(x, float(40 / k::day));
    double gain = 0, area = 0, target = 0;
    const double T0 = climate.meanNow();
    for (int j = 0; j < kHigh; ++j) {
        const Row &r = airRow[j];
        double g = 0, t = 0;
        for (int i = 0; i < kWide; ++i) {
            const size_t n = size_t(j) * kWide + i;
            double land = climate.land(r.sin, high.v[n]);
            // Hot dry ground heats only a shallow layer of air, not the middle of it. Air over a desert
            // also loses more heat to space, because no vapour holds it back.
            if (land > T0 + 11) land = T0 + 11 + .25 * (land - T0 - 11);
            const double humid = tmp.v[n] / std::max(hold(T.v[n]) * std::exp(-high.v[n] / iceHeight), 1e-6);
            land += -10 * std::clamp((.5 - humid) / .5, 0., 1.) + .0015 * high.v[n];
            // Ice on the sea keeps the warmth of the water away from the air.
            double water = seaT.v[n];
            if (water < 271.6) water = std::min(water, std::max(land, water - 8));
            double base = sea.v[n] * water + (1 - sea.v[n]) * land;
            // Over very cold ground the air is warmer than the ground (an inversion), thus the middle air
            // of a polar winter never becomes as cold as the ground would make it.
            if (base < T0 - 20) base = T0 - 20 + .1 * (base - T0 + 20);
            base -= drop;
            const double d = base - T.v[n];
            heat.v[n] += float(d / (d > 0 ? kWarmTime : kCoolTime));
            g += heat.v[n];
            t += base;
        }
        gain += g * r.cos;
        target += t * r.cos;
        area += double(r.cos) * kWide;
    }
    gain /= area;
    // The planet loses all this heat to space again. Warm air sends out more than cold air, thus the loss
    // falls mostly on the warm belts. The mean temperature of the air follows the ground: 1 K above it,
    // which is the work of the tall clouds.
    const double mean = target / area + 1;
    auto shine = [&](float t) { return std::clamp((t - .78 * mean) / (.22 * mean), .1, 2.); };
    double all = 0;
    for (int j = 0; j < kHigh; ++j) {
        double g = 0;
        for (int i = 0; i < kWide; ++i) g += shine(T.v[size_t(j) * kWide + i]);
        all += g * airRow[j].cos;
    }
    const double lose = (gain + (areaMean(T) - mean) / (10 * k::day)) / (all / area);

    // 2. The wind carries the spin, the spreading and the heat. Each cell looks back along the wind. The
    //    spin of the planet travels with the air: air that goes north keeps the slower turn of the south.
    parallelFor(
        kHigh,
        [&](int from, int to) {
            for (int j = from; j < to; ++j) {
                const Row &r = airRow[j];
                for (int i = 0; i < kWide; ++i) {
                    const size_t n = size_t(j) * kWide + i;
                    float di, dj;
                    auto turn = [&](float back) { // change of the turn of the planet along the way, 1/s
                        return float(2 * omega * (std::sin(r.lat - back * dp) - r.sin));
                    };
                    cameFrom(u1.v[n] * way, v1.v[n] * way, r.tan, r.cos, perLon, perLat, di, dj);
                    n1.v[n] =
                        cubic(z1, stencilAt(i + di, j + dj), false) + turn(dj) - step * z1.v[n] * ahead.v[n];
                    cameFrom(u2.v[n] * way, v2.v[n] * way, r.tan, r.cos, perLon, perLat, di, dj);
                    n2.v[n] =
                        cubic(z2, stencilAt(i + di, j + dj), false) + turn(dj) + step * z2.v[n] * ahead.v[n];
                    cameFrom(.5f * (u1.v[n] + u2.v[n]) * way, .5f * (v1.v[n] + v2.v[n]) * way, r.tan, r.cos,
                             perLon, perLat, di, dj);
                    const Stencil s = stencilAt(i + di, j + dj);
                    nD.v[n] = cubic(D, s, false);
                    nT.v[n] = cubic(T, s, false) + step * float(heat.v[n] - lose * shine(T.v[n]));
                }
            }
        },
        4);

    // 3. Mountains. Wind that climbs is pressed flat and loses spin; behind the mountain it gets the spin
    //    back. This makes the long standing waves behind the Rocky Mountains and Tibet. The air also takes
    //    its speed with it when it goes from one layer to the other.
    const double layer = .65 * R * T0 / std::max(set.gravity, .1); // depth of the low layer, m
    for (size_t n = 0; n < flowU.v.size(); ++n) {
        flowU.v[n] = ahead.v[n] * .5f * (u1.v[n] - u2.v[n]);
        flowV.v[n] = ahead.v[n] * .5f * (v1.v[n] - v2.v[n]);
    }
    for (int j = 0; j < kHigh; ++j) {
        const Row &r = airRow[j];
        const float f = float(2 * omega * r.sin);
        const float ex = float(1 / (2 * dl * a * r.cos)), ey = float(1 / (2 * dp * a)), ec = ey / r.cos;
        // Over a pole, "to the east" points the other way.
        const float cn = j ? airRow[j - 1].cos : -r.cos, cs = j < kHigh - 1 ? airRow[j + 1].cos : -r.cos;
        for (int i = 0; i < kWide; ++i) {
            const size_t n = size_t(j) * kWide + i;
            auto H = [&](int p, int q) { return std::min(2500.f, high.at(p, q)); };
            const float climb =
                u2.v[n] * (H(i + 1, j) - H(i - 1, j)) * ex + v2.v[n] * (H(i, j - 1) - H(i, j + 1)) * ey;
            n2.v[n] -= step * f * .5f * climb / float(layer);
            const float curl = (flowV.at(i + 1, j) - flowV.at(i - 1, j)) * ex -
                               (flowU.at(i, j - 1) * cn - flowU.at(i, j + 1) * cs) * ec;
            n1.v[n] -= step * curl;
            n2.v[n] -= step * curl;
        }
    }

    // 4. Pressure and the turn of the planet, half implicit. Warm air stands higher and pushes the high
    //    layer outward; the turn of the planet bends this flow until the two forces balance. A gravity
    //    wave crosses a cell in an hour, thus an open step would blow up. With the spin and the heat of
    //    the end of the step, the four equations become one equation of Helmholtz for D:
    //        (1 + f^2 dt^2) D - G S dt^2 laplace(D) = D* + dt [ f Z* - beta U - G laplace(T*) + curved ]
    laplaceSphere(nT, tmp2, a);
    const float per = float(-1 / (G * S * dt * dt));
    for (int j = 0; j < kHigh; ++j) {
        const Row &r = airRow[j];
        const float f = float(2 * omega * r.sin), beta = float(2 * omega * r.cos / a);
        const float ex = float(1 / (2 * dl * a * r.cos)), ey = float(1 / (2 * dp * a));
        for (int i = 0; i < kWide; ++i) {
            const size_t n = size_t(j) * kWide + i;
            float force =
                f * .5f * (n1.v[n] - n2.v[n]) - beta * .5f * (u1.v[n] - u2.v[n]) - float(G) * tmp2.v[n];
            if (j > 1 && j < kHigh - 2) { // a flow in a tight curve needs a deeper low
                auto curved = [&](const Field &u, const Field &v) {
                    const float ux = (u.at(i + 1, j) - u.at(i - 1, j)) * ex,
                                vx = (v.at(i + 1, j) - v.at(i - 1, j)) * ex;
                    const float uy = (u.at(i, j - 1) - u.at(i, j + 1)) * ey,
                                vy = (v.at(i, j - 1) - v.at(i, j + 1)) * ey;
                    return 2 * (ux * vy - uy * vx);
                };
                force += .5f * (curved(u1, v1) - curved(u2, v2));
            }
            const float rub = 1 - step * .5f * rough.v[n] / float(kRubTime);
            rhs[n] = per * (nD.v[n] * rub + step * force);
        }
    }
    helmholtz.solve(rhs, D.v);
    for (int j = 0; j < kHigh; ++j) {
        // Nothing pushes the air over the equator to the east, thus it cannot go round much faster than the
        // ground below it (Hide, 1969). A model with only two layers does not know this (Suarez and Duffy,
        // 1992): on a planet with a large tilt it makes a jet of 170 m/s there. Where the high wind passes 40
        // m/s, the low layer takes it over. The wind over the equator of the Earth never comes near this
        // value.
        const float f = float(2 * omega * airRow[j].sin), y = airRow[j].lat / .25f, near0 = std::exp(-y * y);
        for (int i = 0; i < kWide; ++i) {
            const size_t n = size_t(j) * kWide + i;
            T.v[n] = nT.v[n] - step * float(S) * D.v[n]; // rising air cools, sinking air warms
            float high_ = n1.v[n] - step * f * D.v[n];
            float low = (n2.v[n] + step * f * D.v[n]) / (1 + step * rough.v[n] / float(kRubTime));
            // Tall clouds carry the wind of one layer into the other.
            const float over = near0 * std::max(u1.v[n] - 40, 0.f) / 10;
            const float mix =
                .5f * (high_ - low) *
                std::min(.5f, step / float(kMixTime) * tall.v[n] / 10 + step / float(k::day) * over);
            z1.v[n] = high_ - mix;
            z2.v[n] = low + mix;
        }
    }
    const float strength = float(kFilter * dt / 1800);
    for (Field *f : {&z1, &z2, &T, &D}) hyperFilter(*f, tmp, tmp2, strength);
}

// ---- What the weather is like -----------------------------------------------------------------------

// Keeps means over about five days along each circle of latitude. One moment of weather says little about
// a climate: a single storm can put a week of rain on one place.
void Atmosphere::remember() {
    if (mFirst)
        for (auto *v : {&mRain, &mCloud, &mU1, &mU2, &mT}) v->assign(kHigh, 0);
    const double part = mFirst ? 1 : 1 - std::exp(-dt / (5 * k::day));
    mFirst = false;
    for (int j = 0; j < kHigh; ++j) {
        double r = 0, c = 0, a1 = 0, a2 = 0, t = 0;
        for (int q = 0; q < m; ++q)
            for (int i = 0; i < wx; ++i) {
                const size_t n = size_t(j * m + q) * wx + i;
                r += rain.v[n];
                c += brightness(liquid.v[n], ice.v[n]);
            }
        for (int i = 0; i < kWide; ++i) {
            const size_t n = size_t(j) * kWide + i;
            a1 += u1.v[n];
            a2 += u2.v[n];
            t += T.v[n];
        }
        const double cells = double(wx) * m;
        mRain[j] += (r / cells - mRain[j]) * part;
        mCloud[j] += (c / cells - mCloud[j]) * part;
        mU1[j] += (a1 / kWide - mU1[j]) * part;
        mU2[j] += (a2 / kWide - mU2[j]) * part;
        mT[j] += (t / kWide - mT[j]) * part;
    }
}

double Atmosphere::rowMean(const std::vector<double> &v, double latFrom, double latTo) const {
    double sum = 0, area = 0;
    for (size_t j = 0; j < v.size(); ++j) {
        const double deg = airRow[j].lat * 180 / k::pi;
        if (deg < latFrom || deg > latTo) continue;
        sum += v[j] * airRow[j].cos;
        area += airRow[j].cos;
    }
    return area > 0 ? sum / area : 0;
}

double Atmosphere::rainBetween(double from, double to) const { return rowMean(mRain, from, to); }

double Atmosphere::cloudBetween(double from, double to) const { return rowMean(mCloud, from, to); }

double Atmosphere::lowWind(double from, double to) const { return rowMean(mU2, from, to); }

double Atmosphere::highWind(double from, double to) const { return rowMean(mU1, from, to); }

double Atmosphere::middleAir(double from, double to) const { return rowMean(mT, from, to); }

double Atmosphere::fastest() const {
    double best = 0;
    for (size_t n = 0; n < u1.v.size(); ++n) best = std::max(best, double(std::hypot(u1.v[n], v1.v[n])));
    return best;
}

double Atmosphere::brightnessAt(double lon, double lat) const {
    return brightness(liquid.where(lon, lat), ice.where(lon, lat));
}

double Atmosphere::cloudOver(bool wantSea, double latFrom, double latTo) const {
    double sum = 0, area = 0;
    for (int j = 0; j < wy; ++j) {
        const double deg = waterRow[j].lat * 180 / k::pi;
        if (deg < latFrom || deg > latTo) continue;
        for (int i = 0; i < wx; ++i) {
            const size_t n = size_t(j) * wx + i;
            if (wantSea ? fSea.v[n] < .9f : fSea.v[n] > .1f) continue;
            sum += brightness(liquid.v[n], ice.v[n]) * waterRow[j].cos;
            area += waterRow[j].cos;
        }
    }
    return area > 0 ? sum / area : 0;
}

double Atmosphere::rainSlope(bool climbing) const {
    // Only steep ground counts: 3 m of height for each kilometre, with a wind that crosses it.
    const double dl = 2 * k::pi / wx, dp = k::pi / wy;
    double sum = 0, area = 0;
    for (int j = 2; j < wy - 2; ++j) {
        const Row &r = waterRow[j];
        if (r.cos < .3f) continue;
        for (int i = 0; i < wx; ++i) {
            const size_t n = size_t(j) * wx + i;
            const double gx = (fHigh.at(i + 1, j) - fHigh.at(i - 1, j)) / (2 * dl * a * r.cos);
            const double gy = (fHigh.at(i, j - 1) - fHigh.at(i, j + 1)) / (2 * dp * a);
            const double climb = fu2.v[n] * gx + fv2.v[n] * gy; // m/s upward
            if (std::hypot(gx, gy) < .003 || (climbing ? climb < .008 : climb > -.008)) continue;
            sum += rain.v[n] * r.cos;
            area += r.cos;
        }
    }
    return area > 0 ? sum / area : 0;
}

std::vector<Atmosphere::Low> Atmosphere::lows(double least) const {
    std::vector<Low> out;
    for (int j = 3; j < kHigh - 3; ++j) {
        const double deg = std::fabs(airRow[j].lat) * 180 / k::pi;
        if (deg < 25 || deg > 75) continue;
        const float side = airRow[j].lat > 0 ? 1.f : -1.f;
        for (int i = 0; i < kWide; ++i) {
            const float here = side * z2.at(i, j);
            if (here < float(least * std::max(omega / 7.292e-5, .25))) continue; // a weak low makes no storm
            bool top = true;
            for (int q = -2; q <= 2 && top; ++q)
                for (int p = -3; p <= 3 && top; ++p)
                    if ((p || q) && side * z2.at(i + p, j + q) > here) top = false;
            if (top) out.push_back({lonOf(i, kWide), airRow[j].lat, here});
        }
    }
    return out;
}

// How broken the cloud is: smooth in a closed sheet and in the ice of a front, lumpy where towers rise and in
// the open fields of low cloud over the sea.
float Atmosphere::brokenAt(int i, int j) const {
    const size_t n = size_t(j) * wx + i;
    const float towers = tall.sample((i + .5f) / m - .5f, (j + .5f) / m - .5f);
    const float sinks = std::clamp(-fD.v[n] / float(kFullRise), 0.f, 1.f);
    const float lid = fT.v[n] + float(drop) - fSeaT.v[n];
    const float sheet =
        std::min(liquid.v[n] / 4, 1.f) * fSea.v[n] * std::clamp((lid - kLid) * .25f, 0.f, 1.f);
    const float open = .7f * sinks * fSea.v[n] * (1 - sheet);
    return std::min(1.f, .2f * (1 - sheet) + .8f * std::max(std::min(towers / 6, 1.f), open));
}

float Atmosphere::seen(float lowDepth, float iceDepth, float broken) {
    float sum = 0;
    for (float share : kShares) sum += shown(lowDepth, iceDepth, broken, share);
    return sum / std::size(kShares);
}

WeatherReport Atmosphere::report() const {
    WeatherReport r;
    double area = 0, white = 0, covered = 0, vapour = 0, warm = 0;
    for (int j = 0; j < wy; ++j) {
        const Row &row = waterRow[j];
        double w = 0, c = 0, v = 0, g = 0;
        for (int i = 0; i < wx; ++i) {
            const size_t n = size_t(j) * wx + i;
            // The white part needs many steps, thus only one pixel of each cell of air counts.
            if (i % m == 0 && j % m == 0) w += seen(liquid.v[n], ice.v[n], brokenAt(i, j)) * float(m * m);
            c += liquid.v[n] + ice.v[n] > .3f; // the thinnest cloud that a satellite can see
            v += W.v[n];
            g += fSea.v[n] * fSeaT.v[n] +
                 (1 - fSea.v[n]) * (climate.land(row.sin, fHigh.v[n]) - lapse * fHigh.v[n]);
        }
        white += w * row.cos;
        covered += c * row.cos;
        vapour += v * row.cos;
        warm += g * row.cos;
        area += double(row.cos) * wx;
    }
    r.white = white / area;
    r.cloudy = covered / area;
    r.vapour = vapour / area;
    r.ground = warm / area;
    r.rain = rainNow;
    r.wind = fastest();
    r.lows = int(lows().size());
    for (const Cyclone &c : storm) r.hurricanes += c.wind > 33;
    r.flashes = flashNow;
    return r;
}

// ---- The picture ----------------------------------------------------------------------------------

void Atmosphere::paint(std::vector<uint8_t> &sky, std::vector<uint8_t> &winds) const {
    sky.resize(size_t(wx) * wy * 4);
    winds.resize(size_t(kWide) * kHigh * 4);
    auto byte = [](float v) { return uint8_t(std::min(std::max(v * 255.f + .5f, 0.f), 255.f)); };
    parallelFor(
        wy,
        [&](int from, int to) {
            std::vector<float> line[4];
            for (auto &l : line) l.resize(wx);
            for (int j = from; j < to; ++j) {
                const Row &r = waterRow[j];
                for (int i = 0; i < wx; ++i) {
                    const size_t n = size_t(j) * wx + i;
                    const float x = (i + .5f) / m - .5f, y = (j + .5f) / m - .5f;
                    const float warm = unstable.sample(x, y);
                    line[0][i] = liquid.v[n];
                    line[1][i] = ice.v[n];
                    line[2][i] = brokenAt(i, j);
                    // Thunder: heavy rain out of very unstable air, nearly all of it over land.
                    line[3][i] =
                        std::min(rain.v[n] / 60, 1.f) * std::min(warm / 6, 1.f) * (1 - .88f * fSea.v[n]);
                }
                // Near a pole the cells are narrow wedges, and the smallest pattern would look like the
                // spokes of a wheel. A mean along the row makes each pixel as wide as it is high.
                if (const int wide = std::min(wx / 4, int(.35f / std::max(r.cos, .001f))); wide > 1)
                    for (auto &l : line) {
                        std::vector<float> sum(wx * 2 + 1, 0.f);
                        for (int i = 0; i < wx * 2; ++i) sum[i + 1] = sum[i] + l[i % wx];
                        for (int i = 0; i < wx; ++i)
                            l[(i + wide / 2) % wx] = (sum[i + wide] - sum[i]) / float(wide);
                    }
                uint8_t *out = &sky[size_t(j) * wx * 4];
                for (int i = 0; i < wx; ++i, out += 4) {
                    out[0] = byte(std::sqrt(std::max(line[0][i], 0.f) / float(Weather::kDepthMax)));
                    out[1] = byte(std::sqrt(std::max(line[1][i], 0.f) / float(Weather::kDepthMax)));
                    out[2] = byte(line[2][i]);
                    out[3] = byte(line[3][i]);
                }
            }
        },
        16);
    auto speed = [](float v) {
        return uint8_t(std::min(std::max(v / float(Weather::kWindUnit) + 128.5f, 0.f), 255.f));
    };
    for (size_t n = 0; n < u1.v.size(); ++n) {
        winds[n * 4 + 0] = speed(u2.v[n]);
        winds[n * 4 + 1] = speed(v2.v[n]);
        winds[n * 4 + 2] = speed(u1.v[n]);
        winds[n * 4 + 3] = speed(v1.v[n]);
    }
}
} // namespace qc
