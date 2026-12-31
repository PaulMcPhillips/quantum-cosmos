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
// 26 degrees. The rainfall is the measurement that the model is tested against, nothing more: the
// model must find the same belts of rain by itself.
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

    // Measured rain in mm a day, for the tests.
    double rainfall(double lon, double lat, double part) const;

    static constexpr int months = 12;

private:
    double sample(const std::vector<int16_t> &v, int nx, int ny, double lon, double lat, double part,
                  double scale) const;
    std::vector<int16_t> sst, rain; // hundredths of a degree, hundredths of a mm a day
    int sstNx = 0, sstNy = 0, rainNx = 0, rainNy = 0;
};

// ---- One convective cloud --------------------------------------------------------------------------
//
// A cumulus cloud is not a patch of a smooth field. It is one column of air that rises, carries water
// up, makes drops, rains, and dies. A field of them is a crowd of such columns, each born at its own
// moment and each of its own size. That is why the sky looks the way it does: lumps of white that
// drift, meet, join and fade, and not an even grey sheet.
//
// The model keeps each of them. Craig and Cohen (2006) measured what such a crowd does: the columns
// stand at random places, their number in an area follows the law of Poisson, and the strength of one
// column follows an exponential law, thus most are small and a few are very large. Plant and Craig
// (2008) built a weather model on exactly that, and this is the same idea.
struct Puff {
    float lon = 0, lat = 0; // where its middle is now, radians
    float r = 0;            // radius, metres. It grows while it is fed and shrinks while it rains
    float rMax = 0;         // the largest radius it will reach
    float water = 0;        // the water of the air it drinks, kg in each kg of air
    float age = 0, life = 1; // seconds
    float top = 0;          // how high its top stands, metres. Tall clouds make lightning
    float rain = 0;         // what it is dropping now, mm a day
    float spin = 0;         // 0 for a shower; above 0 for a cloud that turns inside a storm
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
    // The measured sea of the Earth. Only the Earth has it; every other world makes its own sea
    // temperature from the sun and from how fast the water gives its heat back.
    std::shared_ptr<const EarthClimate> climate;
};

// The air of one planet. Call reset once, then step for each frame.
class Weather {
public:
    // The size of the model at the five levels of the picture quality, from Lowest to Highest: the cells
    // around the planet, and the pixels of the picture for each cell in each direction.
    //
    // The number of cells must be a power of two. The model solves the equation of Poisson with a fast
    // Fourier transform, and that transform halves the row again and again until one cell is left. With
    // 96 or 192 cells the halves do not fit, and the transform writes behind the end of its row.
    static constexpr int kCells[5] = {64, 128, 128, 256, 512};
    static constexpr int kFine[5] = {1, 1, 2, 2, 4};

    // Builds the map. nx should be a power of two; any other number falls to the next smaller one. The
    // model needs about 1 ms for each simulated hour at 256 x 128 cells, thus the caller runs it only for
    // a planet that is large on the screen.
    void reset(const AirSetup &s, int nx = 256, int ny = 128);

    // Moves the air forward by `seconds` of planet time. The star stands above the point
    // (sunLon, sunLat), in radians, in the axes of the planet. `year` is the time of year, 0 at the
    // start of January and 1 at the end of December; it chooses the month of the measured sea. The
    // call takes several short steps of its own and never more than `maxSteps`, thus a very fast
    // clock does not stop the picture.
    void step(double seconds, double sunLon, double sunLat, int maxSteps = 6, double year = 0);

    // How fine the picture is, as a multiple of the grid of the physics. 1 is one pixel for each cell
    // of the model; 4 gives sixteen times as many pixels and shows single showers. Call before reset.
    void setDetail(int times) { detail = std::clamp(times, 1, 8); }

    bool ready() const { return air.nx > 0; }

    // The size of the picture. A planet with bands always has one pixel for each cell, see makeCoarse().
    // The renderer copies width() x height() pixels to the graphics card, thus these numbers must be true:
    // a size that is too large makes the card read memory that does not belong to the picture.
    int width() const { return cloud.nx * (set.banded ? 1 : detail); }

    int height() const { return cloud.ny * (set.banded ? 1 : detail); }

    // One byte for each cell: the cloud that the camera sees, 0 = clear sky.
    const std::vector<uint8_t> &image() const { return pixels; }

    // Numbers for the tests and for the menu.
    int jets() const { return cells * 2; } // bands of wind, both halves of the planet together

    double meanCloud() const;   // part of the planet under the flat sheet of cloud, 0 to 1
    double meanPicture() const; // part that the picture shows as cloud: sheet and single clouds

    // The mean optical depth of the water cloud over the part of the planet it covers. This is the
    // number a satellite reports as the cloud optical thickness, and MODIS gives 9.9 for liquid
    // cloud over the whole Earth. It is the one number that decides whether the picture comes out
    // the right brightness: get it right and the shading cannot go far wrong, because every step
    // after it is a published law with no free number left in it.
    double meanDepth() const;
    double meanWater() const;  // mean water vapour, kg/kg
    double meanGround() const; // mean temperature of the ground and sea, K
    double meanAir() const;    // mean temperature of the air next to it, K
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

    // ---- What the convection is doing.

    // Mean energy that a rising parcel of air can use, J/kg. Over a warm sea in the afternoon a real
    // sounding gives 1000 to 2500; before a severe storm over land, 3000 to 5000; in stable air, 0.
    double meanCape(double latFrom = -90, double latTo = 90) const;

    // How many clouds the model is carrying now, and the radius of the largest, in metres.
    int cloudCount() const { return int(puff.size()); }
    double widestCloud() const;

    // Flashes of lightning over the whole planet in one minute. A tall cloud makes very many more than
    // a short one: the rate goes with the fifth power of the height of the top (Price and Rind, 1992).
    double flashes() const;

    // The strongest wind in a storm now, m/s, and how many storms have a closed eye.
    double strongestStorm() const;
    int storms() const;

    // Simulated seconds since reset. The shader needs it to carry the fine detail of the cloud
    // along with the wind: see the flow map in shaders/planet.frag.
    double age() const { return clock; }

    // The clouds themselves, for a caller that wants to draw them as objects.
    const std::vector<Puff> &clouds() const { return puff; }

    // The measured rain of the Earth at this place and time of year, mm a day, or -1 when the model
    // has no measurements. The tests use it to score the model against the real planet.
    double measuredRain(double lon, double lat) const;

    // The mean speed upwards over the warmest tenth of the ground, less the same over the coldest
    // tenth, in m/s. Warm air rises and cold air sinks, thus this number must be above zero. It is the
    // plainest measure of what drives the model.
    double warmRise() const;

private:
    std::vector<float> cosLon, sinLon; // the cosine and the sine of the longitude of each column
    void onestep(double dt, double sunLon, double sunLat);
    void makeImage();
    void makeCoarse();        // one pixel for each cell of the model
    void paintFine(int nx, int ny); // the sheet and the crowd of clouds, finer than the model
    double columnMass() const;      // mass of the air column that carries the water, kg/m2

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
    Field tMid;                  // temperature of the middle of the air, K: the second layer
    Field cape;                  // energy that a rising parcel can use, J/kg
    Field convRain;              // rain from the tall columns alone, mm a day
    Field cover;                 // part of each cell that flat cloud hides, 0 to 1
    Field seaT;                  // measured sea surface temperature, K, or 0 where there is no sea
    Field air, cloud, rain;      // water vapour, cloud water, kg/kg, and rain, mm a day
    Field u, w, rise;            // wind east and north, m/s, and the speed upwards, m/s
    Field seaMap, highMap;       // the ground, on the grid of the model
    Field tmp, tmp2, tmp3;       // work space
    std::vector<float> rhs;
    std::vector<float> moved[6]; // the six fields after the wind has carried them
    double tSwingSea = 0, tSwingLand = 0; // the day and night swing of the ground, K
    // The crowd of single clouds, and the numbers that come out of it.
    std::vector<Puff> puff;
    void convect(double dt);   // makes new clouds, moves them, rains them out and kills them
    void readSea(double year); // fills seaT from the measurements, when the planet has any
    double seaYear = -1;       // the time of year that seaT already holds
    double flashRate = 0;      // lightning over the whole planet, flashes a minute
    double year = 0;           // time of year, 0 to 1
    int detail = 2;            // pixels of the picture for each cell of the model, in each direction
    double zLow = 1500, zMid = 5500, zTop = 11000; // the three heights of the sounding, m
    double lapseDry = .0098, lapseWet = .0055;     // how fast a dry and a wet parcel cool, K/m
    uint64_t rng = 88172645463325252ull;           // for the random draw of the clouds
    std::vector<uint8_t> pixels; // four bytes for each pixel: see paintFine()
    std::vector<float> work;     // the same four numbers before they are packed into bytes
    uint64_t tick = 0;
};

// ---- Plasma on a star ------------------------------------------------------------------------------

// The air of a real planet or moon, from the measured values of the body. `gravity` is in m/s^2 and
// `cloudy` says how strongly the cloud shows in the picture, 0 = the body has no visible cloud.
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
