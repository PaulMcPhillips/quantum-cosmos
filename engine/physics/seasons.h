// Snow and ice on the Earth through the year.
//
// The axis of the Earth leans by 23.4 degrees, and it points to the same stars all year. Thus in one half of
// the orbit the north leans toward the Sun and has its summer, and in the other half the south does. The snow
// follows: it grows over Canada and Siberia in the autumn, melts back in the spring, and leaves only the ice
// sheets, the glaciers and the ice on the Arctic Ocean. The distance to the Sun changes too, but only by
// 1.7 %, and in the "wrong" direction for the north: the Earth is nearest to the Sun on 4 January.
//
// The model has three parts.
//
//  1. The measured year (EarthYear). For each month: the temperature of the air over land, its humidity, the
//     rain, the temperature of the sea and the ice on the sea. These are measurements and not a model.
//
//  2. The snow on land. Each place keeps an account of its snow, for many heights at the same time:
//
//         dS/dt = P f(T) - c(S) (B M(T) + E(T))
//
//     S is the water in the snow in mm. P is what falls from the sky, f(T) the part of it that falls as snow,
//     M(T) the melt, and E the snow that goes into dry air. T is the mean temperature of the month, but the
//     single days are warmer or colder than it. They spread like the bell curve of Gauss with the width s:
//
//         f(T) = Phi((T1 - T) / sqrt(s^2 + w^2))                      the part of the days below T1
//         M(T) = D s (phi(x) + x Phi(x)),  x = T / s                  the mean of max(T, 0) times D
//         c(S) = S / (S + S1)                                         the part of the ground under snow
//
//     (Calov and Greve, 2005). Thus some snow melts in a month with a mean of -2 degrees, and some snow falls
//     in a month with +3. D says how much snow melts in a day for each degree above freezing. Thin snow has
//     holes, and bare ground has nothing to melt: this is the task of c(S). B is 1 where trees can grow. On
//     the open ground above them it is 2, because no branches give shade to the snow.
//
//     E follows the law of Dalton (1802): snow gives vapour to the air, and dry air takes more of it than wet
//     air. In the Alps this is a small loss. But on the high plain of Tibet about one half of the snow goes
//     this way, and on the peaks of the dry Andes most of it.
//
//     High places are colder, 6.5 degrees for each km, thus the snow lies above some height and not below it.
//     This height is the snow line. It is the only number that the picture needs: the shader compares it with
//     the height of the ground, thus the Alps get white tops from a map with cells of 100 km.
//
//  3. The ice on water. The measured part of the sea that is under ice becomes a number in kelvin, the
//     "frost": how far this place is from the edge of the ice. Below zero is open water, and the number says
//     how much colder it must become to freeze. Above zero is ice, and the number says how much warmer it
//     must become to melt. Lakes have no measurements here. They get their ice from the heat that they lose
//     to the air (the law of Stefan).
//
// When the user changes the tilt of the axis, the light, the orbit or the mean temperature, the measured year
// changes by the difference between the two climates that SunClimate works out (atmosphere.h). An axis
// without a tilt gives a world without seasons, and a warmer Earth loses its sea ice first.
#pragma once
#include "atmosphere.h"
#include <atomic>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace qc {

// ---- The orbit --------------------------------------------------------------------------------------

// Where a planet stands on its orbit at each time of its year (Kepler, 1609). A planet moves faster when it
// is near its star. Thus equal times are not equal angles, and on a long, narrow orbit the summer can be
// short.
struct YearPath {
    double ecc;    // how far the orbit is from a circle, 0 = circle
    double nearAt; // the season angle of the point that is nearest to the star, radians

    explicit YearPath(const StarLight &s);

    // The time that belongs to a season angle, 0 to 1. It counts from the point nearest to the star.
    double timeOf(double season) const;
    // The season angle at a time, radians. 0 = the spring equinox of the north.
    double seasonAt(double time) const;
    // The light there, over the light at the mean distance a: (a / r)^2.
    double lightAt(double season) const;
};

// ---- The measured year ------------------------------------------------------------------------------

// The maps have one degree for each cell. Row 0 is the row next to the north pole, and column 0 starts at
// zero degrees east, as in EarthClimate.
//
//   air   the temperature 2 m above the land. GHCN_CAMS of the NOAA Climate Prediction Center: weather
//         stations, brought to a map of half a degree with the height of the ground (Fan and van den Dool,
//         2008). Mean of 1981 to 2010. The file holds the value that the place would have at the level of the
//         sea.
//   ice   the part of the sea under ice, seen by satellites. NOAA Optimum Interpolation v2, 1982 to 2010.
//   rain  the rain and the snow on land, as water. The rain gauges of the world (GPCC, German weather
//         service) say how much falls, and the map CHELSA (Karger and others, 2017) gives the pattern between
//         them. 1981 to 2010.
//   dry   how much vapour the air could still take: 0 = wet air, 1 = no vapour at all. From CHELSA, with a
//         correction from 25 weather stations in high places.
//
// The weather uses the other rain map, EarthClimate::rainfall(), because it also knows the sea. But its cells
// of 280 km mix the wet and the dry side of a mountain range. In Tibet and in the Andes that map gave two to
// four times too much rain, and the model made these dry mountains white all winter.
//
// tools/fetch-seasons.ps1 downloads the files again and builds data/earth_seasons.bin.
class EarthYear {
public:
    static constexpr int kMonths = 12, kNx = 360, kNy = 180, kCells = kNx * kNy;

    bool load(const std::string &folder);

    bool ready() const { return !air.empty(); }

    static constexpr int8_t kNoLand = -128;
    static constexpr uint8_t kNoSea = 255, kNoRain = 255;
    std::vector<int8_t> air;   // [month][cell], half degrees Celsius at the level of the sea
    std::vector<uint8_t> ice;  // [month][cell], per cent
    std::vector<uint8_t> rain; // [month][cell], see rainOf()
    std::vector<uint8_t> dry;  // [month][cell], 200 = no vapour at all

    // The rain that belongs to one byte, mm of water in a day. The steps grow with the value, thus the error
    // is 2 % for a desert and for a rain forest.
    static float rainOf(uint8_t byte) { return .02f * (std::exp(float(byte) / 31) - 1); }

    // The height of the ground in m, for the areas and for the lakes: 0.5 degrees, below 0 = floor of the
    // sea. Row 0 is in the north and column 0 starts at zero degrees east.
    std::vector<int16_t> height;
};

// ---- One year of snow and ice -----------------------------------------------------------------------

// The clock of the snow storms. Storms leave stripes of fresh snow, and after about ten days other storms
// have come. The shader makes the stripes from a number, and it goes softly from one number to the next.
//
// This clock does not know the dates of the year. Beside a second star, the length of the year changes each
// day, and the dates move with it. The stripes would then flicker. The clock only adds the days that go by.
// After a jump of the calendar it works out a new time. Thus one date shows the same storms each time when
// the user goes to it.
class StormClock {
public:
    // `days` is the Julian date. The result grows by one in ten days, and on a longer year by one with each
    // date of the model. Otherwise the storms would flicker when a fast clock shows such a year.
    double at(double days, double yearDays);

private:
    double rounds = 0, last = -1e18;
};

// How large the white areas are, in millions of square kilometres.
struct WhiteAreas {
    double snowNorth = 0, snowSouth = 0; // land under snow, with the ice sheets
    double iceNorth = 0, iceSouth = 0;   // sea under ice
};

// The snow and the ice for all dates of one year, for one climate. A thread works it out (see
// render/seasonmap.h), because it takes longer than one picture.
class SnowYear {
public:
    static constexpr int kDates = 36; // pictures of the year, ten days from one to the next
    static constexpr int kNx = EarthYear::kNx, kNy = EarthYear::kNy, kCells = kNx * kNy;
    static constexpr float kNever = 9500;   // the snow line where no snow lies at any height, m
    static constexpr float kAlways = -3000; // a snow line so far below the ground means: snow without a doubt

    // `air` and `sun` describe the climate, with all changes of the user in them. `stop` ends the work early.
    void make(const EarthYear &year, const EarthClimate &sea, const AirSetup &air, const StarLight &sun,
              const std::atomic<bool> *stop = nullptr);

    bool ready() const { return !line.empty(); }

    // [date][cell]. Date 0 is the point of the orbit that is nearest to the star.
    std::vector<int16_t> line;  // the snow line, m
    std::vector<int16_t> frost; // for the sea: kelvin from the edge of the ice, in hundredths
    std::vector<int16_t> lake;  // the same for the lakes
    // The temperature of the air at the level of the sea, hundredths of a degree C
    std::vector<int16_t> air;
    std::vector<WhiteAreas> areas; // [date]

    // What stays the same all year, [cell]. It describes the Earth of today, thus it does not follow the
    // climate:
    //   x   how high the hills are, km. On flat land a storm leaves snow in long stripes. In the mountains
    //       the height decides
    //   y   the temperature of the warmest month at the level of the sea, degrees C. The plants are used to
    //       it
    //   z   how brown the plants become in the winter, 0 to 1. In a mild winter the grass stays green
    std::vector<vec3> places;

    // The map of one date for the shader. Each cell has four numbers: the snow line in m, the frost of the
    // sea in K, the temperature of the air at the level of the sea in degrees C, and the frost of the lakes
    // in K. Column 0 lies at 180 degrees west, as in all pictures of the game.
    //
    // `days` is the date as a number of days. It chooses the weather: a cold week moves the snow line down,
    // and a warm one moves it up. Thus the edge of the snow is never a smooth curve, and no two winters are
    // the same.
    //
    // The measured ice is a mean of 29 years, and such a mean has a soft edge: 600 km from open water to
    // closed ice in September. The edge of one month is two times sharper, and it lies at another place each
    // year. The map shows such a month.
    void picture(int date, double days, std::vector<float> &out) const;

    // The same four numbers for a fixed state between winter and summer: at each place, half of the dates
    // have more snow, and half have less. Thus this map shows snow where it lies for more than six months. It
    // has no storms and no warm weeks. The program shows it when the clock is too fast for seasons.
    void middle(std::vector<float> &out) const;

    // How much warmer this week is than usual, K. Below zero it is colder. `p` is a place on the ball of
    // radius 1.
    static double warmth(dvec3 p, double days);

    // The edge of the snow is a belt. This is half of its width in metres. `air` is the temperature at the
    // level of the sea in degrees C, and `rise` tells how far the line climbs in ten days, in metres.
    static double snowBelt(double line, double air, double rise);

    // The parts under snow and under ice, 0 to 1, as means over many years. The shader draws one of these
    // years.
    static double snowPart(double height, double line, double belt);
    static double icePart(double frost);

    // How far a change of the climate at one latitude moves the edge of the sea ice, in kelvin of the frost.
    static double iceShift(double change, double lat, double season);

    // The season angle of a date, radians. Two years with different orbits count their dates from different
    // points, but the season angle has one meaning in both.
    double angleOf(int date) const { return season[date]; }

    // The place of a season angle between the dates of this year
    struct Between {
        int nearest, beyond; // the nearest date, and the one on the other side of the angle
        double part;         // how far the angle is on the way from the first one to the second one, 0 to 1
    };

    Between between(double angle) const;

    // The value at any time of the year (see YearPath::timeOf) and at any place. For the tests and the panel.
    double lineAt(double time, double lon, double lat) const;
    double frostAt(double time, double lon, double lat) const;
    double airAt(double time, double lon, double lat) const;
    double snowAt(double time, double lon, double lat, double height) const; // see snowPart()
    WhiteAreas areasAt(double time) const;

private:
    double sample(const std::vector<int16_t> &v, double time, double lon, double lat) const;

    double season[kDates] = {}; // the angle of the season of each date, see YearPath
};
} // namespace qc
