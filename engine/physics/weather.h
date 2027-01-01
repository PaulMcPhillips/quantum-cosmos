// Weather on a planet and hot plasma on a star. Both run on a map of longitude and latitude and hold no
// graphics code: each gives a small picture of bytes that the renderer sends to the GPU as a texture.
//
// This file holds what all of them share: the numbers that describe a planet and its star, the ground,
// the measured climate of the Earth, and `Weather`, the one class that the renderer uses. Behind it
// stand two models, because there are two kinds of air:
//
//   atmosphere.h  a world with a ground: the Earth, Mars, the worlds that the player makes
//   bands.h       a world of bands: the giant planets
//
// The model of the star is a short form of Rayleigh-Benard convection: hot plasma rises, spreads out at
// the surface, cools and sinks again in dark lanes.
#pragma once
#include "ink.h"
#include "solar.h" // BodyInfo: the measured values of a real body
#include "sphere.h"
#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace qc {

// ---- The ground under the air --------------------------------------------------------------------

// What lies under each cell of the map: how much of it is open water, and how high the land stands.
// The air needs both. Water evaporates from a sea and almost not at all from dry ground, thus a sea
// feeds the clouds. Land has little heat to store, thus it becomes much hotter by day than a sea and
// drives a flow of its own. A mountain lifts the wind that blows against it, and air that is lifted
// loses its water: this is the reason why rain falls on the windward side of every mountain range.
struct Surface {
    int nx = 0, ny = 0;
    std::vector<float> sea;    // 0 = all land, 1 = all open water
    std::vector<float> height; // metres above the sea, never below 0

    bool ready() const { return nx > 0; }

    float seaAt(int i, int j) const { return sea[size_t(j) * nx + i]; }

    float heightAt(int i, int j) const { return height[size_t(j) * nx + i]; }

    // The real Earth, from data/earth_height.bin. An empty result means that the file is missing.
    static Surface earth(int nx, int ny);

    // A world that nobody measured: continents from smooth noise. `seaPart` is the part of the surface
    // that the water covers, and `relief` the height of its mountains in metres.
    static Surface invent(double seaPart, double relief, uint64_t seed, int nx, int ny);
};

// ---- The measured climate of the Earth -------------------------------------------------------------
//
// Two sets of measurements, one file. Neither is a model: both are what instruments recorded.
//
//   sea surface temperature  NOAA Optimum Interpolation v2, the mean of each month over 1981 to 2010,
//                            one degree of latitude and longitude. Ships, buoys and satellites.
//   rainfall                 NASA Global Precipitation Climatology Project, the same thirty years,
//                            2.5 degrees. Rain gauges and satellites together.
//
// The sea surface temperature is what the model uses: it is the lower edge of the whole atmosphere,
// and it is the reason the rain belt of the Earth sits north of the equator, the reason the west of
// South America is a desert, and the reason a hurricane can only grow where the water is above about
// 26 degrees. The rainfall has three uses. It says how wet the soil is (Atmosphere::readSoil), because a
// desert gives no vapour to the air. It feeds the snow where the finer rain map of the snow has no value:
// on small islands and in Antarctica (SnowYear in seasons.h). And the tests compare the rain of the model
// with it. Thus the rain over the sea and the place of the belts are honest tests, but the rain over land is
// only half of one.
//
// tools/fetch-climate.ps1 downloads both files again and builds data/earth_climate.bin.
class EarthClimate {
public:
    bool load(const std::string &folder);
    bool ready() const { return !sst.empty(); }

    // Sea surface temperature in kelvin at this place and time of year, or 0 over land. `part` runs
    // from 0 at the start of January to 1 at the end of December; the two months on each side of that
    // date are mixed, thus the sea warms and cools smoothly.
    double seaTemp(double lon, double lat, double part) const;

    // Measured rain in mm a day, for the soil, for the snow of islands and Antarctica, and for the tests.
    double rainfall(double lon, double lat, double part) const;

    static constexpr int months = 12;

private:
    double sample(const std::vector<int16_t> &v, int nx, int ny, double lon, double lat, double part,
                  double scale) const;
    std::vector<int16_t> sst, rain; // hundredths of a degree, hundredths of a mm a day
    int sstNx = 0, sstNy = 0, rainNx = 0, rainNy = 0;
};

// ---- Weather on a planet -------------------------------------------------------------------------

// What the air of one planet is like. The model needs only these numbers, thus the same code serves the
// Earth, Mars, a gas giant and a world that the player made.
struct AirSetup {
    double radius = 6.371e6;  // m
    double spin = 7.292e-5;   // rotation of the planet, radians per second
    double gravity = 9.81;    // m/s^2
    double meanT = 288;       // mean temperature of the surface, K
    double poleDrop = 45;     // temperature at the equator minus temperature at the pole, K
    double water = .7;        // part of the surface that can give water vapour. 0 = dry, 1 = all ocean
    double airDensity = 1;    // 1 = as thick as the air of the Earth
    double gasConstant = 287; // J/(kg K): 287 for air, 3745 for the hydrogen of a giant planet
    double jetSpeed = 0;      // m/s, 0 = calculate it from the temperature difference (see below)
    bool banded = false;      // a giant planet: no ground, deep clouds, many bands
    double tilt = .4091;      // the real tilt of the axis against the orbit, radians
    double flux = 0;          // the light for which meanT and poleDrop are true, W/m^2 on the whole globe,
                              // mean over the orbit. 0 = the light that the planet gets now
    float seed = 0;
    // The ground. An empty pointer means a world that is the same everywhere, which is what a giant
    // planet is: it has no ground at all. The pointer is shared, because one map serves every frame.
    std::shared_ptr<const Surface> ground;
    // The measured sea of the Earth. Only the Earth has it; every other world makes its own sea
    // temperature from the sun and from how fast the water gives its heat back.
    std::shared_ptr<const EarthClimate> climate;
};

// Where the star of a planet stands, and how strong it is. Everything that makes a climate and a season
// comes in through these numbers: the distance gives the strength of the light, the tilt of the axis and
// the place on the orbit say where on the planet that light falls.
struct StarLight {
    double lon = 0, lat = 0;      // the point of the ground below the star, radians
    double season = 0;            // the angle along the orbit from the spring equinox of the north, radians
    double tilt = .4091;          // tilt of the axis against the orbit, radians
    double flux = 340.25;         // light on the whole globe, mean over the orbit, W/m^2 (a quarter of the
                                  // light on a flat plate, because a globe has four times that surface)
    double light = 1;             // the light now, over the light at the mean distance: (a / r)^2
    double yearSeconds = 3.156e7; // length of the year of the planet
    double ecc = .0167;           // how far the orbit is from a circle, 0 = circle
    double nearAt = 4.9382;       // the season angle of the point that is nearest to the star, radians
    double yearPart = 0;          // the date on the Earth, 0 = 1 January, 1 = 31 December. It chooses the
                                  // month of the measured sea
    double day = 0;               // the number of the day (Julian date). It is a part of the start of the
                                  // random numbers: each day has its own storms, and the same day always
                                  // has the same ones
    double swing = 1;             // how much of the change from day to night the ground feels, 0 to 1. The
                                  // weather on the screen can run much faster than the date. The star then
                                  // stands still for days of weather, and only the mean of the day counts
    double others = 0;            // the part of `flux` that comes from stars that the planet does not go

    // round, W/m^2

    // The light of all stars over its mean of the year, while the own star gives `part` times its own mean.
    // Along the orbit only the own star comes nearer and goes away. All others shine the same all year.
    double withOthers(double part) const { return flux > 0 ? part + (1 - part) * others / flux : part; }

    // The star over the planet `seconds` later (or earlier): the planet turns with `spin` and moves on
    // along its orbit. The models use it to run the days before the first picture.
    StarLight after(double seconds, double spin) const;
};

// Works out the light of a star from the motion of the planet. Nothing here is a table: the tilt comes from
// the axis and the plane of the orbit, the season from the direction of the star, the length of the year
// from the third law of Kepler.
//   toStar    from the planet to its star, km
//   velocity  of the planet against the star, km/s
//   mu        gravity of the star and the planet together, km^3/s^2
//   axes      from the axes of the body (z = north pole) to the axes of the scene
//   sunlight  the light that reaches the planet now. 1 = what the Earth gets at a distance of 1 au
//   jd        the Julian date
StarLight starLight(dvec3 toStar, dvec3 velocity, double mu, const dmat3 &axes, double sunlight, double jd);

// A star, a planet or a black hole, for yearOf()
struct Mass {
    dvec3 at{0}, way{0}; // its place and its speed, km and km/s
    double gm = 0;       // its pull: G x mass, km^3/s^2. 0 = this body is gone
    double suns = 0;     // the light that it sends out, 1 = the Sun
};

// The light, the year and the seasons of the planet `me`, also between several stars.
//
// One star makes the year, and all other stars only warm the planet. Usually it is the brightest star. But a
// blue giant far behind the Sun can give the Earth more light than the Sun does, and still the Earth goes
// round the Sun. This function thus asks who holds whom.
//
// Two stars that stand close together count as one. The planet goes round their common centre, and each star
// swings round this centre with many km/s. An orbit that is worked out from one of them alone would be a
// different one on each day, and the Earth would freeze and melt in the same week. The Moon swings the Earth
// in the same way, but only with 12.6 m/s. A planet beside Jupiter would swing with 10 km/s.
//
// Beside a black hole, or between two similar stars, the path of the planet is no orbit at all. Then the
// light of this moment counts for the whole year, and the season comes from the direction of the stars alone.
// Between an orbit and such a path, the answer goes softly from one to the other.
StarLight yearOf(const std::vector<Mass> &all, int me, const dmat3 &axes, double jd);

// The Sun over the real Earth on a date (0 = 1 January, 1 = 31 December). The measured sea belongs to this
// orbit, also when the user has moved the Earth to another one.
StarLight realEarth(double yearPart);

// What the weather is like now, for the panel and for the tests.
struct WeatherReport {
    double cloudy = 0;  // part of the planet that a satellite would count as cloudy, 0 to 1
    double white = 0;   // the mean brightness of the cloud in the picture: 0 = no cloud, 1 = all white
    double vapour = 0;  // water vapour over each square metre, kg
    double rain = 0;    // mean rain, mm in one day
    double ground = 0;  // mean temperature of the ground and the sea, K
    double wind = 0;    // the fastest wind of the jet stream, m/s
    int lows = 0;       // storms of the middle latitudes
    int hurricanes = 0; // storms of the warm seas with a wind of more than 33 m/s
    double flashes = 0; // lightning, flashes in one minute
};

class Atmosphere;
class BandedAir;

// The air of one planet, whatever kind of planet it is. Call reset once, then step again and again. Both
// calls take time, thus the game makes them on a thread of their own (see render/weathermap.h).
class Weather {
public:
    static constexpr double kStep = 1800; // each step moves the air on by half an hour

    Weather();
    ~Weather();

    // Builds the air and lets it run for some weeks, until the storms are there. `fine` says how many
    // pixels of the picture fall on one cell of air in each direction: 4 = 512 x 256 pixels, 2 = 256 x
    // 128. When another thread sets `stop`, the function returns early and the air is not ready.
    void reset(const AirSetup &s, const StarLight &sun, int fine = 4,
               const std::atomic<bool> *stop = nullptr);

    // Moves the air on by kStep seconds.
    void step(const StarLight &sun);

    // Changes how fine the picture is. The air runs on: no storm is lost.
    void refine(int fine);

    bool ready() const { return done; }

    // True for a planet with bands: its picture holds only the vortices (see bands.h).
    bool banded() const { return gas != nullptr; }

    int width() const { return w; }

    int height() const { return h; }

    // Four bytes for each pixel. For a world with a ground: the square root of the optical depth of the
    // low cloud, the same for the ice cloud, how broken the cloud is, and the thunder.
    const std::vector<uint8_t> &picture() const { return pixels; }

    // The wind on the cells of air, four bytes for each: the low wind to the east and to the north, and
    // the high wind to the east and to the north. 128 = no wind, one step = kWindUnit. Empty for bands.
    const std::vector<uint8_t> &windPicture() const { return winds; }

    int windWidth() const { return wide; }

    int windHeight() const { return high; }

    static constexpr double kWindUnit = .75; // m/s for one step of a byte, thus 95 m/s fits

    // The maps that say where the air of each place stood before (see ink.h). Empty for a planet with bands.
    InkPicture ink();

    // The largest optical depth that the picture can hold. A byte holds the square root of the depth
    // over this number, which spends most of its steps on thin cloud, where the eye can tell one from
    // the next. The shader holds the same number; change the two together.
    static constexpr double kDepthMax = 256;

    double age() const { return clock; } // seconds of weather since reset

    WeatherReport report() const;

    const Atmosphere *ground() const { return land.get(); } // empty for a planet with bands

    const BandedAir *bands() const { return gas.get(); } // empty for a world with a ground

private:
    void paint();

    std::unique_ptr<Atmosphere> land;
    std::unique_ptr<BandedAir> gas;
    std::vector<uint8_t> pixels, winds;
    int w = 0, h = 0, wide = 0, high = 0;
    double clock = 0;
    bool done = false;
};

// ---- Plasma on a star ------------------------------------------------------------------------------

// The air of a real planet or moon, from the measured values of the body. `gravity` is in m/s^2. `cloudy`
// becomes 1 for a body with visible clouds and 0 for each other body. No model runs for a body with 0.
AirSetup airOf(const std::string &name, const BodyInfo &b, double gravity, float &cloudy);

// The measured climate of the Earth, loaded once and shared. An empty pointer means the file is
// missing; every planet then works out its own sea temperature from the sun.
std::shared_ptr<const EarthClimate> earthClimate();

// The ground of a named body, built once and shared. `relief` is the height of its highest mountains.
std::shared_ptr<const Surface> groundFor(const std::string &name, const AirSetup &a, double relief);

struct StarSetup {
    double radius = 6.957e8;   // m
    double temperature = 5772; // K at the surface
    double spinDays = 24.47;   // time of one turn at the equator, days (the value of the Sun)
    float seed = 0;
};

// The surface of a star. Hot gas rises in cells, spreads out, cools and sinks in the dark lanes between
// the cells. Dark spots with a strong magnetic field stop the flow and grow and shrink again.
class StarSurface {
public:
    void reset(const StarSetup &s, int nx = 128, int ny = 64);
    void step(double seconds, int maxSteps = 4);

    bool ready() const { return heat.nx > 0; }

    int width() const { return heat.nx; }

    int height() const { return heat.ny; }

    // Two bytes for each cell: the temperature of the gas (128 = the mean) and the darkening by a spot.
    const std::vector<uint8_t> &image() const { return pixels; }

    int spotCount() const { return int(spots.size()); }

    double spotArea() const;      // part of the surface that spots cover, 0 to 1
    double contrast() const;      // difference of temperature in the cells, K
    double turnAt(double lat) const; // turns per day at this latitude, radians per second

private:
    struct Spot {
        double lon, lat; // place in the axes of the star, radians
        double size;     // radius now, radians
        double peak;     // largest radius that it reaches
        double age, life;// seconds
    };

    void onestep(double dt);
    void newSpot(double part); // adds one group of spots, `part` of its life already gone
    void makeImage();

    StarSetup set{};
    double clock = 0, nextSpot = 0;
    Field heat, dark, tmp, tmp2; // pattern of the cells, spots, work space
    std::vector<Spot> spots;
    std::vector<uint8_t> pixels;
    Rng rng;
};

// ---- Numbers that both models and the tests use ----------------------------------------------------

// Pressure of water vapour over water at saturation, in pascal. The formula of August, Roche and Magnus
// is a short form of the law of Clausius and Clapeyron and stays within 0.4 % between -40 and +50 C.
double saturationPressure(double kelvin);

// Water vapour in air at saturation, kg of vapour for each kg of air. `pressure` is in pascal.
double saturationMix(double kelvin, double pressure);

// Width of the bands of wind (Rhines, 1975). Waves in a turning fluid cannot grow wider than this,
// thus it gives the number of bands: a fast planet such as Jupiter gets many, Venus gets one.
// `speed` is the wind in m/s, `spin` the rotation in radians per second, `radius` in m.
double rhinesScale(double speed, double spin, double radius);

// Speed of the wind at the top of the weather from the thermal wind equation. A planet that turns
// slowly, or that is cold at the pole and hot at the equator, gets a fast jet.
double thermalWind(const AirSetup &s);

// Growth rate of a storm in mid latitudes (Eady, 1949), 1/s. The storm grows by e in 1/rate seconds.
double eadyRate(const AirSetup &s, double latitude);
} // namespace qc
