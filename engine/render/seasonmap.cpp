#include "seasonmap.h"
#include "../core/util.h"
#include <algorithm>
#include <cmath>
#include <mutex>

namespace qc {

// The climate must stand still for this time before a new year starts, s
static constexpr double kSettle = .4;
static constexpr double kPatience = 4; // but the snow never waits longer than this, s
static constexpr double kFade = .8;    // speed of all fades: 1 / .8 = 1.25 seconds
static constexpr double kMost = 1;     // the fastest clock that shows seasons, years in one second

// The measured year is the same for all spaces, thus it is loaded only once. The first thread that asks for
// it reads the file, and the others wait. An empty pointer means that a file is missing.
static std::shared_ptr<const EarthYear> measuredYear() {
    static std::mutex m;
    static bool tried = false;
    static std::shared_ptr<const EarthYear> kept;
    std::lock_guard l(m);
    if (!tried) {
        tried = true;
        auto y = std::make_shared<EarthYear>();
        if (y->load(findPath("data"))) kept = y;
    }
    return kept;
}

// Two tables for the shader, as the layers of one texture. They save the graphics card a lot of work.
//
//   Layer 0   random numbers. A noise joins eight random numbers with a smooth curve. The shader can work
//             them all out, but this needs 150 steps, and the snow uses the noise about twenty times for each
//             pixel. From this table one reading gives four of them already joined, and red and green give
//             the two layers that the noise needs
//   Layer 1   the eddies of the sea. Eddies turn the edge of the ice into hooks and spirals. Each cell of a
//             lattice has one eddy with a random place, size and strength, and two thirds of them turn to the
//             left. The table holds how far they move each place: red and green for weak eddies, blue and
//             alpha for strong ones
//
// Both layers repeat at their borders.
static GLuint snowTables() {
    static GLuint tex = 0; // the picture has one thread and one OpenGL context, thus one texture is enough
    if (tex) return tex;
    constexpr int n = 256, cells = 16; // pixels along each side, and cells with eddies
    std::vector<vec4> v(size_t(n) * n * 2);
    Rng dice{20261231};
    std::vector<float> number(size_t(n) * n);
    for (float &x : number) x = float(dice.uniform());
    for (int y = 0; y < n; ++y)
        // The next layer of the noise stands 37 columns and 17 rows further, see quick()
        for (int x = 0; x < n; ++x)
            v[size_t(y) * n + x] = {number[size_t(y) * n + x],
                                    number[size_t((y + 17) % n) * n + (x + 37) % n], 0, 0};

    struct Eddy {
        dvec2 place;               // in its cell, 0 to 1
        double radius, turn, side; // in cells, in radians for the strength 1, 1 = to the left
    };

    std::vector<Eddy> all(size_t(cells) * cells);
    for (Eddy &e : all) {
        e.place = {dice.range(.15, .85), dice.range(.15, .85)};
        e.radius = dice.range(.28, .58);
        e.turn = dice.range(.5, 1.5);
        e.side = dice.uniform() < .67 ? 1 : -1;
    }
    constexpr double strength[2] = {.3, 2.9}; // the weak and the strong eddies
    parallelFor(n, [&](int from, int to) {
        for (int y = from; y < to; ++y)
            for (int x = 0; x < n; ++x) {
                const dvec2 at = (dvec2(x, y) + .5) * double(cells) / double(n);
                const int cx = int(at.x), cy = int(at.y);
                dvec2 moved[2] = {dvec2(0), dvec2(0)};
                for (int q = -1; q <= 1; ++q)
                    for (int p = -1; p <= 1; ++p) { // an eddy can reach into the cells beside its own
                        const Eddy &e =
                            all[size_t((cy + q + cells) % cells) * cells + (cx + p + cells) % cells];
                        const dvec2 d = dvec2(cx + p, cy + q) + e.place - at;
                        for (int k = 0; k < 2; ++k) { // turns the place round the middle of the eddy
                            const double a = strength[k] * e.turn * e.side *
                                             std::exp(-glm::dot(d, d) / (e.radius * e.radius));
                            moved[k] += d * (1 - std::cos(a)) + dvec2(d.y, -d.x) * std::sin(a);
                        }
                    }
                v[size_t(n) * n + size_t(y) * n + x] = {moved[0].x, moved[0].y, moved[1].x, moved[1].y};
            }
    });
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &tex);
    glTextureStorage3D(tex, 1, GL_RGBA16F, n, n, 2);
    glTextureSubImage3D(tex, 0, 0, 0, 0, n, n, 2, GL_RGBA, GL_FLOAT, v.data());
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_REPEAT);
    return tex;
}

// ---- The thread -------------------------------------------------------------------------------------

SeasonMap::Job::Job(const Climate &c, const AirSetup &air, const StarLight &sun) : climate(c) {
    thread = std::thread([this, air, sun] {
        workAlone(); // it must not take the processor away from the picture
        auto y = std::make_unique<SnowYear>();
        const auto measured = measuredYear();
        const auto sea = earthClimate();
        if (measured && sea) y->make(*measured, *sea, air, sun, &stop);
        year = std::move(y);
        done = true;
    });
}

SeasonMap::Job::~Job() {
    stop = true;
    thread.join();
}

SeasonMap::~SeasonMap() {
    job.reset();
    if (tex) glDeleteTextures(1, &tex);
}

bool SeasonMap::Climate::near_(const Climate &o) const {
    auto same = [](double a, double b, double step) { return std::fabs(a - b) <= step; };
    // The place of the nearest point has no meaning on a circle, thus it counts by the size of the oval.
    const double turn = std::remainder(nearAt - o.nearAt, 6.283185307179586) * std::max(ecc, o.ecc);
    return same(meanT, o.meanT, .3) && same(poleDrop, o.poleDrop, .3) && same(water, o.water, .01) &&
           same(density, o.density, .02 * density) && same(gravity, o.gravity, .02 * gravity) &&
           same(tilt, o.tilt, .009) && same(flux, o.flux, .006 * flux) &&
           same(others, o.others, .006 * flux) && same(year, o.year, .02 * year) && same(ecc, o.ecc, .008) &&
           std::fabs(turn) < .008;
}

// ---- The picture ------------------------------------------------------------------------------------

void SeasonMap::use(std::shared_ptr<const SnowYear> y, const Climate &c) {
    old = std::move(year);
    year = std::move(y);
    climate = c;
    fade = old ? 0 : 1;
    held[0] = held[1] = -1;
    still.clear();
    now.year = year->areas;
}

void SeasonMap::send(int layer, int date, double days) {
    constexpr int nx = SnowYear::kNx, ny = SnowYear::kNy;
    if (!tex) {
        glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &tex);
        glTextureStorage3D(tex, 1, GL_RGBA16F, nx, ny, 3); // the two dates, and SnowYear::places
        glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        // The last layer never changes, thus it goes to the GPU only once. The maps of the model start at
        // zero degrees east, and the pictures of the game start at 180 degrees west.
        std::vector<vec3> still(size_t(nx) * ny);
        for (size_t n = 0; n < still.size(); ++n)
            still[n] = year->places[n / nx * nx + (n % nx + nx / 2) % nx];
        glTextureSubImage3D(tex, 0, 0, 0, 2, nx, ny, 1, GL_RGB, GL_FLOAT, still.data());
    }
    static std::vector<float> cells, before, beside; // only the thread of the picture comes here
    year->picture(date, days, cells);
    if (old && fade < 1) {
        // The dates count from the point of the orbit that is nearest to the star, and the old year can have
        // another orbit. Then its picture comes from the two dates on both sides of this season. The nearest
        // date alone would move the snow by up to five days at the start of the change.
        const SnowYear::Between two = old->between(year->angleOf(date));
        old->picture(two.nearest, days, before);
        if (two.part > 0) {
            old->picture(two.beyond, days, beside);
            for (size_t n = 0; n < before.size(); ++n) before[n] += (beside[n] - before[n]) * float(two.part);
        }
        const float f = float(fade * fade * (3 - 2 * fade));
        for (size_t n = 0; n < cells.size(); ++n) cells[n] = before[n] + (cells[n] - before[n]) * f;
    }
    if (calm > 0) {
        if (still.empty()) year->middle(still);
        for (size_t n = 0; n < cells.size(); ++n) cells[n] += (still[n] - cells[n]) * float(calm);
    }
    glTextureSubImage3D(tex, 0, 0, 0, layer, nx, ny, 1, GL_RGBA, GL_FLOAT, cells.data());
    held[layer] = date;
}

void SeasonMap::tick(double wall) {
    // While another space is on the screen, nobody calls this. Thus the clock then stands still.
    clock += std::clamp(wall - last, 0., .25);
    last = wall;
}

void SeasonMap::apply(PlanetLook &p, const AirSetup &air, const StarLight &sun, double days) {
    const bool first_ = seen < 0; // the first picture of this space
    // Since the last picture with the Earth. It can have been out of the picture for a long time
    const double gone = first_ ? 0 : clock - seen, real = std::clamp(gone, 0., .25);
    seen = clock;
    now.maps = p.snowMaps();
    now.wall = last;
    if (missing) return;

    // 1. The climate. While a handle moves, nothing happens. When it stands still, a new year starts. The
    //    climate can also change all the time: a second star comes nearer and goes away again. Thus the snow
    //    waits for some seconds at most, and then it follows the climate with this delay.
    const Climate c{air.meanT, air.poleDrop, air.water,       air.airDensity, air.gravity, sun.tilt,
                    sun.flux,  sun.others,   sun.yearSeconds, sun.ecc,        sun.nearAt};
    if (!c.near_(wanted)) {
        moved = year || job ? clock : clock - kSettle; // the first year starts at once
        wanted = c;
    }
    agreed = first_ ? clock : agreed + gone - real; // nobody waits while the Earth is out of the picture
    const bool late = clock - agreed >= kPatience;
    if (job && job->done && fade >= 1) { // never in the middle of a change, because the picture would jump
        if (!job->year->ready()) {
            missing = true;
            job.reset();
            return;
        }
        // After a long wait, snow that is a little too old is better than none. But it must not replace snow
        // that is right.
        if (job->climate.near_(wanted) || (late && !(year && climate.near_(wanted)))) {
            use(std::move(job->year), job->climate);
            lastYear = year;
            lastClimate = climate;
        }
        job.reset();
    }
    if (first_ && lastYear && lastClimate.near_(wanted)) {
        use(lastYear, lastClimate);
        strength = on ? 1 : 0;
    }
    const bool fits = year && climate.near_(wanted);
    if (fits) agreed = clock;
    if (!fits && !job && (late || clock - moved >= kSettle)) job = std::make_unique<Job>(wanted, air, sun);
    if (!year) return;

    // 2. The speed of the calendar. `rush` works like a bucket with a hole. Each picture puts in the part of
    //    the year that has gone by since the last picture, and kMost years run out in each second. A clock
    //    that is slower than this leaves the bucket empty. A single jump to another date puts in a quarter at
    //    most, and this is not enough to change the picture. The user can also pull the time slider to and
    //    fro, and then the bucket fills too.
    const double yearDays = sun.yearSeconds / 86400;
    if (!first_)
        rush =
            std::clamp(rush + std::min(std::fabs(days - lastDays) / yearDays, .25) - real * kMost, 0., 1.2);
    lastDays = days;
    const double full = std::clamp((rush - .4) / .5, 0., 1.);
    calm = full * full * (3 - 2 * full);

    // 3. The two dates around the present one. Each date has its own layer: the even ones have the layer 0
    //    and the odd ones the layer 1. Thus only one new picture is necessary when the calendar moves on by
    //    one date. The dates belong to the orbit with which the year was made, and not to the orbit of this
    //    moment. On an orbit that is nearly a circle, a small pull moves the nearest point by weeks, and then
    //    the picture would show the snow of another month.
    StarLight made = sun;
    made.ecc = climate.ecc;
    made.nearAt = climate.nearAt;
    const double time = YearPath(made).timeOf(sun.season), at = time * SnowYear::kDates;
    const int first = int(at) % SnowYear::kDates, second = (first + 1) % SnowYear::kDates;
    const double part = at - std::floor(at);
    if (fade < 1) {
        fade = std::min(fade + real * kFade, 1.);
        held[0] = held[1] = -1; // both pictures change while the climate changes
    }
    // At calm = 1 all dates have the same picture, thus nothing new goes to the GPU.
    if (calm != sent)
        held[0] = held[1] = -1;
    else if (calm >= 1 && held[0] >= 0 && held[1] >= 0)
        held[first & 1] = first, held[second & 1] = second;
    sent = calm;
    const double step = yearDays / SnowYear::kDates; // days from one date to the next
    if (held[first & 1] != first) send(first & 1, first, days - part * step);
    if (held[second & 1] != second) send(second & 1, second, days + (1 - part) * step);
    if (fade >= 1) old.reset();

    // 4. The switch of the menu, and the first moment of the snow, are soft.
    strength += std::clamp((on ? 1. : 0.) - strength, -real * kFade, real * kFade);
    now.ready = true;
    now.time = time;
    now.light = made;
    now.tooFast = calm > .5;
    now.area = year->areasAt(time);
    if (now.tooFast) {
        now.area = {};
        for (const WhiteAreas &a : year->areas) {
            now.area.snowNorth += a.snowNorth / SnowYear::kDates;
            now.area.snowSouth += a.snowSouth / SnowYear::kDates;
            now.area.iceNorth += a.iceNorth / SnowYear::kDates;
            now.area.iceSouth += a.iceSouth / SnowYear::kDates;
        }
    }
    if (strength <= 0) return;
    p.season = tex;
    p.seasonTables = snowTables();
    p.seasonPart = float(strength);
    p.seasonMix = float(part + (.5 - part) * calm);
    p.seasonFirst = float(first & 1);
    // The storms. The shader needs small numbers, thus they start again after 64 rounds. No two winters have
    // the same storms, because a year does not have a whole number of these rounds. Under a fast clock they
    // stand still, because they would only flicker.
    const double rounds = storms.at(days, yearDays);
    if (calm <= 0) {
        // The tongues of the ice edge change slowly, in about one month. Their noise starts again after 256
        // months.
        const double months = days / 30, number = std::floor(rounds);
        ages = {float(number - 64 * std::floor(number / 64)), float(rounds - number),
                float(months - 256 * std::floor(months / 256))};
    }
    p.seasonAges = ages;
}

bool SeasonMap::building() const {
    // No files, or the Earth is not in the picture
    if (missing || seen < 0 || clock - seen > .5) return false;
    return job || !year || !climate.near_(wanted) || fade < 1 || std::fabs(strength - (on ? 1 : 0)) > .001;
}
} // namespace qc
