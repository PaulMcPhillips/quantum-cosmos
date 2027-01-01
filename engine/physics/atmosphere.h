// The air of a world with a ground: the Earth, Mars, and the worlds that the player makes.
//
// The model answers four questions, one after the other. Each answer feeds the next one.
//
//  1. How warm is each place? The star decides this. Its distance gives the strength of the light. The
//     tilt of the axis and the place on the orbit say where the light falls. The balance between this light
//     and the heat that the planet loses to space gives the climate: one temperature for the land and one
//     for the sea, for each latitude and each day of the year (SunClimate).
//
//  2. How does the air move? The model holds two layers of air, one above the other, on 128 x 64 cells.
//     Two layers are the smallest number that can make real weather. Warm air stands beside cold air, the
//     wind above it becomes fast (the jet stream), this wind becomes unstable, and storms with fronts grow
//     out of it. Nothing in the program says where a storm stands or how a front looks.
//
//         dz1/dt + v1.grad(z1 + f) = -(f + z1) D - curl(D V)                    spin of the high layer
//         dz2/dt + v2.grad(z2 + f) = +(f + z2) D - curl(D V) - friction         spin of the low layer
//         dD/dt = f Z - beta U - G laplace(T) + curved flow                     spreading of the high layer
//         dT/dt + v.grad(T) = -S D + heating                                    temperature of the middle
//
//     z is the spin of the air (vorticity), f the turn of the planet under it (Coriolis), D says how fast
//     the high layer spreads out and the low layer flows together: where D is above zero, air rises.
//     V and Z are half of the difference between the layers. G = R ln(3) / 2 turns a difference of
//     temperature into a difference of pressure, and S says how much rising air cools against the air
//     around it. These are the two-level equations of Held and Suarez (1978).
//
//  3. Where is the water? The wind evaporates it from the sea and carries it on a map with 512 x 256
//     cells. Warm air holds much water and cold air holds little (Clausius and Clapeyron). Where the air
//     rises, or must climb a mountain, it holds more water than it can carry, and rain falls. Every
//     millimetre of rain gives its heat back to the air and makes the storm stronger. Where the ground is
//     warm, single columns of air shoot up instead: showers and groups of thunderstorms.
//
//  4. What does the eye see? Rain leaves ice high up, and the wind of the high layer pulls it into long
//     veils. Low drops stand where the air is nearly full of water. Sinking air dries both. Therefore the
//     sky is clear over most of the planet, and a large white area means a storm.
//
// Hurricanes are too small for the cells. The model carries each one as an object of its own (Cyclone).
//
// The eddies that are about 620 to 240 km wide are also too small for the cells of air. A second model adds
// them, and it remembers the way of the air for the last 20 hours (ink.h). The shapes that are smaller than a
// cell of water come from a photo of the real clouds (cloudshapes.h). The shader moves these shapes along the
// way of the air. From this the clouds get their threads and folds, and they flow like ink in water.
#pragma once
#include "ink.h"
#include "weather.h"

namespace qc {

// The climate that the star gives, in closed form.
//
// The planet gains heat from the star, loses A + B T to space, and its air and sea carry heat from the
// equator to the poles as D laplace(T) (North, Cahalan and Coakley, 1981):
//
//     C dT/dt = light (1 - albedo) - (A + B T) + D laplace(T)
//
// The first three shapes of Legendre split this equation into three parts that do not touch each other:
//
//     the mean                 T0
//     equator against pole     T2 = Q c2 / (B + 6 D)
//     summer against winter    T1 = Q c1 / sqrt((B + 2 D)^2 + (w C)^2), late by atan(w C / (B + 2 D))
//
// Q is the light on the globe, w the speed of the year, and C the heat that the ground stores. Dry land
// stores little and follows the sun with a delay of about a month. The sea stores 20 times more: its
// season is weak and late. This difference drives the monsoon.
struct SunClimate {
    double T0 = 288;     // mean of the planet and the year at sea level, K
    double T2 = -30;     // T0 + T2 P2(sin latitude) is the mean of the year at each latitude, K
    double spread = .66; // D: how well air and sea carry heat to the poles, W/m^2/K
    double landNow = 0;  // the season on the land today: K at the north pole, minus this at the south
    double seaNow = 0;   // the same for the sea
    double landNear = 0; // extra warmth because the planet is near its star now, K
    double seaNear = 0;
    double landSwing = 0, seaSwing = 0; // how strong the season is at the pole, K
    double landLag = 0, seaLag = 0;     // how much later than the light it comes, as an angle of the orbit
    double lapse = .0065; // how much colder each metre of height is, K/m
    double ice = 10;      // how much colder the ground becomes under ice that does not melt, K

    // No ground is colder, K. The craters at the poles of the Moon, which never see the Sun, have 26 K.
    static constexpr double kColdest = 20;

    void make(const AirSetup &s, const StarLight &sun);

    // x is the sine of the latitude. All temperatures are means over one day, in K at sea level.
    double yearMean(double x) const { return T0 + T2 * .5 * (3 * x * x - 1); }

    // The mean of the planet at this moment, K. On a circle it is T0. On a long, narrow orbit the year has
    // the light of the far places, and near its star the planet is much warmer than T0.
    double meanNow() const { return T0 + seaNear; }

    double land(double x, double height) const; // `height` in m decides only where the ice stays

    double openSea(double x) const { return yearMean(x) + seaNow * x + seaNear; } // as if it never froze

    double sea(double x) const { return withIce(openSea(x)); }

    // Salt water freezes at -1.8 degrees C. Ice that floats on the sea holds back the heat of the water
    // below it, thus its upper side becomes nearly as cold as the land.
    static double withIce(double kelvin) { return kelvin > 271.3 ? kelvin : 271.3 + .8 * (kelvin - 271.3); }

    // The strength of the pattern "equator against pole" in the light of a year, for this tilt of the
    // axis. The Earth gives .52. Above 54 degrees of tilt it turns round: the poles get more light in a
    // year than the equator.
    static double tiltPattern(double tilt);

    // The mean of the cosine of the height angle of the star over one day, 0 to 1. `dec` is the latitude
    // below the star. It says how much light a place gets today: 0 in the polar night.
    static double dayLight(double lat, double dec);
};

// One hurricane. Its eye is smaller than a cell of the map, thus it cannot come out of the equations of
// the wind. The model carries it as an object: it is born over warm sea, travels with the wind around it,
// lives from the heat of the water and dies over land or cold sea.
struct Cyclone {
    double lon = 0, lat = 0; // radians
    double wind = 0;         // the strongest wind near the ground, m/s
    double size = 0;         // radius of its shield of cloud, m
    double age = 0;          // s
    double peak = 0;         // the strongest wind that it ever had, m/s
    int id = 0;              // its number, thus the picture can follow it from one moment to the next
    double east = 0, north = 0; // how it travels, m/s

    double strength() const {
        return std::clamp((wind - 13) / 25, 0., 1.);
    } // 0 = a group of showers, 1 = a hurricane

    // The strongest wind that a sea can feed, m/s. DeMaria and Kaplan (1994) fitted the curve to the seas of
    // the Earth, and these end at 30 degrees C. The curve is steep, because it compares a warm place with
    // the other seas of the same tropics. When the whole tropics become warmer, the wind grows by only 5 %
    // for each degree (Emanuel, 1987). `warmer` = how many degrees the tropics of this planet are above the
    // ones of the Earth. No storm of the model blows faster than kFastest.
    static constexpr double kFastest = 120;

    static double limit(double seaKelvin, double warmer = 0) {
        const double here = seaKelvin - warmer, over = std::max(0., here - 303.15);
        return std::min(kFastest, (28.2 + 55.8 * std::exp(.1813 * (here - over - 303.15))) *
                                      std::pow(1.05, over + warmer));
    }
};

class Atmosphere {
public:
    static constexpr int kWide = 128, kHigh = 64; // cells of air. Each is 310 km wide on the Earth
    static constexpr double kStep = Weather::kStep;

    // Builds the air and lets it run until the storms are there. `fine` is the number of cells of water
    // for each cell of air in each direction: 1, 2 or 4. When another thread sets `stop`, the function
    // returns early.
    void reset(const AirSetup &s, const StarLight &sun, int fine = 4,
               const std::atomic<bool> *stop = nullptr);

    void step(const StarLight &sun); // moves the air on by kStep seconds

    void refine(int fine); // changes the cells of the water. The weather goes on

    int width() const { return wx; }

    int height() const { return wy; }

    // Paints the two pictures that the renderer reads. Weather::picture() describes them.
    void paint(std::vector<uint8_t> &sky, std::vector<uint8_t> &winds) const;

    // ---- What the weather is like now
    WeatherReport report() const;

    // Means over the last five days along the circles of latitude, between two latitudes in degrees.
    double rainBetween(double latFrom, double latTo) const;  // mm in one day
    double cloudBetween(double latFrom, double latTo) const; // brightness of the cloud, 0 to 1
    double lowWind(double latFrom, double latTo) const;      // m/s near the ground, east is positive
    double highWind(double latFrom, double latTo) const;     // m/s in the high layer
    double middleAir(double latFrom, double latTo) const;    // K, five kilometres up

    // Mean brightness of the cloud now, over the sea or over the land, between two latitudes.
    double cloudOver(bool sea, double latFrom = -60, double latTo = 60) const;

    // Rain now on the slopes that the wind climbs, and on the slopes that it runs down, mm in one day.
    double rainSlope(bool climbing) const;

    // The brightness of the cloud at one place, as a photograph shows it: 0 = clear sky, 1 = white.
    static float brightness(float lowDepth, float iceDepth) {
        const float x = .15f * lowDepth + .12f * iceDepth;
        return x / (1 + x);
    }

    double brightnessAt(double lon, double lat) const;

    // How the shader shares the water of one cell out. `share` is a number of the photo table
    // (cloudshapes.h), with the mean 1. The thicker a field of cloud is, the fewer gaps it has. A group of
    // showers keeps its gaps: `broken` is the third byte of the picture, 0 = a closed sheet and 1 = showers.
    // The function evenOut() in shaders/planet.frag holds the same numbers, thus change the two together.
    static constexpr float kFill = .6f, kFull = 30;

    static float evenOut(float share, float depth, float broken) {
        const float even = 1 - kFill * depth / (depth + kFull) * (1 - broken);
        return std::pow(share, even) * (1.5f - .5f * even); // the second part keeps the mean close to 1
    }

    // The brightness of one point of the cell. Cloud that is thinner than kThin evaporates (depths() in the
    // shader).
    static constexpr float kThin = .3f;

    static float shown(float lowDepth, float iceDepth, float broken, float share) {
        const float own = evenOut(share, lowDepth + iceDepth, broken);
        return brightness(std::max(lowDepth * own - kThin, 0.f), std::max(iceDepth * own - kThin, 0.f));
    }

    // The mean of shown() over the whole cell. It is lower than brightness(): the gaps stay dark, and a heap
    // cannot become whiter than white.
    static float seen(float lowDepth, float iceDepth, float broken);

    // The shares of the photo table between 60 degrees south and north, from the smallest to the largest.
    // Each number is the mean of one tenth of the area. The test "shapes" compares them with the table.
    static constexpr float kShares[10] = {.002f, .025f, .092f,  .210f,  .388f,
                                          .643f, .988f, 1.456f, 2.158f, 3.955f};

    // The storms of the middle latitudes: the places where the low air turns fastest. `least` is the
    // spin that counts as a storm, in 1/s for a planet that turns as fast as the Earth.
    struct Low {
        double lon, lat; // radians
        double spin;     // 1/s
    };

    std::vector<Low> lows(double least = 1.6e-5) const;

    // No more hurricanes than this live at the same time. The shader has room for some more (kCyclones in
    // render/planet.h), because it still shows a dying one for a moment.
    static constexpr int kMostCyclones = 8;

    const std::vector<Cyclone> &cyclones() const { return storm; }

    // Puts a hurricane at this place. For the tests, and for a player who wants to see one.
    void addCyclone(double lon, double lat, double wind);

    // Expected number of new hurricanes in one year, if the sea and the air stayed as they are today.
    double cyclonesPerYear() const { return birthRate; }

    double fastest() const; // the fastest wind of the high layer, m/s

    const SunClimate &sunClimate() const { return climate; }

    const Field &temperature() const { return T; } // of the middle air, K

    const Field &highEast() const { return u1; } // the wind of the high layer to the east, m/s

    const Field &rising() const { return D; } // above zero = the air rises, 1/s

    const Field &vapour() const { return W; } // water in the column, kg/m^2

    const Field &rainMap() const { return rain; } // mm in one day

    const Field &iceDepth() const { return ice; } // optical depth of the high cloud

    const Field &lowDepth() const { return liquid; } // optical depth of the low cloud

    const AirSetup &setup() const { return set; }

    // The small eddies and the way of the air. They work when the map of the water is finer than the map of
    // the air (`fine` = 2 or 4).
    const InkMaps &ink() const { return flow; }

    InkPicture inkPicture() { return flow.picture(); }

    // The wind that moves the white shield of a hurricane.
    //
    // The fastest wind of a hurricane blows near the sea. Its shield of cloud lies ten kilometres higher and
    // turns much slower: near the eye nearly like a wheel, and slower toward the edge. There the air also
    // streams outward. This is why the arms open outward. With r = the distance from the eye:
    //
    //     round the eye   turn * r / (1 + (r / r0)^2),   r0 = kShieldWide * size of the storm
    //     outward         kShieldOut * the wind round the eye
    //
    // The shield also travels with the storm, and not with the air round it. shieldHold() says how much: 1 =
    // the storm carries the cloud along, 0 = the cloud follows the large wind. `part` is r / size.
    //
    // The small shapes of the cloud move with this wind, in the maps of the ink and in the shader (which gets
    // these numbers from the program). The water moves with the real wind.
    //
    // kShieldOut was set by eye. The maps go back along a straight line for half an hour, and the air goes
    // round a curve. Thus near the eye of a strong storm only about two thirds of the way outward
    // remain.
    static constexpr double kShieldOut = .35, kShieldWide = .45;

    static double shieldHold(double strength, double part) {
        return strength * glm::smoothstep(1.2, .5, part);
    }

    static constexpr double shieldTurn(double wind) { return 1.25e-4 * wind / 60; } // 1/s, wind in m/s

private:
    // Numbers that stay the same along one row of a map.
    struct Row {
        float lat, sin, cos, tan;
    };

    static std::vector<Row> rowsOf(int ny);

    void ground(Field &sea, Field &height, int nx, int ny) const; // puts the ground on a map
    void readSea(Field &f, const StarLight &sun) const;           // the temperature of the sea on a map
    void readSoil(Field &f, const StarLight &sun) const;          // how wet the land is
    void makeParcels();
    void start(const StarLight &sun);
    void advance(const StarLight &sun, bool stir); // one step of dt
    void findWinds();
    void spreadOut(const Field &coarse, Field &fine,
                   bool wind) const; // from the cells of air to the cells of water
    void convect(const StarLight &sun);
    void sowPattern();
    void moveCyclones();
    void addCycloneWinds();
    void moveWater(const StarLight &sun);
    void moveAir(const StarLight &sun);
    void remember();
    double hold(double middleT) const;   // the most water that a column over the sea can hold, kg/m^2
    double parcel(double groundT) const; // temperature of air that rose from the ground to the middle, K
    double wet(double kelvin) const;     // saturation: kg of vapour in each kg of air
    double rowMean(const std::vector<double> &v, double latFrom, double latTo) const;
    float brokenAt(int i, int j) const; // how broken the cloud of a pixel is, 0 = a smooth sheet

    // ---- The planet
    AirSetup set{};
    SunClimate climate;
    double a = 6.371e6, omega = 7.292e-5; // radius, m, and rotation, 1/s
    double R = 287, cp = 1004.5, p0 = 1e5;
    double G = 157.7;        // geopotential between the layers for each kelvin, J/kg/K
    double S = 24.4;         // how far the middle air is warmer than air that would rise dry into it, K
    double drop = 33;        // the middle air is this much colder than the ground, K
    double latent = .244;    // one millimetre of rain warms the air by this, K
    double lapse = .0065;    // K/m
    double iceHeight = 2200; // the water in a column falls by e for this height of the ground, m
    double dt = 1800;        // length of one inner step, s
    int inner = 1;           // inner steps in each step
    double daySwing = 14;    // from noon to night on dry land, K
    double evapMost = 3;     // the most water that the light can evaporate, mm in one day
    std::vector<float> wetTable, holdTable, parcelTable; // one value for each quarter of a kelvin

    // ---- The air: 128 x 64 cells
    SpherePoisson poisson, helmholtz;
    std::vector<Row> airRow;
    Field z1, z2, D, T;                     // spin of the high and of the low layer, spreading, temperature
    Field psi1, psi2, chi;                  // stream functions and velocity potential
    Field u1, v1, u2, v2;                   // winds of the high and of the low layer, m/s
    Field wasU1, wasV1, wasU2, wasV2, wasD; // the winds and the spreading one step ago
    Field oldU1, oldV1, oldU2, oldV2, oldD; // and two steps ago
    Field ahead;                            // D in the middle of the step
    Field sea, high, rough, seaT; // part of water, height in m, friction, temperature of the sea in K
    Field heat;                   // heating by rain, K/s
    Field shower;                 // rain that the tall clouds must make, kg/m^2/s
    Field tall;                   // rain that they did make, mm in one day
    Field unstable;               // how much warmer than the middle air a rising parcel is, K
    Field n1, n2, nD, nT, tmp, tmp2, flowU, flowV; // work space
    std::vector<float> rhs;
    bool first = true; // no step was made yet

    // ---- The water: 128 x 64 cells, times `m` in each direction
    int m = 1, wx = kWide, wy = kHigh;
    std::vector<Row> waterRow;
    std::vector<float> hour;         // for each column: the cosine of the time of day
    Field W, ice, liquid, rain;      // vapour, kg/m^2, optical depths, rain, mm in one day
    Field crowd;                     // the moving pattern of wet and dry places, mean 0 and width 1
    Field fSea, fHigh, fThin, fSeaT; // the ground on this map. fThin = part of the air above the ground
    Field fSoil;                     // what the ground gives to the air, 1 = as much as open water
    Field fu1, fv1, fu2, fv2, fD, fT, fShower; // the air on this map
    Field nW, nIce, nLiquid, nCrowd;           // work space
    Field cRain, cOwn, cIn;                    // what the hurricanes add: rain, their area, flow into them
    bool cUsed = false;                        // the three maps above are not empty
    InkMaps flow;                              // the small eddies and the maps of the way of the air
    double seaYear = -1;                       // the date that the maps of the sea hold
    double evapPart = 1, rainNow = 0, evapNow = 0;
    double flashNow = 0; // lightning, flashes in one minute

    // ---- The hurricanes
    std::vector<Cyclone> storm;

    struct Gust { // the wind of a hurricane in one cell of water, minus the wind of its shield
        size_t n; // the cell
        float u1, v1, u2, v2;
    };

    std::vector<Gust> gusts;
    double birthRate = 0;
    double warmer = 0; // the seas of the tropics are this much warmer than the ones of the Earth, K
    int bornAll = 0;

    // ---- Memory of five days along each circle of latitude
    std::vector<double> mRain, mCloud, mU1, mU2, mT;
    bool mFirst = true;

    Rng dice;
    double clock = 0;
};
} // namespace qc
