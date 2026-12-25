// Weather on a planet and hot plasma on a star. Both run on a map of longitude and latitude and hold no
// graphics code: each gives a small picture of bytes that the renderer sends to the GPU as a texture.
//
// The planet model is a barotropic vorticity model with water. It is the model of the first computer
// weather forecast (Charney, Fjortoft and von Neumann, 1950), with three additions that a picture needs:
// water vapour, cloud and rain. The star model is a short form of Rayleigh-Benard convection: hot plasma
// rises, spreads out at the surface, cools and sinks again in dark lanes.
//
// Both models need the same two tools, thus they share them: a field on the sphere, and a solver for the
// equation of Poisson on the sphere.
#pragma once
#include "solar.h" // BodyInfo: the measured values of a real body
#include "../core/util.h"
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

// Solves laplace(out) = rhs on a sphere of the given radius.
//
// The solver is exact and needs no repeats. A Fourier transform in longitude splits the map into waves
// that go around the planet. Each wave then gives one simple system of equations along the latitudes,
// and the algorithm of Thomas solves it in one pass. nx must be a power of two.
class SpherePoisson {
public:
    void prepare(int nx, int ny, double radius);
    void solve(const std::vector<float> &rhs, std::vector<float> &out) const;

private:
    int nx = 0, ny = 0;
    double radius = 1;
    std::vector<float> sub;              // the coefficient below the diagonal, one for each latitude
    std::vector<float> sup, inv;         // the factors of Thomas, one for each wave and latitude
    mutable std::vector<double> re, im;  // work space for the transform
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
    double windAt(double lat) const;    // the mean wind along a circle of latitude, m/s, east is positive
    double hours() const { return clock / 3600; } // simulated time since reset

private:
    std::vector<float> cosLon, sinLon; // the cosine and the sine of the longitude of each column
    void onestep(double dt, double sunLon, double sunLat);
    void makeImage();

    AirSetup set{};
    int cells = 1;        // number of cells of wind in each half of the planet (Hadley, Ferrel, polar)
    double jet = 10;      // speed of the wind in the bands, m/s
    double clock = 0;     // simulated seconds since reset
    SpherePoisson solver;
    Field vort, psi, air, cloud; // spin of the air, stream function, water vapour, cloud water
    Field u, w;                  // wind to the east and to the north, m/s
    Field tmp, tmp2, tmp3;       // work space
    std::vector<float> rhs;
    std::vector<uint8_t> pixels;
    uint64_t tick = 0;
};

// ---- Plasma on a star ------------------------------------------------------------------------------

// The air of a real planet or moon, from the measured values of the body. `gravity` is in m/s^2 and
// `cloudy` says how strongly the cloud shows in the picture, 0 = the body has no visible cloud.
AirSetup airOf(const std::string &name, const BodyInfo &b, double gravity, float &cloudy);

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
