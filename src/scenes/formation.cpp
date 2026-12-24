// The scene "Planet formation". It has two methods (see core/formation.h), and each method is one class:
// - DiscScene: the average growth, millions of years per minute. It shows swarms of rocks and the gas.
// - RockScene: the exact gravity between single rocks, up to 50 years per second.
#include "draw.h"
#include "planet.h"
#include "../core/formation.h"
#include "../core/orbit.h"
#include <unordered_map>

namespace qc {
namespace {
// ============================================================ Functions for both methods

// The field lines of a magnet in the middle of the star. Each line has the form r = size * sin^2(angle).
void fieldLines(App &app, const View &v, std::initializer_list<double> sizes) {
    const vec4 c(.4f, .6f, 1, .5f);
    for (int q = 0; q < 10; ++q)
        for (double size : sizes) {
            vec3 last;
            for (int i = 0; i <= 40; ++i) {
                const double th = .12 + i * (k::pi - .24) / 40, R = size * sin(th) * sin(th),
                             a = q * k::pi / 5;
                const vec3 x = v.rel({R * sin(th) * cos(a), R * sin(th) * sin(a), R * cos(th)});
                if (i) app.r.line(last, x, c, c, 1.3f);
                last = x;
            }
        }
}

// A circle around the star, with a name.
void circle(App &app, const View &v, double R, vec4 c, const char *text) {
    circleLine(app, v, {0, 0, 0}, R, c, {1, 0, 0}, {0, 1, 0}, 2);
    if (*text) app.label(v, {0, R, 0}, text, ImGui::ColorConvertFloat4ToU32({c.x, c.y, c.z, 1}));
}

// The light of the star decides where water is ice and where it is liquid.
void lightZones(App &app, const View &v, double light, double snow) {
    circle(app, v, snow, {.4f, .7f, 1, .8f}, "snow line: ice is solid outside");
    circle(app, v, .95 * std::sqrt(light), {.3f, 1, .4f, .8f}, "habitable zone");
    circle(app, v, 1.67 * std::sqrt(light), {.3f, 1, .4f, .8f}, "");
}

// Gives a planet to the Forge: mass, distance from the star, and the elements that rock, ice and gas contain.
void examine(App &app, double massKg, double au, double ice, double gas) {
    const double rock = 1 - ice - gas;
    CustomBody b;
    b.massKg = massKg;
    b.au = au;
    b.name = "New planet";
    b.mix = {{"Fe", .32 * rock}, {"O", .30 * rock + .888 * ice}, {"Si", .17 * rock},
             {"Mg", .15 * rock}, {"H", .112 * ice + .74 * gas},  {"He", .25 * gas}};
    app.toForge = b;
    app.go(SceneForge);
}

// Two buttons to select the method. The main loop keeps both scenes and shows the selected one.
void methodButtons(App &app) {
    ui::title(app, "Method");
    for (bool single : {false, true}) {
        if (ImGui::RadioButton(single ? "Single rocks: 50 years per second"
                                      : "Average growth: millions of years",
                               app.singleRocks == single) &&
            app.singleRocks != single) {
            app.singleRocks = single;
            app.go(SceneFormation);
        }
    }
}

// ============================================================ Method 1: millions of years

using Planet = PlanetaryDisc::Planet;
using Fate = PlanetaryDisc::Fate;

// The age as a text: "250 000 years", "3.41 million years", "4.57 billion years"
std::string ageText(double t) {
    char b[48];
    if (t < 1e4)
        snprintf(b, 48, "%.0f years", t);
    else if (t < 999500)
        snprintf(b, 48, "%.0f 000 years", t / 1000);
    else if (t < 999.5e6)
        snprintf(b, 48, "%.*f million years", t < 9.995e6 ? 2 : t < 99.95e6 ? 1 : 0, t / 1e6);
    else
        snprintf(b, 48, "%.2f billion years", t / 1e9);
    return b;
}

// The mass as a text. Each unit has numbers that are easy to read.
std::string massText(double earths) {
    char b[48];
    if (earths >= 100)
        snprintf(b, 48, "%.2f Jupiter masses", earths / 317.8);
    else if (earths >= .1)
        snprintf(b, 48, "%.*f Earth masses", earths < 10 ? 2 : 1, earths);
    else
        snprintf(b, 48, "%.2f Moon masses", earths / .0123);
    return b;
}

// A name for the kind of the planet, from its composition and its mass
const char *kindOf(const Planet &p) {
    const double m = p.mass(), jupiters = m * k::Mearth / k::Mjup;
    // The limits are the same as in the Sandbox: from 13 Jupiters, heavy hydrogen fuses. From 78.6 Jupiters,
    // normal hydrogen fuses, and the body is a star. Only extremely heavy discs make such bodies.
    if (p.gas > .5 * m)
        return jupiters > 78.6 ? "Red dwarf star" : jupiters > 13 ? "Brown dwarf" : "Gas giant";
    if (p.gas > .05 * m) return m > 8 ? "Ice giant" : "Mini-Neptune"; // a core with thick air of hydrogen
    if (m < .03) return "Small planet";
    return p.ice > .15 * m ? "Ice planet" : "Rocky planet";
}

class DiscScene : public Scene {
    // A planet in the picture. Its orbit comes from the calculation, but it moves much slower along this
    // orbit.
    struct Shown {
        Elements orbit{}; // the orbit in the last frame. M is the place on the orbit
        dvec3 shift{0}; // after a sudden change of the orbit, the planet needs half a second to arrive there
        dvec3 r{0}, v{0}; // place (au) and speed
        double since = 0; // it appeared at this time of the program, s
        float size = 0;   // radius in the picture, au
        bool here = true;
    };

    // The light of a collision
    struct Flash {
        dvec3 r, way;       // place (au). For a planet that leaves the system: also its direction
        double start, size; // time of the program (s), radius of the small planet in the picture (au)
        uint32_t id;        // the light moves together with this planet
        bool thrown;        // no collision: the small planet leaves the system
    };

public:
    PlanetaryDisc sim;

    explicit DiscScene(App &a) : Scene(a) {
        sky.load();
        glCreateBuffers(1, &ringTable);
        glNamedBufferData(ringTable, sizeof(vec4) * 2 * PlanetaryDisc::ringCount, nullptr, GL_STREAM_DRAW);
        glCreateTextures(GL_TEXTURE_2D, 1, &profile);
        glTextureStorage2D(profile, 1, GL_RGBA32F, PlanetaryDisc::ringCount, 2);
        for (GLenum f : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER})
            glTextureParameteri(profile, f, GL_LINEAR);
        for (GLenum w : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T})
            glTextureParameteri(profile, w, GL_CLAMP_TO_EDGE);
        makeClouds();
    }

    ~DiscScene() override {
        glDeleteBuffers(1, &ringTable);
        glDeleteTextures(1, &profile);
        glDeleteTextures(1, &cloudMap);
    }

    const char *name() const override { return "Planet formation"; }

    const char *scale() const override { return "10\u00b9\u00b2 m"; }

    const char *info() const override {
        return "A disc of rocks, ice and gas orbits a young star. In millions of years, it becomes a "
               "planetary system. Each group of pixels is a swarm of rocks.";
    }

    // ---- Time

    // Makes a new disc.
    void start() override {
        sim.reset(seed);
        rec.limit = 4000; // the saved states never fill this list, see save()
        rec.clear(0);
        rec.add(0, sim.s);
        clock = turn = 0;
        target = -1;
        star = starWant();
        forget();
        wake();
        makeSwarms();
        if (!ready) {
            cam.minDist = .25;
            cam.maxDist = 220;
            cam.setDist(15);
            cam.pitch = .5;
            rate = lastRate = slowest;
        }
        if (look) cam.wantDist = wide; // the camera was near a planet of the old disc
        look = 0;
        cam.target = {0, 0, 0};
    }

    // At the end of the history, update() stops the clock. When the player goes back in time or starts a new
    // disc, the clock must run again. After the button "Pause", it does not.
    void wake() {
        if (ended) playing = true;
        ended = false;
    }

    double now() const override { return clock; }

    // The star stops to burn hydrogen after this time. Then the planets near it do not survive.
    double tMax() const override { return std::min(1e10, starLifetimeMyr(sim.starMass) * 1e6); }

    // The first million years are as interesting as the next hundred. Thus the time slider is logarithmic.
    double timeCurve() const override { return 2e5; }

    double rateMin() const override { return 100; }

    double rateMax() const override { return 1e8; }

    std::string timeText(double t) const override { return ageText(t); }

    std::string rateText() const override {
        return ageText(rate * 60) + " per minute" + (slow ? " (limit of the CPU)" : "");
    }

    bool busy() const override { return target >= 0; }

    float nearPlane() const override { return float(cam.dist * .004); }

    // The time slider. Backward: load a saved state. Forward: update() calculates all steps up to this time.
    void seek(double t) override {
        t = std::clamp(t, 0., tMax());
        double at;
        if (t < sim.s.time)
            if (auto *s = rec.rewind(t, at)) sim.s = *s;
        target = t;
        clock = sim.s.time;
        forget();
        wake();
    }

    void update(double dt) override {
        const auto start = std::chrono::steady_clock::now();
        auto spent = [&] {
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                .count();
        };
        if (rate != lastRate) follow = false; // the player moved the slider
        if (follow) rate = std::clamp(clock / 24, slowest, rateMax());
        lastRate = rate;
        slow = false;
        const bool jump = target >= 0;
        double want = jump ? target : playing ? std::min(clock + rate * dt, tMax()) : clock;
        while (sim.s.time + sim.s.next <= want) {
            sim.step();
            save();
            if (spent() > (jump ? 45 : 12)) { // keep the picture smooth
                want = sim.s.time;
                slow = !jump;
                break;
            }
        }
        clock = want;
        if (jump && clock >= target) {
            target = -1;
            forget();
        }
        if (clock >= tMax() && playing) {
            playing = false;
            ended = true;
        }
        const double go = playing ? dt * pace : 0;
        turn += go;
        // First news(): before move(), the planets that disappeared still have a place in the picture.
        news();
        move(go, dt);
        watch(dt);
    }

    // Saves the state for the time slider. The distance between two saved states grows with the age.
    void save() {
        if (sim.s.time >= rec.last() * 1.03 + 3000) rec.add(sim.s.time, sim.s);
    }

    // After a jump in time, the planets must not fly to their new places.
    void forget() {
        shown.clear();
        flashes.clear();
        seen = sim.s.time;
    }

    // ---- Motion in the picture

    // Angular speed in the picture, radians per s. It obeys the third law of Kepler, but it is much too slow:
    // at one million years per minute, the real Earth goes around the Sun 17 000 times in each second.
    double spin(double a) const { return 2 * k::pi / 12 * std::sqrt(sim.starMass / (a * a * a)); }

    // Radius in the picture. A real planet would be much smaller than one pixel. Near the star there is not
    // much space, thus the planet must be smaller there. Otherwise it touches the star.
    double sizeOf(const Planet &p) const {
        const double space = p.a * (1 - p.e) - star;
        return std::min(.032 * show * std::pow(PlanetaryDisc::radius(p), .68) * std::pow(p.a, .3),
                        .35 * std::max(space, .02 * p.a));
    }

    // Moves all planets along their orbits. `go` = time of the motion, dt = real time, both in s.
    void move(double go, double dt) {
        const double mu = 4 * k::pi * k::pi * sim.starMass;
        star += (starWant() - star) * (1 - std::exp(-dt * 3));
        for (auto &[id, q] : shown) q.here = false;
        for (auto &p : sim.s.planets) {
            auto [it, fresh] = shown.try_emplace(p.id);
            Shown &q = it->second;
            Elements now{p.a, p.e, p.i, p.node, p.peri, p.phase};
            dvec3 before, place;
            if (fresh)
                q.since = app.wall;
            else {
                now.M = q.orbit.M += go * spin(q.orbit.a);
                stateFromElements(mu, q.orbit, before, q.v);
            }
            stateFromElements(mu, now, place, q.v);
            q.shift = fresh ? dvec3(0) : (q.shift + before - place) * std::exp(-dt / .3);
            q.orbit = now;
            q.r = place + q.shift;
            q.size = float(sizeOf(p) * std::clamp((app.wall - q.since) / .5 + .3, 0., 1.));
            q.here = true;
        }
        std::erase_if(shown, [](const auto &x) { return !x.second.here; });
    }

    // Starts a flash for each new collision.
    void news() {
        for (auto &e : sim.s.events) {
            if (e.time < seen) continue; // an event has the time at which its step starts
            const bool away = e.fate == Fate::Thrown;
            auto it = shown.find(away ? e.other : e.id);
            if (it == shown.end()) continue; // the planet appeared and disappeared between two pictures
            const Shown &q = it->second;
            flashes.push_back({q.r, glm::normalize(glm::normalize(q.v) * .8 + glm::normalize(q.r) * .5),
                               app.wall, .048 * show * std::pow(e.small, .24) * std::pow(e.a, .3), e.id,
                               away});
        }
        seen = sim.s.time;
        std::erase_if(flashes, [&](const Flash &f) { return app.wall - f.start > 2.5; });
        if (flashes.size() > 12) flashes.erase(flashes.begin(), flashes.end() - 12);
    }

    // ---- Selection

    const Planet *planet(uint32_t id) const {
        for (auto &p : sim.s.planets)
            if (p.id == id) return &p;
        return nullptr;
    }

    // Selects a planet (0 = the star). The camera flies with the planet along its orbit.
    void select(uint32_t id) {
        if (id == look) return;
        auto it = shown.find(id);
        if (!look) wide = cam.wantDist;
        look = it == shown.end() ? 0 : id;
        cam.wantDist = look ? 20 * sizeOf(*planet(id)) : wide;
        aim = 1.4;
    }

    // The planet that has eaten the planet `id`. The result is 0 if the planet has left the system.
    uint32_t eaterOf(uint32_t id) const {
        while (id && !planet(id)) // maybe a third planet has eaten the second one, too
            id = id <= sim.s.eater.size() ? sim.s.eater[id - 1] : 0;
        return id;
    }

    // Moves the target of the camera to the selected planet. The camera turns together with the orbit, thus
    // the star stays on the same side of the picture.
    void watch(double dt) {
        if (look && !shown.count(look)) { // a larger planet ate it: follow this one
            look = eaterOf(look);
            if (!look) cam.wantDist = wide;
        }
        dvec3 place(0);
        cam.minDist = .25;
        if (look) {
            const Shown &q = shown.at(look);
            place = q.r;
            const double angle = std::atan2(q.r.y, q.r.x), d = angle - lastAngle;
            if (followed == look) { // the camera makes the same motion as the planet
                cam.yaw += d - 2 * k::pi * std::round(d / (2 * k::pi));
                cam.target += place - lastPlace;
            }
            lastAngle = angle;
            lastPlace = place;
            cam.minDist = 2.4 * q.size;
        }
        // Turn the camera for a good view: half of the planet has light, and the sky is visible.
        if (aim > 0) {
            const double part = 1 - std::exp(-dt * 4), d = lastAngle + 2.1 - cam.yaw;
            if (look) cam.yaw += (d - 2 * k::pi * std::round(d / (2 * k::pi))) * part;
            cam.pitch += ((look ? .2 : .5) - cam.pitch) * part;
            aim -= dt;
        }
        followed = look;
        cam.target += (place - cam.target) * (1 - std::exp(-dt * 7)); // the rest of the way to a new target
    }

    void click(const View &v, vec2 m) override {
        double best = 18;
        uint32_t found = 0;
        for (auto &[id, q] : shown) {
            vec2 s;
            if (!v.project(q.r, s)) continue;
            // Small planets are difficult to hit, thus a large planet near the mouse wins.
            const double d =
                glm::distance(s, m) - std::min(v.pixels(q.size, glm::distance(q.r, v.eye)), 300.f);
            if (d < best) best = d, found = id;
        }
        if (found) select(found);
    }

    bool cancel() override {
        if (!look) return false;
        select(0);
        return true;
    }

    const char *keyHelp() const override {
        return "Click a planet: the camera follows it\nEsc: back to the star";
    }

    // ---- Data for the graphics card

    // Puts the swarms into the rings. The inner rings are small. Thus the number of swarms grows only with
    // the root of the distance, otherwise the place where the Earth grows would be almost empty.
    void makeSwarms() {
        std::vector<vec4> list;
        Rng g{uint64_t(seed) * 77 + 5};
        double sum = 0, due = 0;
        std::vector<double> part(PlanetaryDisc::ringCount);
        for (int j = 0; j < PlanetaryDisc::ringCount; ++j) {
            const double a = sim.place(j);
            sum += part[j] = std::sqrt(a) * (1 + .35 * std::tanh((a - sim.snowLine()) / .3));
        }
        for (int j = 0; j < PlanetaryDisc::ringCount; ++j)
            for (due += swarms * part[j] / sum; due >= 1; --due)
                list.push_back({j, g.uniform() * 2 * k::pi, g.uniform() - .5, g.uniform()});
        swarmMesh.upload(list.data(), list.size(), false);
        // At the start, the shader draws half of the rocks of each swarm.
        double all = 0;
        for (double m : sim.s.mass) all += m;
        rocksPerPoint = all * k::Mearth / sim.rockMass() / (list.size() * perSwarm * .5);
    }

    // A map with random clouds for the gas. Its opposite edges fit together. Each layer has clouds with half
    // the size of the layer before it.
    void makeClouds() {
        const int W = 512, H = 256;
        std::vector<unsigned char> map(W * H);
        parallelFor(
            H,
            [&](int from, int to) {
                for (int y = from; y < to; ++y)
                    for (int x = 0; x < W; ++x) {
                        double sum = 0, size = .5;
                        for (int n = 0, nx = 5, ny = 9; n < 6; ++n, nx *= 2, ny *= 2, size /= 2) {
                            const double u = double(x) / W * nx, w = double(y) / H * ny;
                            const int i = int(u), j = int(w);
                            const double p = u - i, q = w - j, s = p * p * (3 - 2 * p),
                                         t = q * q * (3 - 2 * q);
                            auto at = [&](int a, int b) {
                                return double(hash64(uint64_t((i + a) % nx + 4096 * ((j + b) % ny)) +
                                                     1000003 * n) >>
                                              11) *
                                       0x1.0p-53;
                            };
                            sum += size * glm::mix(glm::mix(at(0, 0), at(1, 0), s),
                                                   glm::mix(at(0, 1), at(1, 1), s), t);
                        }
                        map[y * W + x] = (unsigned char)(255 * std::clamp((sum - .2) / .6, 0., 1.));
                    }
            },
            16);
        glCreateTextures(GL_TEXTURE_2D, 1, &cloudMap);
        glTextureStorage2D(cloudMap, 9, GL_R8, W, H);
        glTextureSubImage2D(cloudMap, 0, 0, 0, W, H, GL_RED, GL_UNSIGNED_BYTE, map.data());
        glGenerateTextureMipmap(cloudMap);
        glTextureParameteri(cloudMap, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTextureParameteri(cloudMap, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }

    double light() const { return starLuminosity(sim.starMass); } // Sun = 1

    // Sends the present state of all rings to the graphics card: the rocks for the swarms and the gas.
    void sendRings() {
        const int N = PlanetaryDisc::ringCount;

        struct Row {
            vec4 place, orbit; // must agree with swarm.vert
        };

        std::vector<Row> rows(N);
        std::vector<vec4> air(N * 2);    // two lines of the texture, see gasdisc.frag
        std::vector<double> open(N, 1.); // gas that the gaps of the planets leave over
        for (auto &p : sim.s.planets) {
            if (p.mass() < 3) continue;
            const double deep = sim.gapDepth(p), wide = sim.gapWidth(p) * p.a;
            for (int j = 0; j < N; ++j) {
                const double x = 2 * (sim.place(j) - p.a) / wide;
                if (std::abs(x) < 3) open[j] *= 1 - (1 - deep) * std::exp(-.69 * x * x * x * x);
            }
        }
        const double all = std::log(sim.outer / sim.inner);
        double shadow = 0;
        gasShown = gasInside = 0;
        for (int j = 0; j < N; ++j) {
            const double a = sim.place(j), h = sim.thickness(a), wide = a * all / N,
                         T = 278.6 * std::pow(light(), .25) / std::sqrt(a),
                         full = 1700 * sim.gas * std::pow(a, -sim.slope),
                         edge = std::clamp((sim.outer - a) / (.25 * sim.outer), 0., 1.),
                         gas = std::pow(sim.gasNow(a) / full, .6) * std::pow(sim.gas, .35) * open[j] * edge *
                               edge * (3 - 2 * edge),
                         seen_ = .9 * fog * gas * std::pow(a, -.2) * std::min(1., a / 1.8);
            shadow += .25 * seen_ / (2.5066 * h * a) * wide;
            air[j] = vec4(seen_, h * a, shadow, T);
            gasShown = std::max(gasShown, seen_);
            if (a < 3) gasInside = std::max(gasInside, seen_);
            const double m = sim.s.mass[j], ice = m > 0 ? sim.s.water[j] / m : 0;
            // When the planets disturb the rocks, the layer becomes thick and transparent.
            const double layer = .34 * std::min(fog, 1.5) * std::min(2., sim.left(j)) * std::min(1., a / .6) /
                                 (1 + sim.s.i2[j] / 4e-4) * (.4 + .6 * edge);
            air[N + j] = vec4(layer, ice, T, 0);
            gasShown = std::max(gasShown, layer);
            rows[j] = {vec4(a, std::fmod(turn * spin(a), 2 * k::pi), sim.left(j), ice),
                       vec4(std::sqrt(sim.s.e2[j]), std::sqrt(sim.s.i2[j]), T, wide)};
        }
        glNamedBufferSubData(ringTable, 0, sizeof(Row) * N, rows.data());
        glTextureSubImage2D(profile, 0, 0, 0, N, 2, GL_RGBA, GL_FLOAT, air.data());
    }

    // ---- Picture

    // The young star is larger and cooler than a grown one. It shrinks in some ten million years.
    double starHeat() const {
        const double young = std::clamp(1 - std::log10(std::max(clock, 1e5) / 1e6) / 1.6, 0., 1.);
        return starTemperature(sim.starMass) * (1 - .2 * young * sim.starMass / (sim.starMass + .5) * 1.5);
    }

    // The radius of the star in the picture, au. It is much larger than a real star. But a planet can come
    // very near to the star, and then the star must be smaller, otherwise it hides this planet.
    double starWant() const {
        double size = .085 * std::pow(sim.starMass, .8);
        for (auto &p : sim.s.planets)
            if (p.mass() > .05) size = std::min(size, .6 * p.a * (1 - p.e));
        return size;
    }

    // The camera adapts to the colour of the light, as an eye does.
    vec3 sunColour() const {
        const vec3 c = glm::mix(vec3(1), blackbodyColour(starHeat()) / blackbodyColour(5772), .55f);
        return c / glm::dot(c, vec3(.2126f, .7152f, .0722f));
    }

    // Temperature of a surface that glows. A planet is hot when many rocks fall on it, and after a large
    // impact.
    double heatOf(const Planet &p) const {
        // A gas giant shrinks and becomes cool. This is only a rough law for the picture.
        if (p.gas > .3 * p.mass())
            return 940 * std::pow(std::max(clock, 2e5) / 1e6, -.26) * std::pow(p.mass() / 318, .55);
        const double R = PlanetaryDisc::radius(p) * k::Rearth,
                     fall = k::G * p.mass() * k::Mearth * p.feeding * k::Mearth / k::year /
                            (4 * k::pi * R * R * R * k::sigmaSB),
                     cools = 1.2e6 * std::cbrt(p.mass()), // years until the molten surface is solid
            lava = 2150 * std::exp(-std::max(0., clock - p.hit) / cools);
        return std::max(std::pow(fall, .25), lava);
    }

    // All numbers for the planet shader
    PlanetLook appearance(const View &v, const Planet &p, const Shown &q) const {
        PlanetLook l;
        l.centre = vec3((q.r - v.eye) / double(q.size));
        l.unit = q.size;
        const uint64_t h = hash64(p.id * 7919ull + 13);
        const double tilt = double(h % 60) / 57.3, way = double(h / 64 % 628) / 100, a = turn * .55 + way;
        // The planet turns around its axis (z), and the axis is not vertical to the orbit.
        const dvec3 z(sin(tilt) * cos(way), sin(tilt) * sin(way), cos(tilt)),
            x = glm::normalize(glm::cross(dvec3(0, 1, 0), z)), y = glm::cross(z, x);
        l.rot = mat3(vec3(x * cos(a) + y * sin(a)), vec3(y * cos(a) - x * sin(a)), vec3(z));
        l.sun = vec3(glm::normalize(-q.r));
        l.sunAngle = .012f;
        l.sunColour = sunColour();
        const double m = p.mass(), R = PlanetaryDisc::radius(p) * k::Rearth;
        inventedLook(l, {m * k::Mearth, std::sqrt(2 * k::G * m * k::Mearth / R) / 1000,
                         Layers{.325 * p.rock / m, .675 * p.rock / m, p.ice / m, p.gas / m},
                         groundTemperature(light() / (p.a * p.a)), heatOf(p), float(h % 9700) / 100});
        return l;
    }

    void draw(const View &v) override {
        auto &r = app.r;
        sendRings();

        // From far to near, because the air of the planets is transparent
        struct Item {
            const Planet *p;
            const Shown *q;
            double away;
            float pixels;
        };

        std::vector<Item> list;
        eye.begin();
        for (auto &p : sim.s.planets) {
            const Shown &q = shown.at(p.id);
            const double d = glm::distance(q.r, v.eye);
            list.push_back({&p, &q, d, v.pixels(q.size, d)});
            const double day = .5 + .5 * glm::dot(glm::normalize(-q.r), (v.eye - q.r) / d);
            eye.body(v, q.r, q.size, day, .3);
        }
        eye.sun(v, {0, 0, 0}, star);
        eye.end(app.wall);
        std::sort(list.begin(), list.end(), [](const Item &a, const Item &b) { return a.away > b.away; });

        // The gas is bright near the star. When the camera is there too, the gas fills the picture, and the
        // eye adapts to its light. A flat view goes through more gas.
        const double away = std::max(glm::length(v.eye), 1e-3), flat = std::max(std::abs(v.eye.z) / away, .1),
                     glare = (1 - std::exp(-gasInside / flat)) * (1 - glm::smoothstep(2., 8., away));
        r.ao = 0;
        r.exposure = float(1.1 * eye.exposure * (1 - .45 * glare));
        r.bloom = float(glm::mix(.07, .015, eye.dark));
        r.vignette = .22f;
        r.contrast = float(glm::mix(1.08, 1.2, eye.dark));
        sky.draw(r, eye);
        drawStar(app, sunS, v, {0, 0, 0}, star, starHeat(), 1.5f, mat3(1), 0);
        for (auto &i : list) {
            const bool disc = i.pixels > 3; // a smaller disc would look like a square
            if (disc) painter.draw(r, appearance(v, *i.p, *i.q));
            if (i.pixels < 5) { // some light around a small planet makes it easier to see
                const float px = std::max(3.f, 2.4f * i.pixels + 1.5f);
                const float bright = disc ? .35f : float(.7 + .6 * std::min(1., i.p->mass() / .05));
                r.points.push_back({v.rel(i.q->r), px * 1.6f, vec4(colour(*i.p) * 1.1f, bright)});
            }
        }
        rocks(v);
        gas(v);
        drawFlashes(v);
        lines(v);
        r.flush();
    }

    void rocks(const View &v) {
        swarmS.use();
        swarmS.set("uStar", v.rel({0, 0, 0}));
        swarmS.set("uSunColour", sunColour());
        swarmS.set("uSize", float(.0026 * grain));
        swarmS.set("uWarm", int(app.ov.radiation));
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, ringTable);
        app.r.blend(1);
        swarmMesh.draw(GL_POINTS, perSwarm);
        app.r.blend(0);
    }

    void gas(const View &v) {
        if (gasShown < .003) return;
        // The heaviest planets make spiral waves in the gas.
        std::vector<const Planet *> heavy;
        for (auto &p : sim.s.planets)
            if (p.mass() > 2) heavy.push_back(&p);
        std::sort(heavy.begin(), heavy.end(), [](auto *a, auto *b) { return a->mass() > b->mass(); });
        vec4 wake[6];
        const int n = int(std::min<size_t>(6, heavy.size()));
        for (int i = 0; i < n; ++i) {
            const dvec3 r = shown.at(heavy[i]->id).r;
            const double h = sim.thickness(heavy[i]->a),
                         q = heavy[i]->mass() * k::Mearth / k::Msun / sim.starMass;
            // From the mass h^3 (relative to the star), the wave becomes a shock.
            wake[i] = vec4(std::hypot(r.x, r.y), std::atan2(r.y, r.x),
                           std::min(1.6, .9 * std::pow(q / (h * h * h), .6)), h);
        }
        const double life = 9;
        auto &g = app.r;
        g.copyPicture(); // the shader needs the depth of the picture
        glDisable(GL_DEPTH_TEST);
        glDepthMask(0);
        g.blend(1);
        gasS.use();
        gasS.set("uEye", vec3(v.eye));
        gasS.set("uSunColour", sunColour());
        gasS.set("uEdge", vec2(sim.inner, sim.outer));
        gasS.set("uWakes", n);
        if (n) gasS.set("uWake", wake, n);
        gasS.set("uFlow", vec4(std::fmod(turn, life), std::fmod(turn + life / 2, life),
                               float(hash64(uint64_t(turn / life)) % 97) / 97,
                               float(hash64(uint64_t(turn / life + .5) + 5000) % 89) / 89));
        gasS.set("uTurn", float(spin(1)));
        gasS.set("uLife", float(life));
        gasS.set("uThin", float(glm::mix(.4, 1., glm::smoothstep(1.5, 9., glm::length(v.eye)))));
        gasS.set("uWarm", int(app.ov.radiation));
        const GLuint tex[3] = {profile, cloudMap, g.copyDepth};
        glBindTextures(0, 3, tex);
        g.fullscreen();
        g.blend(0);
        glDepthMask(1);
        glEnable(GL_DEPTH_TEST);
    }

    // The light of the last collisions, and planets that leave the system
    void drawFlashes(const View &v) {
        auto &r = app.r;
        for (auto &f : flashes) {
            const double t = app.wall - f.start;
            Rng g{f.id * 31ull +
                  uint64_t(f.start * 60)}; // the pieces have the same directions in each picture
            if (f.thrown) {
                const dvec3 p = f.r + f.way * t * 14.;
                const float fade = float(std::max(0., 1 - t / 2.5));
                r.line(v.rel(f.r), v.rel(p), {.6f, .75f, 1, 0}, {.6f, .75f, 1, .7f * fade}, 1.6f);
                r.points.push_back({v.rel(p), 9, vec4(.7f, .85f, 1, 1.6f * fade)});
                app.label(v, p, "thrown out of the system", IM_COL32(170, 200, 255, int(230 * fade)));
                continue;
            }
            const double x = t / 1.2;
            if (x > 1) continue;
            if (auto it = shown.find(f.id); it != shown.end()) f.r = it->second.r;
            const float fade = float((1 - x) * (1 - x)), d = float(glm::distance(f.r, v.eye)),
                        px = std::clamp(v.pixels(f.size * 3, d), 12.f, 500.f);
            r.points.push_back(
                {v.rel(f.r), px * float(.6 + .8 * x),
                 vec4(glm::mix(vec3(1, .95f, .85f), vec3(1, .45f, .15f), float(x)) * 2.2f, fade)});
            for (int k_ = 0; k_ < 30; ++k_) { // pieces fly away, most of them in the plane of the disc
                dvec3 s = g.direction() * (.3 + .7 * g.uniform());
                s.z *= .4;
                const dvec3 p = f.r + s * f.size * (1 + 7 * (1 - std::exp(-2.4 * x)));
                r.points.push_back(
                    {v.rel(p), std::clamp(px * .08f, 2.5f, 14.f), vec4(vec3(1, .62f, .3f), 1.5f * fade)});
            }
        }
    }

    // Orbits, names and the overlays
    void lines(const View &v) {
        // Only the heaviest planets get a line and a name, otherwise they hide the disc.
        std::vector<const Planet *> heavy;
        for (auto &p : sim.s.planets) heavy.push_back(&p);
        std::sort(heavy.begin(), heavy.end(), [](auto *a, auto *b) { return a->mass() > b->mass(); });
        const double mu = 4 * k::pi * k::pi * sim.starMass;
        for (size_t i = 0; i < std::min<size_t>(14, heavy.size()); ++i) {
            const Planet &p = *heavy[i];
            const Shown &q = shown.at(p.id);
            if (app.ov.paths) {
                dvec3 place, speed;
                stateFromElements(mu, q.orbit, place, speed);
                orbitLine(app, v, {0, 0, 0}, mu, place, speed,
                          vec4(colour(p),
                               p.id == look ? .95f
                                            : .14f + .4f * float(std::pow(p.mass() / heavy[0]->mass(), .25))),
                          1.4f);
            }
            if (i < 9 && p.mass() > .01) // the text starts at the edge of the planet
                app.label(v, q.r + dvec3(v.right) * double(q.size), massText(p.mass()),
                          IM_COL32(205, 218, 236, 235));
        }
        if (app.ov.radiation) lightZones(app, v, light(), sim.snowLine());
        if (app.ov.magnetic) fieldLines(app, v, {.3, .55, .9});
        if (app.ov.gravity) {
            // The star is so heavy that nobody could see the planets. They get 60 times their real weight
            // here.
            const double half = std::clamp(cam.dist * .75, 2., sim.outer * 1.1);
            std::vector<Weight> w{{{0, 0, 0}, 1, .3}};
            for (auto *p : heavy)
                if (p->mass() > .02)
                    w.push_back(
                        {shown.at(p->id).r, 60 * p->mass() * k::Mearth / k::Msun / sim.starMass, .05});
            gravityNet(app, v, {0, 0, -.02 * half}, half, w);
            for (size_t i = 0; i < std::min<size_t>(8, heavy.size()); ++i) { // the zone that the planet rules
                const double h = 3.5 * sim.hill(heavy[i]->mass()) * heavy[i]->a;
                for (double s : {-h, h}) circleLine(app, v, {0, 0, 0}, heavy[i]->a + s, {.3f, .75f, 1, .28f});
            }
        }
    }

    // ---- Menu

    // Starts one of the prepared discs.
    void choose(int i) override {
        struct Start {
            double star, solids, gas, slope, outer, lifetime, rock, migration;
            int seed;
        };

        static const Start starts[] = {{1, 1.5, 1, 1, 35, 4, 2, 0, 605},      // like our Sun
                                       {1, 3.5, .8, 1, 40, 3, 2, 0, 7},       // heavy disc
                                       {1, .5, .5, 1, 30, 3, 2, 0, 3},        // light disc
                                       {.3, .25, .2, 1.5, 10, 5, 2, .02, 11}, // red dwarf star
                                       {1, 2, 1.5, 1, 35, 4, 2, .1, 11}};     // the planets move to the star
        const Start &q = starts[std::clamp(i, 0, 4)];
        sim.starMass = q.star;
        sim.solids = q.solids;
        sim.gas = q.gas;
        sim.slope = q.slope;
        sim.outer = q.outer;
        sim.lifetime = q.lifetime;
        sim.rockSize = q.rock;
        sim.migration = q.migration;
        seed = q.seed;
        start();
        cam.wantDist = wide = q.outer < 15 ? 7 : 15;
        playing = follow = true;
    }

    // What happens in the disc now
    struct Phase {
        const char *name, *text;
    };

    static constexpr Phase phases[] = {
        {"Rocks become planets", "The largest rock of each zone pulls in the small ones and grows fastest. "
                                 "In some 100 000 years, it becomes a small planet."},
        {"Cores collect gas", "Outside of the snow line there is also ice, thus the bodies become heavier "
                              "there. From about 10 Earth masses, a core pulls in more and more gas."},
        {"Gas giants grow", "The air of a heavy core falls in, and new gas follows faster and faster. "
                            "The giant makes a gap in the disc and spiral waves in the gas."},
        {"The gas disappears", "The light of the star blows the gas away, first near the star. "
                               "After this, no gas giant can grow."},
        {"Giant impacts", "Without gas, the orbits become more and more elliptic until they cross. Then the "
                          "planets hit each other. The Moon of the Earth probably comes from such a hit."},
        {"Stable system", "The distances between the planets are large now. The orbits can stay as they are "
                          "for a very long time."}};

    // The shortest time until the orbits of two neighbours cross, in years. Small bodies do not count.
    double stableTime() const {
        double best = 1e20;
        const Planet *last = nullptr;
        for (auto &p : sim.s.planets) {
            if (p.mass() < .05) continue;
            if (last) {
                const bool cross = last->a * (1 + last->e) > p.a * (1 - p.e);
                best = std::min(best, cross ? 0 : sim.crossingTime(*last, p));
            }
            last = &p;
        }
        return best;
    }

    // Finds the present phase from the planets, the gas and the orbits.
    const Phase &phase() const {
        double heaviest = 0;
        bool giant = false; // there is a gas giant that still has gas around it
        for (auto &p : sim.s.planets) {
            heaviest = std::max(heaviest, p.mass());
            giant |= p.gas > .5 * p.mass() && sim.gasNow(p.a) > 1;
        }
        const double end = 1e6 * sim.lifetime;
        if (clock > 1.15 * end) return phases[stableTime() < 5e8 ? 4 : 5];
        if (giant) return phases[2];
        if (clock > .97 * end) return phases[3];
        return phases[heaviest > 2 ? 1 : 0];
    }

    // Three groups with three colours: rock, ice and gas giants. A test for colour blindness selected the
    // colours.
    static int group(const Planet &p) { return p.gas > .5 * p.mass() ? 2 : p.ice > .15 * p.mass() ? 1 : 0; }

    static ImU32 ink(int group) {
        static const ImU32 c[] = {IM_COL32(0xc9, 0x85, 0x00, 255), IM_COL32(0x39, 0x87, 0xe5, 255),
                                  IM_COL32(0xd5, 0x51, 0x81, 255)};
        return c[group];
    }

    // The same colours for the orbits. The picture uses linear light, thus the numbers are different.
    static vec3 colour(const Planet &p) {
        const ImVec4 c = ImGui::ColorConvertU32ToFloat4(ink(group(p)));
        return glm::pow(vec3(c.x, c.y, c.z), vec3(2.2f)) * 1.5f;
    }

    std::string describe(const Planet &p) const {
        return std::string(kindOf(p)) + "\n" + massText(p.mass()) + "\n" + number(p.a) + " au";
    }

    // The mass of all planets and their distance from the star. Both scales are logarithmic: at each line,
    // the value is 100 times (mass) or 10 times (distance) larger than at the line before.
    void diagram() {
        const float U = ui::unit(), left = 40 * U, foot = 20 * U;
        const ImVec2 o = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, 196 * U);
        ImGui::InvisibleButton("Diagram", size);
        const bool over = ImGui::IsItemHovered(), hit = ImGui::IsItemClicked();
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        ImDrawList *d = ImGui::GetWindowDrawList();
        const ImU32 text = ImGui::GetColorU32(ImGuiCol_TextDisabled), grid = IM_COL32(255, 255, 255, 20),
                    paper = IM_COL32(9, 12, 20, 255);
        const double x0 = std::log10(.05), x1 = std::log10(100.), y0 = -4.2, y1 = 4;
        auto X = [&](double au) {
            return o.x + left +
                   float((std::log10(std::clamp(au, .05, 100.)) - x0) / (x1 - x0)) * (size.x - left - 4 * U);
        };
        auto Y = [&](double m) {
            return o.y + size.y - foot -
                   float((std::clamp(std::log10(std::max(m, 1e-9)), y0, y1) - y0) / (y1 - y0)) *
                       (size.y - foot - 4 * U);
        };
        const ImVec2 low(o.x + left, o.y + size.y - foot), high(o.x + size.x, o.y);
        d->AddRectFilled({low.x, high.y}, {high.x, low.y}, paper, 4 * U);
        for (double au : {.1, 1., 10.}) {
            d->AddLine({X(au), low.y}, {X(au), high.y}, grid);
            char b[16];
            snprintf(b, 16, "%g au", au);
            d->AddText({X(au) - ImGui::CalcTextSize(b).x / 2, low.y + 3 * U}, text, b);
        }
        for (double m : {.01, 1., 100., 1e-4}) {
            d->AddLine({low.x, Y(m)}, {high.x, Y(m)}, grid);
            char b[16];
            snprintf(b, 16, m < 1e-3 ? "%.0e" : "%g", m);
            if (m >= 1e-3)
                d->AddText({low.x - ImGui::CalcTextSize(b).x - 5 * U, Y(m) - ImGui::GetFontSize() / 2}, text,
                           b);
        }
        // The mass of a planet that eats all rocks of its zone. Only gas and giant impacts can make it
        // heavier.
        ImVec2 before;
        for (int i = 0; i <= 60; ++i) {
            const double a = sim.inner * std::pow(sim.outer * .98 / sim.inner, i / 60.);
            const ImVec2 q(X(a), Y(sim.isolationMass(a)));
            if (i % 2) d->AddLine(before, q, text, 1.5f * U);
            before = q;
        }
        const char *limit = "rocks only";
        d->AddText({X(sim.outer) - ImGui::CalcTextSize(limit).x, before.y - 19 * U}, text, limit);

        // The planets of our solar system today: distance in au, mass in Earth masses
        struct Known {
            const char *name;
            double au, mass;
        };

        static const Known known[] = {{"Mercury", .387, .0553},  {"Venus", .723, .815},
                                      {"Earth", 1, 1},           {"Mars", 1.524, .107},
                                      {"Jupiter", 5.203, 317.8}, {"Saturn", 9.537, 95.2},
                                      {"Uranus", 19.19, 14.5},   {"Neptune", 30.07, 17.1}};
        std::string tip;
        float best = 14 * U;
        auto near = [&](ImVec2 q, float r) {
            const float x = std::hypot(q.x - mouse.x, q.y - mouse.y) - r;
            return over && x < best ? best = x, true : false;
        };
        for (auto &q : known) {
            const ImVec2 at(X(q.au), Y(q.mass));
            d->AddCircle(at, 4.5f * U, text, 0, 1.3f * U);
            if (near(at, 4))
                tip = std::string(q.name) + " (our solar system)\n" + massText(q.mass) + "\n" + number(q.au) +
                      " au";
        }
        uint32_t under = 0;
        for (auto &p : sim.s.planets) {
            const ImVec2 at(X(p.a), Y(p.mass()));
            const float r = float(1.7 + .72 * std::log10(std::max(1., p.mass() / 1e-4))) * U;
            d->AddCircleFilled(at, r + 1.5f * U,
                               paper); // a dark edge, thus points on top of each other stay visible
            d->AddCircleFilled(at, r, ink(group(p)));
            if (p.id == look) d->AddCircle(at, r + 3.5f * U, IM_COL32(255, 255, 255, 230), 0, 1.5f * U);
            if (near(at, r)) tip = describe(p) + "\nClick: the camera follows it", under = p.id;
        }
        if (over && tip.empty())
            tip = "Each point is a planet.\nThe dashed line shows the mass of a planet that has eaten all\n"
                  "rocks of its zone. Only gas and collisions can make it heavier.";
        if (over) ImGui::SetTooltip("%s", tip.c_str());
        if (hit && under) select(under);
        // The legend
        const char *names[] = {"rock", "ice", "gas giant", "our solar system"};
        for (int i = 0; i < 4; ++i) {
            if (i) ImGui::SameLine(0, 12 * U);
            const ImVec2 q = ImGui::GetCursorScreenPos();
            const ImVec2 c(q.x + 5 * U, q.y + ImGui::GetTextLineHeight() / 2 + 1);
            if (i < 3)
                d->AddCircleFilled(c, 4 * U, ink(i));
            else
                d->AddCircle(c, 4 * U, text, 0, 1.3f * U);
            ImGui::Dummy({11 * U, 0});
            ImGui::SameLine(0, 2 * U);
            ImGui::TextDisabled("%s", names[i]);
        }
    }

    // The heaviest planets, from the inside to the outside. A click selects a planet.
    void planetList() {
        std::vector<const Planet *> list;
        for (auto &p : sim.s.planets)
            if (p.mass() > .02) list.push_back(&p);
        std::sort(list.begin(), list.end(), [](auto *a, auto *b) { return a->mass() > b->mass(); });
        const size_t rows = 12;
        if (list.size() > rows) list.resize(rows);
        std::sort(list.begin(), list.end(), [](auto *a, auto *b) { return a->a < b->a; });
        if (!ImGui::BeginTable("planets", 3, ImGuiTableFlags_RowBg)) return;
        ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("Mass", ImGuiTableColumnFlags_WidthStretch, 1.25f);
        ImGui::TableSetupColumn("au", ImGuiTableColumnFlags_WidthStretch, .45f);
        ImGui::TableHeadersRow();
        for (auto *p : list) {
            ImGui::PushID(int(p->id));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const ImVec2 q = ImGui::GetCursorScreenPos();
            const float U = ui::unit();
            ImGui::GetWindowDrawList()->AddCircleFilled(
                {q.x + 5 * U, q.y + ImGui::GetTextLineHeight() / 2 + 1}, 4 * U, ink(group(*p)));
            ImGui::Indent(13 * U);
            if (ImGui::Selectable(kindOf(*p), p->id == look, ImGuiSelectableFlags_SpanAllColumns))
                select(p->id);
            ImGui::Unindent(13 * U);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(massText(p->mass()).c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", p->a);
            ImGui::PopID();
        }
        // Empty rows. The table always has the same height, thus the buttons below it do not move.
        for (size_t n = list.size(); n < rows; ++n) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted("");
        }
        ImGui::EndTable();
    }

    // The last collisions of planets
    void eventList() {
        ui::title(app, "Last collisions");
        // An area with a fixed height and its own scroll bar. The mouse wheel still moves the complete menu.
        ImGui::BeginChild("collisions", {0, 10 * ImGui::GetTextLineHeightWithSpacing()}, 0,
                          ImGuiWindowFlags_NoScrollWithMouse);
        int n = 0;
        for (size_t i = sim.s.events.size(); i-- > 0;) {
            auto &e = sim.s.events[i];
            if (e.small < .03) continue;
            ++n;
            const std::string both = massText(e.large) + " and " + massText(e.small);
            std::string what;
            if (e.fate == Fate::Thrown)
                what = massText(e.small) + " left the system. " +
                       (e.large > 50 ? "A giant threw it out." : "A larger planet threw it out.");
            else if (e.fate == Fate::Graze)
                what = both + " touched each other and continued.";
            else {
                what = both + " became one planet.";
                if (e.moon > 1e-3) what += " The debris can become a moon with " + massText(e.moon) + ".";
            }
            ImGui::TextDisabled("%s", ageText(e.time).c_str());
            ImGui::TextWrapped("%s", what.c_str());
        }
        if (!n) ui::note("No collision of planets yet.");
        ImGui::EndChild();
    }

    // All data of the planet that the camera follows
    void selected(const Planet &p) {
        ui::title(app, "Selected planet");
        const double m = p.mass(), year = std::sqrt(p.a * p.a * p.a / sim.starMass);
        ui::row("Kind", "%s", kindOf(p));
        ui::row("Mass", "%s", massText(m).c_str());
        ui::row("Radius", "%.2f x Earth", PlanetaryDisc::radius(p));
        ui::row("Distance", "%.2f au", p.a);
        ui::row("Year", year < 2 ? "%.0f days" : "%.1f years", year < 2 ? year * 365.25 : year);
        ui::row("Light of the star", "%.0f \u00b0C", groundTemperature(light() / (p.a * p.a)) - 273.15);
        ImGui::SetItemTooltip(
            "The temperature that a dark planet without air gets from the light of the star");
        if (const double T = heatOf(p); T > 600) ui::row("Own heat", "%.0f \u00b0C", T - 273.15);
        ui::row("Rock, ice, gas", "%.0f, %.0f, %.0f %%", 100 * p.rock / m, 100 * p.ice / m, 100 * p.gas / m);
        ui::row("Built from", "%d small planets", p.parts);
        if (p.hit > 0) ui::row("Last large hit", "%s", ageText(p.hit).c_str());
    }

    void panel() override {
        const Planet *p = planet(look);
        ui::title(app, "Disc");
        const Phase now_ = phase();
        ui::row("Age", "%s", ageText(clock).c_str());
        ui::row("Phase", "%s", now_.name);
        ui::row("Gas left", "%.0f %%", 100 * sim.gasLeft());
        double rocks_ = 0;
        for (double m : sim.s.mass) rocks_ += m;
        ui::row("Rocks left", "%.1f Earth masses", rocks_);
        ui::row("Planets", "%d", sim.count(.05));
        ImGui::SetItemTooltip("Bodies with more than 0.05 Earth masses. Mercury has 0.055.");
        ui::row("Smaller bodies", "%d", int(sim.s.planets.size()) - sim.count(.05));
        ui::row("Each point is", "%s rocks", number(rocksPerPoint, 2).c_str());
        ImGui::SetItemTooltip(
            "The mean value. Near the star, one point is fewer rocks, because this small area\n"
            "needs more points for a good picture.");
        // The longest of the texts decides how much space this text gets. Thus the buttons below it stay at
        // their places when the phase changes.
        const float top = ImGui::GetCursorPosY(), line = ImGui::GetContentRegionAvail().x;
        float space = 0;
        for (auto &q : phases) space = std::max(space, ImGui::CalcTextSize(q.text, nullptr, false, line).y);
        ui::note(now_.text);
        if (const float rest = top + space - ImGui::GetCursorPosY(); rest > 0) ImGui::Dummy({0, rest});
        if (ImGui::Checkbox("The clock becomes faster with the age", &follow) && follow) rate = lastRate;
        ImGui::SetItemTooltip("On: 2 million years per minute at the start, and more when less happens.\n"
                              "The 4.6 billion years of our solar system then need about 4 minutes.\n"
                              "The speed slider below switches this off.");
        if (p) selected(*p);
        ui::title(app, "Planets");
        ImGui::TextDisabled("Mass (Earth = 1) and distance from the star");
        diagram();
        planetList();
        if (ImGui::Button(look ? "Back to the star" : "Follow the largest planet", {-1, 0})) {
            uint32_t best = 0;
            double most = 0;
            for (auto &q : sim.s.planets)
                if (q.mass() > most) most = q.mass(), best = q.id;
            select(look ? 0 : best);
        }
        if (ImGui::Button(p ? "Examine this planet in the Forge" : "Examine the largest body in the Forge",
                          {-1, 0})) {
            for (auto &q : sim.s.planets)
                if (!planet(look) && (!p || q.mass() > p->mass())) p = &q;
            if (p) examine(app, p->mass() * k::Mearth, p->a, p->ice / p->mass(), p->gas / p->mass());
        }
        eventList();

        ui::title(app, "New disc");
        const char *names[] = {"Like our Sun", "Heavy disc", "Light disc", "Red dwarf star",
                               "Moving planets"};
        const char *tips[] = {
            "The disc from which our solar system probably came, with a little more material",
            "Much more rock and ice: the gas giants are very heavy and throw other planets away",
            "Little material: many small planets and no gas giant",
            "A small star with a small disc: small planets on narrow orbits",
            "The gas moves the planets to the star. Many real systems have such \"hot Jupiters\""};
        const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2;
        for (int i = 0; i < 5; ++i) {
            if (i % 2) ImGui::SameLine();
            if (ImGui::Button(names[i], {half, 0})) choose(i);
            ImGui::SetItemTooltip("%s", tips[i]);
        }
        ImGui::SameLine();
        if (ImGui::Button("New random disc", {half, 0})) {
            ++seed;
            start();
        }
        ImGui::SetItemTooltip("The same disc with other random numbers");
        bool c = ui::slide("Rock and ice (1 = minimum for our planets)", &sim.solids, .2, 6, "%.2f", true);
        c |= ui::slide("Gas (1 = minimum for our planets)", &sim.gas, .1, 4, "%.2f", true);
        c |= ui::slide("Lifetime of the gas (million years)", &sim.lifetime, .5, 15, "%.1f", true);
        c |= ui::slide("Mass of the star (Sun = 1)", &sim.starMass, .1, 2.5, "%.2f");
        c |= ui::slide("Outer edge (au)", &sim.outer, 5, 60, "%.0f");
        c |= ui::slide("Fall of the density with distance", &sim.slope, .3, 2, "%.2f");
        ImGui::SetItemTooltip("The density of the disc is proportional to 1 / distance^x");
        c |= ui::slide("Diameter of the rocks (km)", &sim.rockSize, .2, 100, "%.1f", true);
        c |= ui::slide("Motion to the star (1 = full theory)", &sim.migration, 0, 1, "%.2f");
        ImGui::SetItemTooltip("The gas takes energy from the orbits. The full theory of 2002 is too fast:\n"
                              "most planets would fall to the star. Research uses 0.01 to 0.1");
        c |= ImGui::Checkbox("Grazing hits", &sim.grazing);
        ImGui::SetItemTooltip("On: planets that only touch each other continue on their way.\n"
                              "Off: each hit makes one planet from two, as in older simulations");
        if (c) start();

        ui::title(app, "Picture");
        ui::slide("Size of the planets", &show, .2, 5, "%.2f", true);
        ui::slide("Size of the rocks", &grain, .3, 4, "%.2f", true);
        ui::slide("Gas and dust", &fog, 0, 3, "%.2f");
        ui::slide("Speed of the orbits", &pace, 0, 5, "%.2f");
        if (pace > 0) ui::row("One orbit at 1 au", "%.0f s", 2 * k::pi / (spin(1) * pace));
        ui::note(
            "The growth has the correct speed, but the orbits in the picture are much slower than real "
            "ones. The planets and the rocks are larger than real ones, and the gas is more transparent.");
        methodButtons(app);
    }

    void overlayNote() override {
        if (app.ov.radiation)
            ui::note("Radiation: the colours show the temperature, from 45 K (blue) to 540 K (red). The "
                     "light of the star sets the snow line and the habitable zone.");
        if (app.ov.gravity)
            ui::note(
                "Gravity: the depth of the net shows the gravitational potential. The planets have 60 times "
                "their real weight here. The blue circles show the zone in which a planet makes other orbits "
                "unstable.");
        if (app.ov.magnetic)
            ui::note("Magnetic: the dipole field of the young star. It is so strong that it stops the gas "
                     "near the star.");
    }

private:
    static constexpr double slowest = 2e6 / 60; // start speed: 2 million years per minute
    static constexpr int swarms = 16000, perSwarm = 48;

    Recorder<PlanetaryDisc::State> rec;
    double clock = 0; // time in the picture, years. The state of the calculation is up to one step behind it
    double target = -1;  // the time slider wants this time. -1: no jump
    double lastRate = 0; // speed in the last frame
    bool slow = false;   // the computer is too slow for the selected speed
    bool follow = true;  // the speed grows with the age
    bool ended = false;  // the clock stopped by itself at the end of the history
    double star = .085;  // radius of the star in the picture, au
    // The random numbers of the disc. With 605, three rocky planets end near the distances of Mercury, Venus
    // and the Earth, and a gas giant grows outside of them. This is one of the best results of 1100 discs.
    int seed = 605;
    double turn = 0;                           // clock for the motion in the picture, s
    double pace = 1;                           // speed of the orbits
    double show = 1, grain = 1;                // size of the planets and of the rocks
    double fog = 1;                            // density of the gas
    std::unordered_map<uint32_t, Shown> shown; // key: the number of the planet
    std::vector<Flash> flashes;
    double seen = 0;          // the picture has shown all collisions up to this time
    uint32_t look = 0;        // the camera follows this planet. 0 = the star
    uint32_t followed = 0;    // the same, in the last frame
    double lastAngle = 0;     // direction from the star to this planet in the last frame, radians
    dvec3 lastPlace{0};       // place of this planet in the last frame, au
    double wide = 15;         // distance of the camera from the star, before the player selected a planet
    double aim = 0;           // for this time (s), the camera turns by itself after a new selection
    double gasShown = 0;      // largest density of the gas in the picture
    double gasInside = 0;     // the same, for the bright area near the star
    double rocksPerPoint = 0; // real rocks for each point of the picture

    StarField sky;
    LightMeter eye;
    PlanetPainter painter;
    Shader sunS{"planet.vert", "sun.frag"}, swarmS{"swarm.vert", "swarm.frag"},
        gasS{"full.vert", "gasdisc.frag"};
    Mesh swarmMesh{sizeof(vec4), {{4, 0}}, 1};
    GLuint ringTable = 0, profile = 0, cloudMap = 0;
};

// ============================================================ Method 2: single rocks

// The exact gravity between thousands of rocks. Units: au, years, solar masses.
class RockScene : public Stepped<Accretion::State> {
public:
    Accretion sim;
    Shader sun{"planet.vert", "sun.frag"};
    int count = 1200;
    double show = 14;
    int pick = -1;
    std::map<int, std::vector<dvec3>> trails;
    int seed = 1;
    using Stepped::Stepped;

    const char *name() const override { return "Planet formation"; }

    const char *scale() const override { return "10\u00b9\u00b9 m"; }

    const char *info() const override {
        return "Rocks and ice orbit a young star. Gravity pulls them together. They collide, merge and "
               "become planets.";
    }

    Accretion::State &state() override { return sim.s; }

    double stateTime() const override { return sim.s.time; }

    double stepSize() const override { return sim.dt; }

    void advance(int k_) override { sim.step(k_); }

    // After a jump in time, the old paths are not correct.
    void restored() override {
        trails.clear();
        pick = -1;
    }

    // Makes a new disc and starts the recording.
    void start() override {
        sim.reset(count, seed);
        sim.gasDrag = .002;
        rate = 3;
        cam.minDist = .3;
        cam.maxDist = 60;
        if (!ready) {
            cam.setDist(11);
            cam.pitch = .6;
        }
        begin(1, 400);
        trails.clear();
        pick = -1;
    }

    std::string timeText(double t) const override {
        char b[40];
        snprintf(b, 40, "%.1f years", t);
        return b;
    }

    std::string rateText() const override {
        return number(rate) + " years per second" + (slow ? " (limit of the CPU)" : "");
    }

    double rateMin() const override { return .05; }

    double rateMax() const override { return 50; }

    float nearPlane() const override { return float(cam.dist * .005); }

    // Brown for rock, blue for ice.
    vec3 colour(const Accretion::P &p) const {
        return glm::mix(vec3(.55f, .3f, .17f), vec3(.45f, .65f, .9f), p.ice / .75f);
    }

    // The number of the heaviest body.
    int largest() const {
        int b = -1;
        for (int i = 0; i < int(sim.s.p.size()); ++i)
            if (b < 0 || sim.s.p[i].m > sim.s.p[b].m) b = i;
        return b;
    }

    // Draws the dust, the bodies, their orbits and the overlays.
    void draw(const View &v) override {
        auto &r = app.r;
        r.ao = 0;
        r.exposure = 1;
        r.bloom = .12f;
        auto &P = sim.s.p;
        const double ME = k::Mearth / k::Msun;
        double age = sim.s.time, clear = std::exp(-age / 160);
        for (int i = 0; i < 1500 && clear > .02; ++i) {
            Rng g{uint64_t(i) * 31 + 7};
            double R = .35 + (sim.outer + .8) * std::sqrt(g.uniform()),
                   a = g.uniform() * 2 * k::pi + 2 * k::pi * std::sqrt(sim.starMass) * age / std::pow(R, 1.5),
                   z = g.normal() * .035 * R;
            dvec3 p(R * cos(a), R * sin(a), z);
            float s = std::clamp(v.pixels(.38 * std::sqrt(R), glm::distance(p, v.eye)), 4.f, 500.f);
            vec3 c =
                glm::mix(vec3(1, .55f, .25f), vec3(.35f, .5f, .8f), float(std::clamp((R - 1.2) / 3, 0., 1.)));
            r.points.push_back({v.rel(p), s, vec4(c, float(.028 * clear / (.35 + R * .35)))});
        } // the dust and gas: it becomes thin while the planets grow
        // The limits for paths and names: only the heaviest planets get them, otherwise they hide the disc.
        std::vector<double> heavy;
        for (auto &p : P) heavy.push_back(p.m);
        std::sort(heavy.rbegin(), heavy.rend());
        auto limit = [&](size_t n) { return std::max(.05 * ME, heavy.size() > n ? heavy[n] : 0.); };
        const double named = limit(8), traced = limit(16);
        for (size_t i = 0; i < P.size(); ++i) {
            auto &p = P[i];
            double R = p.radius * show * 40;
            float px = v.pixels(R, glm::distance(p.r, v.eye));
            vec3 c = colour(p);
            if (px < 1.4f)
                r.points.push_back({v.rel(p.r), 5 + 3 * std::sqrt(px), vec4(c, 1.5f)});
            else
                r.spheres.push_back({v.rel(p.r), float(R), vec4(c, 1), .05f});
            if (p.m > named) {
                char b[64];
                snprintf(b, 64, "%.2f Earth masses", p.m / ME);
                if (px > 1.5f) app.label(v, p.r, b, IM_COL32(200, 215, 235, 230));
            }
        }
        if (app.ov.paths) {
            for (size_t i = 0; i < P.size(); ++i)
                if (P[i].m > traced) {
                    auto e = elementsFromState(4 * k::pi * k::pi * sim.starMass, P[i].r, P[i].v);
                    if (e.e >= 1) continue;
                    dvec3 a, b;
                    orbitAxes(e.i, e.node, e.peri, a, b);
                    vec3 last;
                    vec4 c(colour(P[i]) * 1.3f, .55f);
                    for (int q = 0; q <= 96; ++q) {
                        double E = q * 2 * k::pi / 96;
                        vec3 x = v.rel(e.a * ((cos(E) - e.e) * a + std::sqrt(1 - e.e * e.e) * sin(E) * b));
                        if (q) r.line(last, x, c, c, 1.4f);
                        last = x;
                    }
                }
        }
        double L = starLuminosity(sim.starMass);
        if (app.ov.radiation) lightZones(app, v, L, 2.7 * std::sqrt(L));
        if (app.ov.gravity) {
            const int N = 60;
            double S = 7;
            std::vector<vec3> g((N + 1) * (N + 1));
            parallelFor(
                N + 1,
                [&](int a, int b) {
                    for (int j = a; j < b; ++j)
                        for (int i = 0; i <= N; ++i) {
                            double x = (i / double(N) * 2 - 1) * S, y = (j / double(N) * 2 - 1) * S,
                                   h = sim.starMass / std::sqrt(x * x + y * y + .15);
                            for (auto &p : P)
                                if (p.m > .03 * ME)
                                    h += p.m * 8000 /
                                         std::sqrt(std::pow(x - p.r.x, 2) + std::pow(y - p.r.y, 2) + .02);
                            g[j * (N + 1) + i] = v.rel({x, y, -.55 * h - .3});
                        }
                },
                4);
            vec4 c(.25f, .5f, 1, .3f);
            for (int j = 0; j <= N; ++j)
                for (int i = 0; i <= N; ++i) {
                    if (i < N) r.line(g[j * (N + 1) + i], g[j * (N + 1) + i + 1], c, c, 1);
                    if (j < N) r.line(g[j * (N + 1) + i], g[(j + 1) * (N + 1) + i], c, c, 1);
                }
        }
        if (app.ov.magnetic) fieldLines(app, v, {.5, .9, 1.4});
        r.flush();
        drawStar(app, sun, v, {0, 0, 0}, .06 * std::pow(sim.starMass, .8), starTemperature(sim.starMass),
                 1.6f, mat3(1), 0);
    }

    // The menu on the right side.
    void panel() override {
        const double ME = k::Mearth / k::Msun;
        ui::title(app, "Disc");
        ui::row("Bodies", "%d", int(sim.s.p.size()));
        ui::row("Planets", "%d", sim.planets());
        ImGui::SetItemTooltip("Bodies with more than 0.05 Earth masses that grew from three or more bodies");
        bool c = ui::slideI("Number of bodies at the start", &count, 200, 3000);
        c |= ui::slide("Mass of the solids (Earth masses)", &sim.discMass, .5, 60, "%.1f", true);
        c |= ui::slide("Mass of the star (Sun = 1)", &sim.starMass, .1, 3, "%.2f");
        c |= ui::slide("Outer edge (au)", &sim.outer, 2, 15, "%.1f");
        if (c) start();
        if (ImGui::Button("New random disc", {-1, 0})) {
            ++seed;
            start();
        }
        ui::title(app, "Speed-up");
        ui::slide("Collision size factor", &sim.sizeFactor, 1, 600, "%.0f", true);
        ui::note("Real planets need 10 to 100 million years to form. A larger collision size makes the same "
                 "process much faster. This method is usual in research. The value 1 is the real size.");
        ui::slide("Gas drag", &sim.gasDrag, 0, .2, "%.3f");
        ui::slide("Size of the bodies on the screen", &show, 1, 60, "%.0f", true);
        ui::title(app, "Largest bodies");
        std::vector<int> id(sim.s.p.size());
        for (size_t i = 0; i < id.size(); ++i) id[i] = int(i);
        std::partial_sort(id.begin(), id.begin() + std::min<size_t>(8, id.size()), id.end(),
                          [&](int a, int b) { return sim.s.p[a].m > sim.s.p[b].m; });
        if (ImGui::BeginTable("p", 4, ImGuiTableFlags_RowBg)) {
            for (const char *h : {"Mass (E)", "au", "Ice", "Bodies"}) ImGui::TableSetupColumn(h);
            ImGui::TableHeadersRow();
            for (size_t i = 0; i < std::min<size_t>(8, id.size()); ++i) {
                auto &p = sim.s.p[id[i]];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%.3f", p.m / ME);
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", glm::length(p.r));
                ImGui::TableNextColumn();
                ImGui::Text("%.0f %%", p.ice * 100);
                ImGui::TableNextColumn();
                ImGui::Text("%d", p.count);
            }
            ImGui::EndTable();
        }
        if (ImGui::Button("Examine the largest body in the Forge", {-1, 0})) {
            int i = largest();
            if (i >= 0) {
                auto &p = sim.s.p[i];
                examine(app, p.m * k::Msun, glm::length(p.r), p.ice, 0);
            }
        }
        methodButtons(app);
    }

    void overlayNote() override {
        if (app.ov.radiation)
            ui::note("Radiation: the light of the star sets the snow line and the habitable zone.");
        if (app.ov.gravity)
            ui::note("Gravity: the depth of the net shows the gravitational potential. The planets are shown "
                     "with more depth.");
        if (app.ov.magnetic) ui::note("Magnetic: the dipole field of the young star.");
    }
};

} // namespace

// The main program makes the scene with this function.
ScenePtr makeFormation(App &a) {
    if (a.singleRocks) return std::make_unique<RockScene>(a);
    return std::make_unique<DiscScene>(a);
}
} // namespace qc
