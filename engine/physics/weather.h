// Weather on a planet and hot plasma on a star. Both run on a map of longitude and latitude and hold no
// graphics code: each gives a small picture of bytes that the renderer sends to the GPU as a texture.
//
// The planet model is a moist shallow-water model on the sphere, driven by heat. The sun warms the
// ground, the ground warms the air, warm air expands and its surface pressure falls, air flows into the
// low and must rise, the rising air cools, its water becomes cloud and rain, and the latent heat of that
// water warms the air again. The turn of the planet bends every one of these flows, but it starts none
// of them: heat does. The equations are those of Matsuno (1966) and Gill (1980) for a heated shallow
// layer, written for vorticity and divergence, with water vapour, cloud and rain on top.
//
// The star model is a short form of Rayleigh-Benard convection: hot plasma rises, spreads out at the
// surface, cools and sinks again in dark lanes.
//
// Both models need the same two tools, thus they share them: a field on the sphere, and a solver for the
// equation of Poisson on the sphere.
#pragma once
#include "solar.h" // BodyInfo: the measured values of a real body
#include "../core/util.h"
#include <cstdint>
#include <memory>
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

    // The value between the cells. x and y count cells from the centre of cell (0, 0).
    float sample(float x, float y) const;
};

// Solves laplace(out) - helm * out = rhs on a sphere of the given radius. With helm = 0 this is the
// equation of Poisson; with helm > 0 it is the equation of Helmholtz, which the weather model needs for
// its half-implicit step (see Weather::onestep).
//
// The solver is exact and needs no repeats. A Fourier transform in longitude splits the map into waves
// that go around the planet. Each wave then gives one simple system of equations along the latitudes,
// and the algorithm of Thomas solves it in one pass. nx must be a power of two.
class SpherePoisson {
public:
    void prepare(int nx, int ny, double radius, double helm = 0);
    void solve(const std::vector<float> &rhs, std::vector<float> &out) const;

private:
    int nx = 0, ny = 0;
    double radius = 1, helm = 0;
    std::vector<float> sub;              // the coefficient below the diagonal, one for each latitude
    std::vector<float> sup, inv;         // the factors of Thomas, one for each wave and latitude
    mutable std::vector<double> re, im;  // work space for the transform
};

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

// ---- Weather on a planet -------------------------------------------------------------------------

// What the air of one planet is like. The model needs only these numbers, thus the same code serves the
// Earth, Venus, a gas giant and a world that the player made.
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
    float seed = 0;
    // The ground. An empty pointer means a world that is the same everywhere, which is what a giant
    // planet is: it has no ground at all. The pointer is shared, because one map serves every frame.
    std::shared_ptr<const Surface> ground;
};

// The air of one planet. Call reset once, then step for each frame.
class Weather {
public:
    // Builds the map. nx must be a power of two. The model needs about 1 ms for each simulated hour at
    // 256 x 128 cells, thus the caller runs it only for a planet that is large on the screen.
    void reset(const AirSetup &s, int nx = 256, int ny = 128);

    // Moves the air forward by `seconds` of planet time. The star stands above the point
    // (sunLon, sunLat), in radians, in the axes of the planet. The call takes several short steps of its
    // own and never more than `maxSteps`, thus a very fast clock does not stop the picture.
    void step(double seconds, double sunLon, double sunLat, int maxSteps = 6);

    bool ready() const { return air.nx > 0; }

    int width() const { return cloud.nx; }

    int height() const { return cloud.ny; }

    // One byte for each cell: the cloud that the camera sees, 0 = clear sky.
    const std::vector<uint8_t> &image() const { return pixels; }

    // Numbers for the tests and for the menu.
    int jets() const { return cells * 2; } // bands of wind, both halves of the planet together

    double meanCloud() const; // part of the planet under cloud, 0 to 1
    double meanWater() const; // mean water vapour, kg/kg
    double meanRain() const;  // mean rain, mm in one day
    double windAt(double lat) const;    // the mean wind along a circle of latitude, m/s, east is positive
    double hours() const { return clock / 3600; } // simulated time since reset

    // ---- Numbers that show what drives the weather. The tests use them.
    //
    // The mean cloud over open water and over land, between the two latitudes in degrees. A planet with
    // a sea must give more cloud over the water than over the land beside it.
    double cloudOver(bool overSea, double latFrom = 0, double latTo = 40) const;

    // The mean cloud between two latitudes in degrees, ground or sea alike. The belt of rain near the
    // equator must be cloudier than the belt of desert at 25 to 35 degrees.
    double cloudBetween(double latFrom, double latTo) const;

    // The mean rain between two latitudes in degrees, mm a day. The tropics must get several times
    // the rain of the subtropics: that is the belt of rain and the belts of desert.
    double rainBetween(double latFrom, double latTo) const;

    // The mean cloud of the tenth of the planet whose air rises fastest, or of the tenth whose air
    // sinks fastest. Warm air that rises makes cloud and sinking air takes it away, thus the first
    // number must be clearly the larger one.
    double cloudWhere(bool rising) const;

    // Mean rain in mm a day on the slopes that the wind climbs, and on the slopes that it runs down.
    // Air that must climb cools and loses its water, thus the first number must be the larger one.
    // This is the rain of a mountain range, and it is the reason why one side of a range is green and
    // the other side is a desert.
    double rainSlope(bool climbing) const;

    // The mean temperature of the ground over water and over land, K, and the difference between the
    // warmest and the coldest point of each. Land has little heat to store, thus its day is hot and
    // its night is cold, while a sea hardly changes at all.
    double groundSwing(bool overSea) const;

    // The mean speed upwards over the warmest tenth of the ground, less the same over the coldest
    // tenth, in m/s. Warm air rises and cold air sinks, thus this number must be above zero. It is the
    // plainest measure of what drives the model.
    double warmRise() const;

private:
    std::vector<float> cosLon, sinLon; // the cosine and the sine of the longitude of each column
    void onestep(double dt, double sunLon, double sunLat);
    void makeImage();

    AirSetup set{};
    int cells = 1;        // number of cells of wind in each half of the planet (Hadley, Ferrel, polar)
    double jet = 10;      // speed of the wind in the bands, m/s
    double clock = 0;     // simulated seconds since reset
    SpherePoisson solver;    // for the stream function and the velocity potential
    SpherePoisson helmer;    // for the half-implicit step of the divergence
    double helmDt = 0;       // the time step for which `helmer` is ready
    double wave = 50;        // speed of a gravity wave in the layer, m/s
    double scaleH = 8000;    // height of the layer, m
    Field vort, divg, psi, chi;  // spin, spreading, stream function, velocity potential
    Field geo;                   // geopotential of the layer, m^2/s^2. Low = a low, high = a high
    Field tAir, tGround;         // temperature of the air and of the ground, K
    Field air, cloud, rain;      // water vapour, cloud water, kg/kg, and rain, mm a day
    Field u, w, rise;            // wind east and north, m/s, and the speed upwards, m/s
    Field seaMap, highMap;       // the ground, on the grid of the model
    Field tmp, tmp2, tmp3;       // work space
    std::vector<float> rhs;
    std::vector<float> moved[6]; // the six fields after the wind has carried them
    double tSwingSea = 0, tSwingLand = 0; // the day and night swing of the ground, K
    std::vector<uint8_t> pixels;
    uint64_t tick = 0;
};

// ---- Plasma on a star ------------------------------------------------------------------------------

// The air of a real planet or moon, from the measured values of the body. `gravity` is in m/s^2 and
// `cloudy` says how strongly the cloud shows in the picture, 0 = the body has no visible cloud.
AirSetup airOf(const std::string &name, const BodyInfo &b, double gravity, float &cloudy);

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
