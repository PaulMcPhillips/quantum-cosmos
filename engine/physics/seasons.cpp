#include "seasons.h"
#include "../core/constants.h"
#include "../core/util.h"
#include "sphere.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>

namespace qc {

// ---- The orbit --------------------------------------------------------------------------------------

YearPath::YearPath(const StarLight &s) : ecc(std::clamp(s.ecc, 0., .9)), nearAt(s.nearAt) {}

double YearPath::timeOf(double season) const {
    // The angle at the star (true anomaly) gives the angle at the centre of the orbit (eccentric anomaly),
    // and the equation of Kepler gives the time from it.
    const double v = season - nearAt;
    const double E =
        2 * std::atan2(std::sqrt(1 - ecc) * std::sin(v / 2), std::sqrt(1 + ecc) * std::cos(v / 2));
    const double t = (E - ecc * std::sin(E)) / (2 * k::pi);
    return t - std::floor(t);
}

double YearPath::seasonAt(double time) const {
    const double M = 2 * k::pi * (time - std::floor(time));
    // The equation of Kepler, M = E - e sin E, has no solution in closed form. The method of Newton makes the
    // error much smaller with each step.
    double E = ecc < .8 ? M : k::pi;
    for (int i = 0; i < 12; ++i) E -= (E - ecc * std::sin(E) - M) / (1 - ecc * std::cos(E));
    return nearAt +
           2 * std::atan2(std::sqrt(1 + ecc) * std::sin(E / 2), std::sqrt(1 - ecc) * std::cos(E / 2));
}

double YearPath::lightAt(double season) const {
    const double closer = (1 + ecc * std::cos(season - nearAt)) / (1 - ecc * ecc); // a / r
    return closer * closer;
}

// ---- The storms -------------------------------------------------------------------------------------

double StormClock::at(double days, double yearDays) {
    const double step = std::max(yearDays, 365.2422) / SnowYear::kDates, gone = days - last;
    rounds = std::fabs(gone) > yearDays / 4 ? days / step : rounds + gone / step;
    last = days;
    return rounds;
}

// ---- The measured year ------------------------------------------------------------------------------

bool EarthYear::load(const std::string &folder) {
    air.clear();
    ice.clear();
    rain.clear();
    dry.clear();
    height.clear();
    auto bytes = [](const std::string &path) {
        std::ifstream f(path, std::ios::binary);
        return std::vector<char>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    const std::vector<char> d = bytes(folder + "/earth_seasons.bin");
    const size_t n = size_t(kMonths) * kCells;
    int32_t head[3] = {};
    // Header: four letters, then the number of months and the size of the maps.
    if (d.size() != 16 + 4 * n || memcmp(d.data(), "QCS2", 4) != 0) return false;
    memcpy(head, d.data() + 4, sizeof(head));
    if (head[0] != kMonths || head[1] != kNx || head[2] != kNy) return false;
    // Metres + 32768, column 0 at 180 degrees west
    const std::vector<char> h = bytes(folder + "/earth_height.bin");
    if (h.size() != 720 * 360 * 2) return false;
    height.resize(720 * 360);
    for (int j = 0; j < 360; ++j)
        for (int i = 0; i < 720; ++i) {
            uint16_t v;
            memcpy(&v, h.data() + (size_t(j) * 720 + (i + 360) % 720) * 2, 2);
            height[size_t(j) * 720 + i] = int16_t(int(v) - 32768);
        }
    air.resize(n);
    memcpy(air.data(), d.data() + 16, n);
    const char *map = d.data() + 16; // the other three maps follow the first one
    for (std::vector<uint8_t> *out : {&ice, &rain, &dry}) {
        map += n;
        out->resize(n);
        memcpy(out->data(), map, n);
    }
    return true;
}

// ---- The laws of the snow ---------------------------------------------------------------------------

namespace {
// The numbers of the account. Each one stays in the range that people measured. Together they fit seven sets
// of measurements: the area of the snow in each month (satellites), the days with snow at 34 weather
// stations, the snow maps of the north, the height of 30 glaciers, and the snow lines of the Alps, of the
// Andes and of the high mountains of Asia. See the article maths-snow.
constexpr float kFreeze = 1;   // T1: at this temperature of the air half of what falls is snow, degrees C
constexpr float kMixed = 1.5f; // w: how wide the change from rain to snow is, K (Jennings and others, 2018)
constexpr float kSpread = 3;   // s: how far the single days are from the mean of the month, K
constexpr float kMelt = 1.5f;  // D: melt for each degree above freezing, mm of water in a day
constexpr float kSunMelt = 3;  // what the Sun adds to D when it stands at the zenith all day
// Above the trees the snow melts faster, by this part. No branches give shade there
constexpr float kOpen = 1;
constexpr float kTrees = 10; // trees need a month with at least 10 degrees C (Koeppen, 1884)
// E: snow that goes into the air without melting, mm of water in a day at 0 degrees
constexpr float kDry = .6f;
// What the Sun adds to it. It warms the snow, and warm snow gives more vapour
constexpr float kSunDry = 4.5f;
constexpr float kDryAir = .35f; // both numbers belong to air with 65 % humidity. Dry air takes more
// The part of the snow that stays on the ground. Trees and the wind take the rest
constexpr float kKept = .9f;
constexpr float kUphill = .7f; // more rain and snow on high ground, for each km
constexpr float kThin = 5;     // S1: with this much snow only half of the ground is covered, mm of water
// The snow that makes the ground white, mm of water. This is 3 cm of fresh snow
constexpr float kSeen = 3;
constexpr float kDeep = 20000; // more snow than this becomes ice and flows away, mm
// How much colder each metre of height is, K. EarthYear::air uses the same value
constexpr float kLapse = .0065f;

constexpr int kSteps = 2 * SnowYear::kDates; // steps of the account in one year, five days each
constexpr int kBands = 24;                   // heights for which it runs
constexpr float kLowest = -450;              // the first height, m. The shore of the Dead Sea is at -430

float smooth01(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

// The laws of the header as tables. The account asks for them 200 million times.
//
// The heights stand in such a distance that the air becomes colder by exactly 22 steps of the table from one
// to the next. Thus one temperature at the lowest height chooses a row, and this row has the values for all
// 24 heights side by side. The processor then works on eight heights at once.
struct Laws {
    static constexpr float kFrom = -100, kPer = 8; // the first temperature, and the rows for each kelvin
    static constexpr int kRows = 1400, kStep = 22;
    std::vector<float> fall, melt, dry; // [row][height]

    static constexpr float kBand = kStep / kPer / kLapse; // m from one height to the next

    Laws() : fall(size_t(kRows) * kBands), melt(fall.size()), dry(fall.size()) {
        for (int r = 0; r < kRows; ++r)
            for (int b = 0; b < kBands; ++b) {
                const double T = kFrom + (r - b * kStep) / double(kPer), x = T / kSpread;
                const double phi = std::exp(-x * x / 2) / std::sqrt(2 * k::pi);
                const size_t n = size_t(r) * kBands + b;
                fall[n] = float(.5 * std::erfc((T - kFreeze) / std::hypot(kSpread, kMixed) / std::sqrt(2.)));
                melt[n] = float(kSpread * (phi + x * .5 * std::erfc(-x / std::sqrt(2.))));
                // Cold air has almost no room for vapour: 2.4 times less for each ten degrees (Clausius,
                // Clapeyron)
                dry[n] = float(std::exp(.088 * std::min(T, 0.)));
            }
    }

    static size_t row(float T) { // `T` is the temperature at the lowest height
        return size_t(std::clamp((T - kFrom) * kPer + .5f, 0.f, float(kRows - 1))) * kBands;
    }
};

const Laws &laws() {
    static const Laws l;
    return l;
}

// One step of the account for all heights. `fall` is the snow of this step in mm, for air far below freezing.
// `melt` and `dry` are the losses of this step from ground that is covered completely. `lift` and `bare` say
// how much more snow falls at each height, and how much faster it melts there. The tables f, m and e come
// from Laws.
//
// Thin snow covers only a part of the ground, thus it loses only this part. When the loss at the END of the
// step counts, the new amount S has a closed solution:
//
//     S = A - L S / (S + S1)     with A = the snow before the loss, L = the loss of a full cover
//
// It never becomes negative, for steps of any length.
void account(float *S, const float *lift, const float *bare, float fall, float melt, float dry,
             const float *f, const float *m, const float *e) {
    for (int b = 0; b < kBands; ++b) {
        const float A = S[b] + fall * lift[b] * f[b];
        const float B = kThin + melt * bare[b] * m[b] + dry * e[b] - A;
        const float s = .5f * (std::sqrt(B * B + 4 * kThin * A) - B);
        S[b] = s < kDeep ? s : kDeep;
    }
}

// The height at which the snow starts to hide the ground, m. Between two heights the logarithm of the snow is
// nearly a straight line, because the melt grows with each metre down.
float lineOf(const float *S) {
    int b = 0;
    while (b < kBands && S[b] < kSeen) ++b; // the lowest height with enough snow
    if (b == kBands) return SnowYear::kNever;
    if (b == 0) { // snow at the lowest height too. How far below it would the snow end?
        const float slope = std::max(std::log(S[1] / S[0]), .02f) / Laws::kBand;
        return std::max(kLowest - std::log(S[0] / kSeen) / slope, SnowYear::kAlways);
    }
    const float under = std::max(S[b - 1], .001f);
    return kLowest + (b - 1 + std::log(kSeen / under) / std::log(S[b] / under)) * Laws::kBand;
}

// Lakes that do not freeze like the others, because they are deep: the box around each lake, and the days in
// which its water follows the air. A shallow lake of 10 m needs 40 days. Each metre of the mean depth adds
// nearly four days, and from 110 days on the depth has no effect, because only the water near the top must
// cool. Issyk-Kul is salty and 280 m deep: it never freezes.
constexpr struct DeepLake {
    float south, north, west, east, delay;
} kDeepLakes[] = {
    {51, 56, 103, 111, 110}, // Baikal
    {64, 68, 233, 243, 110}, // Great Bear Lake
    {60, 63, 242, 252, 110}, // Great Slave Lake
    {30, 33, 86, 92, 100},   // Nam Co and Siling Co in Tibet
    {36, 38, 99, 101, 75},   // Qinghai
    {42, 43, 76, 79, 5000},  // Issyk-Kul
};

// Some lakes are so large that the satellites measured their ice, as on the sea.
bool isLargeLake(double lat, double lon) {                         // degrees, 0 to 360 for the longitude
    return (lat > 41 && lat < 49.5 && lon > 267 && lon < 284.5) || // the Great Lakes of America
           (lat > 59.5 && lat < 62 && lon > 30 && lon < 33.5) ||   // Ladoga
           (lat > 36 && lat < 48 && lon > 46 && lon < 55);         // the Caspian Sea
}

// The ice of a lake for each date, in the same numbers as the ice of the sea. `T` is the air over the lake
// and `light` the light of the Sun at each step (1 = in the zenith all day), and `delay` the time in which
// the water follows the air, in days. A deep lake holds more heat, thus it freezes later. When the water has
// reached zero degrees, ice grows on it. The heat must go through the ice, thus thick ice grows slowly
// (Stefan, 1891). In the spring most of the melt comes from the Sun, and it starts when the air is still
// below zero.
void lakeIce(const float *T, const float *light, float delay, float days, float *out) {
    float heat = std::max(T[0], 0.f), ice = 0; // degrees C of the water, and m of ice
    // Four parts of the step: thin ice changes quickly
    const float d = days / 4, follow = 1 - std::exp(-d / delay);
    for (int t = 0; t < 2 * kSteps; ++t) { // the second year counts
        const float here = T[t % kSteps];
        const float melts =
            .0015f * std::max(here, 0.f) + .07f * light[t % kSteps] * std::clamp(1 + here / 10, 0.f, 1.f);
        for (int q = 0; q < 4; ++q) {
            if (ice > 0 || (heat <= 0 && here < 0)) {
                const float grows = std::max(-here, 0.f) * 6.2e-4f / (ice + .1f) - melts;
                ice = std::max(ice + d * grows, 0.f);
            } else
                heat = std::max(heat + (here - heat) * follow, 0.f);
        }
        if (t >= kSteps && t % 2 == 0)
            out[t % kSteps / 2] = ice > 0 ? -1 + 3 * std::min(ice / .2f, 1.f) + 6 * ice : -1 - heat;
    }
}

// The distance from each cell to the nearest open water, km. The way goes from cell to cell, also over land.
// Two runs over the map, one from each corner, carry the distance on. The map is round, thus they run three
// times.
std::vector<float> wayToWater(const std::vector<uint8_t> &open) {
    constexpr int nx = SnowYear::kNx, ny = SnowYear::kNy;
    std::vector<float> d(open.size());
    for (size_t n = 0; n < d.size(); ++n) d[n] = open[n] ? 0.f : 1e6f;
    auto pull = [&](int i, int j, int p, int q, float east) { // from the cell beside this one
        if (j + q < 0 || j + q >= ny) return;
        const float step = std::sqrt((p ? east * east : 0.f) + (q ? 111.f * 111.f : 0.f));
        float &mine = d[size_t(j) * nx + i];
        mine = std::min(mine, d[size_t(j + q) * nx + (i + p + nx) % nx] + step);
    };
    for (int run = 0; run < 3; ++run) {
        for (int j = 0; j < ny; ++j) {
            const float east = 111.f * float(std::cos(latOf(j, ny)));
            for (int i = 0; i < nx; ++i) {
                pull(i, j, -1, 0, east);
                for (int p = -1; p <= 1; ++p) pull(i, j, p, -1, east);
            }
            for (int i = nx - 1; i >= 0; --i) pull(i, j, 1, 0, east);
        }
        for (int j = ny - 1; j >= 0; --j) {
            const float east = 111.f * float(std::cos(latOf(j, ny)));
            for (int i = nx - 1; i >= 0; --i) {
                pull(i, j, 1, 0, east);
                for (int p = -1; p <= 1; ++p) pull(i, j, p, 1, east);
            }
            for (int i = 0; i < nx; ++i) pull(i, j, -1, 0, east);
        }
    }
    return d;
}

// Fills the empty cells of a map (0 in `full`) from the full cells beside them (1). A cell with the number 2
// keeps its value and gives nothing to the others. `passes` = how many cells wide.
void grow(float *v, std::vector<uint8_t> &full, int passes) {
    constexpr int nx = SnowYear::kNx, ny = SnowYear::kNy;
    std::vector<int> empty, left;
    std::vector<std::pair<int, float>> found; // the new values of this pass. They wait until the pass is over
    for (int n = 0; n < nx * ny; ++n)
        if (!full[n]) empty.push_back(n);
    for (int pass = 0; pass < passes && !empty.empty(); ++pass) {
        found.clear();
        left.clear();
        for (const int n : empty) {
            const int i = n % nx, j = n / nx;
            float sum = 0;
            int count = 0;
            for (int q = std::max(j - 1, 0); q <= std::min(j + 1, ny - 1); ++q)
                for (int x = -1; x <= 1; ++x)
                    if (const int at = q * nx + (i + x + nx) % nx; full[at] == 1) {
                        sum += v[at];
                        ++count;
                    }
            if (count)
                found.push_back({n, sum / float(count)});
            else
                left.push_back(n);
        }
        if (found.empty()) return;
        for (const auto &[n, value] : found) {
            v[n] = value;
            full[n] = 1;
        }
        std::swap(empty, left);
    }
}

// Makes the marked cells smooth: each one gets the mean of all cells that are not further away than `km`. The
// cells with the number 2 in `full` do not count. First each row gets its sums, and then each cell adds the
// rows around it.
void soften(float *v, const std::vector<uint8_t> &full, const std::vector<uint8_t> &marked, float km) {
    constexpr int nx = SnowYear::kNx, ny = SnowYear::kNy;
    std::vector<glm::vec2> row(size_t(nx) * ny); // the sum of the values, and how many
    for (int j = 0; j < ny; ++j) {
        const int half = std::min(int(km / (111 * std::cos(latOf(j, ny)))), nx / 2 - 1);
        const size_t first = size_t(j) * nx;
        glm::vec2 sum{0};
        auto add = [&](int i, float sign) {
            const size_t n = first + (i + nx) % nx;
            if (full[n] == 1) sum += sign * glm::vec2(v[n], 1);
        };
        for (int i = -half; i <= half; ++i) add(i, 1);
        for (int i = 0; i < nx; ++i) {
            row[first + i] = sum;
            add(i - half, -1);
            add(i + half + 1, 1);
        }
    }
    const int high = int(km / 111);
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const size_t n = size_t(j) * nx + i;
            if (!marked[n]) continue;
            glm::vec2 sum{0};
            for (int q = std::max(j - high, 0); q <= std::min(j + high, ny - 1); ++q)
                sum += row[size_t(q) * nx + i];
            if (sum.y > .5f) v[n] = sum.x / sum.y;
        }
}

int16_t whole(float v) { return int16_t(std::lround(std::clamp(v, -32000.f, 32000.f))); }

// How far the snow line climbs from one date to the next, m: the mean of the steps before and after the date.
float riseOf(const std::vector<int16_t> &line, int date, size_t cell) {
    const int before = (date + SnowYear::kDates - 1) % SnowYear::kDates,
              after = (date + 1) % SnowYear::kDates;
    return .5f * float(line[size_t(after) * SnowYear::kCells + cell] -
                       line[size_t(before) * SnowYear::kCells + cell]);
}

// The opposite of icePart(): the frost that belongs to a measured part between 0 and 1.
float frostOf(float part) {
    // t^2 (3 - 2t) = part has this solution (a cubic equation with three real roots)
    const float t = .5f - std::sin(std::asin(std::clamp(1 - 2 * part, -1.f, 1.f)) / 3);
    return 3 * t - 1;
}
} // namespace

// The snow line is a mean over many years. Two things make a belt of it.
//
// 1. Storms. In the cold months each storm leaves its own track, and then this snow melts again. But no snow
//    falls where the air has 7.5 degrees in the mean of the month. Thus the belt is wide where the air at the
//    line is colder than one degree, and small where it is warmer than five. In the late summer most lines
//    stand in air of one to five degrees. The belt is then wider than the real change from year to year
//    (100 m in New Zealand and 108 m in the Karakoram), because it also stands for the sunny and the shady
//    sides of the mountains.
// 2. The spring. On flat land in the north the line climbs by about 300 m in ten days. When the spring comes
//    one week later, the line of the same date is at a different height.
//
// The standard deviation is .45 of the result: 450 m for the widest belt, and 180 m for the smallest.
double SnowYear::snowBelt(double line, double air, double rise) {
    const double storms = (7.5 - (air - kLapse * line)) / 6.5, spring = std::fabs(rise) / 250;
    return 1000 * std::clamp(std::max(storms, spring), .4, 1.);
}

double SnowYear::snowPart(double height, double line, double belt) {
    return smooth01(float((height - line) / (2 * belt) + .5));
}

double SnowYear::icePart(double frost) { return smooth01(float((frost + 1) / 3)); }

// How thin the ice of the Arctic is, 0 = winter, 1 = the end of the summer.
static double thinIce(double season) {
    const double late = .5 - .5 * std::cos(season); // 0 in March, 1 in September
    return late * late;
}

double SnowYear::iceShift(double change, double lat, double season) {
    // The Arctic answers more strongly than the rest of the Earth. It is a sea between continents, and where
    // bright ice melts, dark water takes in more light and heat. At the end of the summer the ice is only one
    // to two metres thick, thus a small change melts it at many places at once. For each kelvin of the whole
    // Earth the Arctic loses 1.6 million km^2 of ice in March, but 3.3 to 4 million in September (Notz and
    // Stroeve, 2016; Stroeve and Notz, 2018). When the change is large, no more ice is left to melt, and the
    // extra part ends.
    const double arctic = smooth01(float((lat - .7) / .35)); // 40 to 60 degrees north
    return change * (1 + arctic * (1.6 + 1.2 * thinIce(season)) / (1 + std::fabs(change) / 4));
}

// ---- The year ---------------------------------------------------------------------------------------

void SnowYear::make(const EarthYear &year, const EarthClimate &climate, const AirSetup &setup,
                    const StarLight &sun, const std::atomic<bool> *stop) {
    line.clear();
    if (!year.ready() || !climate.ready()) return;
    const YearPath path(sun), home{StarLight{}}; // the orbit of this Earth, and the one of the real Earth

    // 1. The climate of both worlds at each step. The season angle connects them: it says how the north pole
    //    leans, on every orbit. `month` counts the measured months: 0 = the middle of January.
    AirSetup earth; // the values with which this struct starts are the ones of the real Earth
    earth.flux = 1361. / 4;
    earth.climate = setup.climate; // both follow the same law of the light, see SunClimate::make()

    struct Step {
        int from, to; // the two measured months around this date, and the part of the second one
        float mix;
        float landNear, seaNear; // extra warmth from the distance to the Sun, K
        float wasLand, wasSea;   // the same for the real Earth. The measured values hold it already
        // The light of all stars over the mean light of the real Earth, and the latitude below the star that
        // makes the year, radians
        float light, below;
        float season;
    } steps[kSteps];

    SunClimate now, real;
    for (int t = 0; t < kSteps; ++t) {
        StarLight here = sun, there;
        here.season = path.seasonAt(double(t) / kSteps);
        here.light = path.lightAt(here.season);
        there.season = here.season;
        there.light = home.lightAt(here.season);
        now.make(setup, here);
        real.make(earth, there);
        // Thick air makes the seasons later. The real Earth is nearest to the Sun three days after the start
        // of the year, see realEarth().
        double m = (home.timeOf(here.season - (now.landLag - real.landLag)) + 3 / 365.2422) * 12 - .5;
        m -= std::floor(m / 12) * 12;
        const int a = int(m) % 12;
        steps[t] = {a,
                    (a + 1) % 12,
                    float(m - std::floor(m)),
                    float(now.landNear),
                    float(now.seaNear),
                    float(real.landNear),
                    float(real.seaNear),
                    float(sun.withOthers(here.light) * sun.flux / earth.flux),
                    float(std::asin(std::sin(sun.tilt) * std::sin(here.season))),
                    float(here.season)};
    }
    // How strong the seasons are against the real ones. Without a tilt there are no seasons.
    const float stronger = float(std::min(now.landSwing / real.landSwing, 4.));
    const float seaStronger = float(std::min(now.seaSwing / real.seaSwing, 4.));
    const float days = float(sun.yearSeconds / k::day / kSteps);

    // 2. The temperature and the rain of the real year in each cell. Over the sea the air has nearly the
    //    temperature of the water, thus also a small island far from all stations gets its snow line. Closed
    //    ice keeps the heat of the water below it, and the air above it becomes as cold as over the land
    //    around the sea.
    constexpr int M = EarthYear::kMonths;
    std::vector<float> warm(size_t(M) * kCells), wet(warm.size()), water(warm.size());
    std::vector<uint8_t> isSea(kCells), known(kCells), ice_(kCells);
    // The map of the ice also marks some lakes as sea, for example the Aral Sea and Lake Victoria, but nobody
    // measured them: they have no ice and no temperature in any month. They count as land, and get the ice of
    // a lake.
    for (int m = 0; m < M; ++m)
        for (int n = 0; n < kCells; ++n) {
            const uint8_t part = year.ice[size_t(m) * kCells + n];
            if (part == EarthYear::kNoSea || isSea[n]) continue;
            isSea[n] = part > 4 || climate.seaTemp((n % kNx + .5) * 2 * k::pi / kNx, latOf(n / kNx, kNy),
                                                   (m + .5) / M) > 0;
        }
    for (int m = 0; m < M; ++m) {
        const double part = (m + .5) / M; // the middle of this month
        std::vector<float> rain(kCells);
        for (int j = 0; j < kNy; ++j) {
            const double lat = latOf(j, kNy);
            for (int i = 0; i < kNx; ++i) {
                const size_t cell = size_t(j) * kNx + i, n = size_t(m) * kCells + cell;
                const double lon = (i + .5) * 2 * k::pi / kNx, sea = climate.seaTemp(lon, lat, part);
                water[n] = sea > 0 ? float(sea - 273.15) : 0.f;
                const bool closed = isSea[cell] && year.ice[n] >= 50;
                known[cell] = year.air[n] != EarthYear::kNoLand ? 1 : sea > 0 && !closed ? 2 : 0;
                ice_[cell] = closed && !known[cell];
                warm[n] = year.air[n] != EarthYear::kNoLand ? year.air[n] * .5f : water[n];
                rain[cell] = float(climate.rainfall(lon, lat, part));
            }
        }
        // Nobody counts the rain on the sea and in Antarctica with gauges. There the map of the weather
        // helps. It has cells of 2.5 degrees, and the mean of nine cells here takes their corners away.
        for (int j = 0; j < kNy; ++j)
            for (int i = 0; i < kNx; ++i) {
                const size_t n = (size_t(m) * kNy + j) * kNx + i;
                wet[n] = EarthYear::rainOf(year.rain[n]);
                if (year.rain[n] != EarthYear::kNoRain) continue;
                float sum = 0;
                for (int q = 0; q < 9; ++q)
                    sum += rain[size_t(std::clamp(j - 1 + q / 3, 0, kNy - 1)) * kNx +
                                (i - 1 + q % 3 + kNx) % kNx];
                wet[n] = sum / 9;
            }
        grow(&warm[size_t(m) * kCells], known, kNx);         // the middle of Antarctica has no stations
        soften(&warm[size_t(m) * kCells], known, ice_, 700); // or each coast would throw a ray over the pole
    }
    if (stop && *stop) return;

    // The mean height of the ground in each cell, and the lowest height, where the lakes are, m
    std::vector<float> ground(kCells), valley(kCells);
    places.resize(kCells);
    for (int j = 0; j < kNy; ++j)
        for (int i = 0; i < kNx; ++i) {
            const size_t cell = size_t(j) * kNx + i;
            float sum = 0, low = 1e9f, lowest = 1e9f, highest = 0;
            for (int q = 0; q < 16; ++q) { // the 2 x 2 heights of the cell, and one more on each side
                const int y = std::clamp(2 * j - 1 + q / 4, 0, 359), x = (2 * i - 1 + q % 4 + 720) % 720;
                const float h = std::max<float>(year.height[size_t(y) * 720 + x], 0.f);
                lowest = std::min(lowest, h);
                highest = std::max(highest, h);
                if (q % 4 % 3 && q / 4 % 3) sum += h, low = std::min(low, h);
            }
            ground[cell] = sum / 4;
            valley[cell] = low;
            // The colours of twelve pictures of NASA give this law: the grass becomes brown where the coldest
            // month is colder than 9 degrees, and all plants do it where the winter is much colder than the
            // summer.
            float hot = -99, cold = 99;
            for (int m = 0; m < M; ++m) {
                hot = std::max(hot, warm[size_t(m) * kCells + cell]);
                cold = std::min(cold, warm[size_t(m) * kCells + cell]);
            }
            const float chill = 1 - (cold - kLapse * ground[cell]) / 9;
            places[cell] = {(highest - lowest) / 1000, hot,
                            std::max(smooth01(chill), smooth01((hot - cold - 14) / 8))};
        }

    // 3. The account of the snow, and the ice of the lakes. Each row of the map is a job of its own.
    std::vector<int16_t> outLine(size_t(kDates) * kCells), outFrost(outLine.size()), outAir(outLine.size());
    std::vector<float> lakes(size_t(kDates) * kCells);
    const Laws &law = laws();
    parallelFor(
        kNy,
        [&](int from, int to) {
            float T[kSteps], P[kSteps], melt[kSteps], dry[kSteps], over[kSteps], ice[kDates], light[kSteps],
                near_[kSteps];
            for (int j = from; j < to; ++j) {
                if (stop && *stop) return;
                const double lat = latOf(j, kNy), x = std::sin(lat);
                // The mean of the year at this latitude, against the real Earth
                const float shift = float(now.yearMean(x) - real.yearMean(x));
                // Warm air carries more water: 2.5 % for each kelvin (measured, and from models of the
                // climate)
                const float more = float(std::exp(.025 * std::clamp(shift, -60.f, 40.f)) *
                                         std::min(setup.water / earth.water, 1.5));
                // A high Sun takes away much more snow than a low one at the same temperature.
                // The distance to the Sun changes the light, and thus it does little in the polar night.
                for (int t = 0; t < kSteps; ++t) {
                    const float day = float(SunClimate::dayLight(lat, steps[t].below));
                    light[t] = steps[t].light * day;
                    // 1 = at least as much light as the mean of the globe
                    near_[t] = std::clamp(4 * day, .1f, 1.f);
                    melt[t] = (kMelt + kSunMelt * light[t]) * days;
                    dry[t] = (kDry + kSunDry * light[t]) * days;
                }
                for (int i = 0; i < kNx; ++i) {
                    const size_t cell = size_t(j) * kNx + i;
                    float mean = 0, hottest = -99, loss[kSteps];
                    for (int m = 0; m < M; ++m) mean += warm[size_t(m) * kCells + cell] / M;
                    for (int t = 0; t < kSteps; ++t) {
                        const Step &s = steps[t];
                        const size_t a = size_t(s.from) * kCells + cell, b = size_t(s.to) * kCells + cell;
                        const float was = warm[a] + (warm[b] - warm[a]) * s.mix;
                        T[t] = mean + stronger * (was - mean - s.wasLand * near_[t]) + shift +
                               s.landNear * near_[t];
                        over[t] = T[t];
                        // A forest needs centuries to move. Thus the trees stay where the climate of today
                        // puts them, as on the colour map of the Earth.
                        hottest = std::max(hottest, was);
                        // Ice that melts keeps the air above it at zero degrees. In a warmer climate this ice
                        // goes away, thus the limit rises with the climate.
                        if (isSea[cell] && year.ice[a] + (year.ice[b] - year.ice[a]) * s.mix >= 50)
                            T[t] = std::min(T[t], std::max(T[t] - was, 0.f));
                        P[t] = (wet[a] + (wet[b] - wet[a]) * s.mix) * more * kKept * days;
                        // When the climate changes, the humidity in per cent stays nearly the same
                        // 200 = no vapour
                        const float thirst = year.dry[a] + (year.dry[b] - year.dry[a]) * s.mix;
                        loss[t] = dry[t] * thirst / 200 / kDryAir;
                    }

                    // The account starts empty on the day that is nearest to the Sun. After one year it is
                    // right, thus the second year counts.
                    float S[kBands] = {}, lift[kBands], bare[kBands];
                    for (int b = 0; b < kBands; ++b) {
                        const float h = kLowest + b * Laws::kBand;
                        lift[b] = std::clamp(1 + kUphill * (h - ground[cell]) / 1000, .5f, 2.5f);
                        // The forest ends in a belt of about 450 m. Without mountains and far in the north it
                        // is the same: the tundra has no trees.
                        bare[b] = 1 + kOpen * smooth01((kTrees + 1.5f - (hottest - kLapse * h)) / 3);
                    }
                    for (int t = 0; t < 2 * kSteps; ++t) {
                        const int n = t % kSteps;
                        const size_t row = Laws::row(T[n] - kLapse * kLowest);
                        account(S, lift, bare, P[n], melt[n], loss[n], &law.fall[row], &law.melt[row],
                                &law.dry[row]);
                        if (t < kSteps || t % 2) continue;
                        const size_t at = size_t(n / 2) * kCells + cell;
                        outLine[at] = whole(lineOf(S));
                        outAir[at] = whole(100 * over[n]);
                    }

                    if (isSea[cell]) continue;
                    for (int t = 0; t < kSteps; ++t) over[t] -= kLapse * valley[cell];
                    float delay = 40;
                    for (const DeepLake &l : kDeepLakes)
                        if (89.5f - j > l.south && 89.5f - j < l.north && i + .5f > l.west &&
                            i + .5f < l.east)
                            delay = l.delay;
                    lakeIce(over, light, delay, days, ice);
                    for (int date = 0; date < kDates; ++date) lakes[size_t(date) * kCells + cell] = ice[date];
                }
            }
        },
        4);
    if (stop && *stop) return;

    // 4. The ice on the sea. Each measured month becomes two maps in kelvin of frost:
    //      seen   its icePart() is the part of the water that the satellites saw under ice
    //      edge   how far the place is from the edge of the ice. Outside, the temperature of the water says
    //             it. In the ice the way to the open water says it: one kelvin for each 100 km
    //    A warmer climate moves the edge. The measured part stays as it is until the edge comes near.
    std::vector<float> seen(size_t(M) * kCells, 0.f), edge(seen.size(), 0.f), middle(kCells, 0.f);
    // The sea and the land beside it, and the water without ice
    std::vector<uint8_t> coast(kCells), open(kCells);
    for (int m = 0; m < M; ++m) {
        if (stop && *stop) return;
        const uint8_t *measured = &year.ice[size_t(m) * kCells];
        const float *degrees = &water[size_t(m) * kCells];
        float *part = &seen[size_t(m) * kCells], *far_ = &edge[size_t(m) * kCells];
        const float inside = float(1 - .75 * thinIce(realEarth((m + .5) / M).season)); // for the Arctic
        for (int n = 0; n < kCells; ++n) open[n] = isSea[n] && measured[n] < 50;
        const std::vector<float> way = wayToWater(open);
        for (int n = 0; n < kCells; ++n) {
            if (!isSea[n]) continue;
            part[n] =
                measured[n] > 4 ? frostOf(measured[n] / 100.f) : -.7f - std::max(degrees[n] + 1.8f, 0.f);
            // Thin ice melts at many places at once, thus the distance from the edge protects it less.
            far_[n] = part[n] + way[n] / 100 * (n < kCells / 2 ? inside : 1);
        }
        for (float *map : {part, far_}) { // the coast on the picture is finer than these cells
            coast = isSea;
            grow(map, coast, 2);
        }
        for (int n = 0; n < kCells; ++n) middle[n] += far_[n] / M;
    }
    for (int j = 0; j < kNy; ++j) {
        if (stop && *stop) return;
        const double lat = latOf(j, kNy), x = std::sin(lat);
        const double shift = now.yearMean(x) - real.yearMean(x);
        for (int date = 0; date < kDates; ++date) {
            const Step &s = steps[2 * date];
            const float moved = float(iceShift(shift + s.seaNear - s.wasSea, lat, s.season));
            // In a colder climate the gaps between the floes close. This starts slowly: storms and currents
            // open the ice in each winter, and a slightly colder year does not stop them. With other seasons
            // the measured part says nothing any more.
            const float colder = std::max(-moved, 0.f),
                        gaps = colder * colder / (colder + 3) + 10 * std::fabs(1 - seaStronger);
            for (int i = 0; i < kNx; ++i) {
                const size_t cell = size_t(j) * kNx + i, n = size_t(date) * kCells + cell;
                float f = lakes[n];
                if (coast[cell]) {
                    const size_t a = size_t(s.from) * kCells + cell, b = size_t(s.to) * kCells + cell;
                    const float here = edge[a] + (edge[b] - edge[a]) * s.mix;
                    f = std::min(middle[cell] + seaStronger * (here - middle[cell]) - moved,
                                 seen[a] + (seen[b] - seen[a]) * s.mix + gaps);
                }
                outFrost[n] = whole(100 * f);
                if (isSea[cell]) lakes[n] = isLargeLake(89.5 - j, i + .5) ? f : -5;
            }
        }
    }
    // A lake near the coast can lie in a cell of the sea. It gets the ice of the land beside it.
    std::vector<int16_t> outLake(outLine.size());
    std::vector<uint8_t> inland(kCells);
    for (int date = 0; date < kDates; ++date) {
        if (stop && *stop) return;
        float *map = &lakes[size_t(date) * kCells];
        for (int n = 0; n < kCells; ++n) inland[n] = !isSea[n] || isLargeLake(89.5 - n / kNx, n % kNx + .5);
        grow(map, inland, 2);
        for (int n = 0; n < kCells; ++n) outLake[size_t(date) * kCells + n] = whole(100 * map[n]);
    }

    // Near a pole the cells become very narrow, and the picture would show a star there. Thus each row near
    // the pole gets the mean of as many cells as fit into 111 km.
    std::vector<int16_t> row(kNx);
    for (std::vector<int16_t> *map : {&outFrost, &outLine, &outAir, &outLake})
        for (int date = 0; date < kDates; ++date)
            for (int j = 0; j < kNy; ++j) {
                const int half = std::min(int(.5 / std::cos(latOf(j, kNy))), kNx / 2 - 1);
                if (half < 1) continue;
                int16_t *r = &(*map)[(size_t(date) * kNy + j) * kNx];
                std::copy_n(r, kNx, row.data());
                for (int i = 0; i < kNx; ++i) {
                    int sum = 0;
                    for (int p = -half; p <= half; ++p) sum += row[(i + p + kNx) % kNx];
                    r[i] = int16_t(sum / (2 * half + 1));
                }
            }

    if (stop && *stop) return;

    // 5. The white areas. The heights have four values for each cell.
    areas.assign(kDates, {});
    for (int date = 0; date < kDates; ++date)
        for (int j = 0; j < kNy; ++j) {
            const double lat = latOf(j, kNy);
            const double size = std::cos(lat) * 111.19 * 111.19 / 1e6; // one cell, millions of km^2
            double snow = 0, ice = 0;
            for (int i = 0; i < kNx; ++i) {
                const size_t cell = size_t(j) * kNx + i, n = size_t(date) * kCells + cell;
                const double frozen = isSea[cell] ? icePart(outFrost[n] * .01) : 0;
                const double belt = snowBelt(outLine[n], outAir[n] * .01, riseOf(outLine, date, cell));
                for (int q = 0; q < 4; ++q) {
                    const int h = year.height[size_t(2 * j + q / 2) * 720 + 2 * i + q % 2];
                    (h > 0 ? snow : ice) += (h > 0 ? snowPart(h, outLine[n], belt) : frozen) / 4;
                }
            }
            WhiteAreas &a = areas[date];
            (lat > 0 ? a.snowNorth : a.snowSouth) += snow * size;
            (lat > 0 ? a.iceNorth : a.iceSouth) += ice * size;
        }
    for (int date = 0; date < kDates; ++date) season[date] = path.seasonAt(double(date) / kDates);
    lake = std::move(outLake);
    frost = std::move(outFrost);
    air = std::move(outAir);
    line = std::move(outLine); // the last one, because ready() looks at it
}

// ---- The picture ------------------------------------------------------------------------------------

// Smooth noise from 0 to 1: a random number on each corner of a lattice, and a soft curve between the
// corners.
static double lattice(dvec3 p) {
    const dvec3 cell = glm::floor(p), f = p - cell, w = f * f * (3. - 2. * f);
    double sum = 0;
    for (int n = 0; n < 8; ++n) {
        const int x = n & 1, y = n >> 1 & 1, z = n >> 2;
        const uint64_t corner =
            hash64(uint64_t(int64_t(cell.x) + x) * 73856093ull ^ uint64_t(int64_t(cell.y) + y) * 19349663ull ^
                   uint64_t(int64_t(cell.z) + z) * 83492791ull);
        sum += double(corner >> 40) / double(1 << 24) * (x ? w.x : 1 - w.x) * (y ? w.y : 1 - w.y) *
               (z ? w.z : 1 - w.z);
    }
    return sum;
}

double SnowYear::warmth(dvec3 p, double days) {
    // Two sizes of weather: 2000 km, which changes in about ten days, and 900 km, which changes in seven. The
    // place moves through the noise with the time, thus the field changes smoothly and never comes back.
    const double t = days / 7.6;
    const double large = lattice(p * 3.2 + dvec3(.55, .32, -.41) * t + 50.);
    const double small = lattice(p * 7.1 + dvec3(-.62, .71, .48) * t + 90.);
    return 9 * (large - .5) + 5 * (small - .5);
}

// How far the edge of the ice lies from its usual place in this month, in kelvin of the frost. Above zero
// there is less ice. The field is 2000 km wide and changes in ten weeks.
static double iceMonth(dvec3 p, double days) {
    return 3 * (lattice(p * 3. + dvec3(.48, -.36, .8) * (days / 70) + 20.) - .5);
}

void SnowYear::picture(int date, double days, std::vector<float> &out) const {
    out.resize(size_t(kCells) * 4);
    parallelFor(
        kNy,
        [&](int from, int to) {
            for (int j = from; j < to; ++j) {
                const double lat = latOf(j, kNy), c = std::cos(lat), s = std::sin(lat);
                // How much sharper the edge of one month is than the mean of 29 years: 1.6 times in the
                // winter and 2.5 times in the late summer (measured in the same data)
                const float sharp = float(.6 + .9 * thinIce(season[date] + (lat > 0 ? 0 : k::pi)));
                for (int i = 0; i < kNx; ++i) {
                    const int east = (i + kNx / 2) % kNx; // the maps of the model start at zero degrees
                    const size_t cell = size_t(j) * kNx + east, n = size_t(date) * kCells + cell;
                    const double lon = lonOf(i, kNx);
                    const dvec3 p{c * std::cos(lon), c * std::sin(lon), s};
                    const float week = float(warmth(p, days));
                    float *o = &out[(size_t(j) * kNx + i) * 4];
                    // A warm week lifts the line by 150 m for each kelvin, but not in the summer, see
                    // snowBelt()
                    o[0] =
                        float(line[n]) + week / kLapse * .001f *
                                             float(snowBelt(line[n], air[n] * .01, riseOf(line, date, cell)));
                    // Deep inside the ice nothing moves. At its edge, each month has more or less ice than
                    // usual.
                    const float f = float(frost[n]) * .01f, edge = 1 - smooth01((f - .6f) / .8f);
                    o[1] = f + edge * (sharp * (f - .5f) - float(iceMonth(p, days)) - .1f * week);
                    o[2] = float(air[n]) * .01f + week;
                    o[3] = float(lake[n]) * .01f;
                }
            }
        },
        8);
}

double SnowYear::sample(const std::vector<int16_t> &v, double time, double lon, double lat) const {
    if (v.empty()) return 0;
    const double t = (time - std::floor(time)) * kDates;
    const int d0 = int(t) % kDates, d1 = (d0 + 1) % kDates;
    double x = lon / (2 * k::pi) * kNx - .5, y = (k::pi / 2 - lat) / k::pi * kNy - .5;
    x -= std::floor(x / kNx) * kNx;
    y = std::clamp(y, 0., kNy - 1.);
    const int i = int(x), j = std::min(int(y), kNy - 2);
    const double fx = x - i, fy = y - j, ft = t - std::floor(t);
    auto map = [&](int d) { // between the four cells around the place
        auto at = [&](int p, int q) { return double(v[(size_t(d) * kNy + j + q) * kNx + (i + p) % kNx]); };
        return (at(0, 0) * (1 - fx) + at(1, 0) * fx) * (1 - fy) + (at(0, 1) * (1 - fx) + at(1, 1) * fx) * fy;
    };
    return map(d0) * (1 - ft) + map(d1) * ft;
}

double SnowYear::lineAt(double time, double lon, double lat) const { return sample(line, time, lon, lat); }

double SnowYear::frostAt(double time, double lon, double lat) const {
    return .01 * sample(frost, time, lon, lat);
}

double SnowYear::snowAt(double time, double lon, double lat, double height) const {
    const double step = .5 / kDates, now = lineAt(time, lon, lat);
    const double rise = lineAt(time + step, lon, lat) - lineAt(time - step, lon, lat);
    return snowPart(height, now, snowBelt(now, airAt(time, lon, lat), rise));
}

double SnowYear::airAt(double time, double lon, double lat) const {
    return .01 * sample(air, time, lon, lat);
}

SnowYear::Between SnowYear::between(double angle) const {
    int nearest = 0;
    double least = 9; // the way from the nearest date to the angle, below zero = the date comes later
    for (int date = 0; date < kDates; ++date) {
        const double apart = std::remainder(angle - season[date], 2 * k::pi);
        if (std::fabs(apart) < std::fabs(least)) {
            least = apart;
            nearest = date;
        }
    }
    const int beyond = (nearest + (least < 0 ? kDates - 1 : 1)) % kDates;
    const double gap = std::remainder(season[beyond] - season[nearest], 2 * k::pi);
    return {nearest, beyond, gap != 0 ? std::clamp(least / gap, 0., 1.) : 0};
}

void SnowYear::middle(std::vector<float> &out) const {
    out.resize(size_t(kCells) * 4);
    const std::vector<int16_t> *maps[4] = {&line, &frost, &air, &lake};
    const float unit[4] = {1, .01f, .01f, .01f};
    parallelFor(
        kNy,
        [&](int from, int to) {
            int16_t all[kDates];
            for (int j = from; j < to; ++j)
                for (int i = 0; i < kNx; ++i)
                    for (int k = 0; k < 4; ++k) {
                        const size_t cell = size_t(j) * kNx + (i + kNx / 2) % kNx; // see picture()
                        for (int date = 0; date < kDates; ++date)
                            all[date] = (*maps[k])[size_t(date) * kCells + cell];
                        // Puts the number that would be in the middle of the sorted list at its place (the
                        // median).
                        std::nth_element(all, all + kDates / 2, all + kDates);
                        out[(size_t(j) * kNx + i) * 4 + k] = all[kDates / 2] * unit[k];
                    }
        },
        8);
}

WhiteAreas SnowYear::areasAt(double time) const {
    if (areas.empty()) return {};
    const double t = (time - std::floor(time)) * kDates, f = t - std::floor(t);
    const WhiteAreas &a = areas[int(t) % kDates], &b = areas[(int(t) + 1) % kDates];
    auto mix = [&](double p, double q) { return p + (q - p) * f; };
    return {mix(a.snowNorth, b.snowNorth), mix(a.snowSouth, b.snowSouth), mix(a.iceNorth, b.iceNorth),
            mix(a.iceSouth, b.iceSouth)};
}
} // namespace qc
