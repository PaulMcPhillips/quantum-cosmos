#include "disc.h"
#include "../physics/orbit.h"
#include <unordered_map>
#include <algorithm>

namespace qc {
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

DiscSpace::DiscSpace(Engine &e) : Space(e) {
    sky.load();
    glCreateBuffers(1, &ringTable);
    glNamedBufferData(ringTable, sizeof(vec4) * 2 * PlanetaryDisc::ringCount, nullptr, GL_STREAM_DRAW);
    glCreateTextures(GL_TEXTURE_2D, 1, &profile);
    glTextureStorage2D(profile, 1, GL_RGBA32F, PlanetaryDisc::ringCount, 2);
    for (GLenum f : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER})
        glTextureParameteri(profile, f, GL_LINEAR);
    for (GLenum w : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTextureParameteri(profile, w, GL_CLAMP_TO_EDGE);
    makeClouds();
}

DiscSpace::~DiscSpace() {
    glDeleteBuffers(1, &ringTable);
    glDeleteTextures(1, &profile);
    glDeleteTextures(1, &cloudMap);
}

const char *DiscSpace::info() const {
    return "A disc of rocks, ice and gas orbits a young star. In millions of years, it becomes a "
           "planetary system. Each group of pixels is a swarm of rocks.";
}

// ---- Time

// Makes a new disc.
void DiscSpace::start() {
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
void DiscSpace::wake() {
    if (ended) playing = true;
    ended = false;
}

std::string DiscSpace::rateText() const {
    return ageText(rate * 60) + " per minute" + (slow ? " (limit of the CPU)" : "");
}

// The time slider. Backward: load a saved state. Forward: update() calculates all steps up to this time.
void DiscSpace::seek(double t) {
    t = std::clamp(t, 0., tMax());
    double at;
    if (t < sim.s.time)
        if (auto *s = rec.rewind(t, at)) sim.s = *s;
    target = t;
    clock = sim.s.time;
    forget();
    wake();
}

void DiscSpace::update(double dt) {
    const auto start = std::chrono::steady_clock::now();
    auto spent = [&] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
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
void DiscSpace::save() {
    if (sim.s.time >= rec.last() * 1.03 + 3000) rec.add(sim.s.time, sim.s);
}

// After a jump in time, the planets must not fly to their new places.
void DiscSpace::forget() {
    shown.clear();
    flashes.clear();
    seen = sim.s.time;
}

// Radius in the picture. A real planet would be much smaller than one pixel. Near the star there is not
// much space, thus the planet must be smaller there. Otherwise it touches the star.
double DiscSpace::sizeOf(const Planet &p) const {
    const double space = p.a * (1 - p.e) - star;
    return std::min(.032 * show * std::pow(PlanetaryDisc::radius(p), .68) * std::pow(p.a, .3),
                    .35 * std::max(space, .02 * p.a));
}

// Moves all planets along their orbits. `go` = time of the motion, dt = real time, both in s.
void DiscSpace::move(double go, double dt) {
    const double mu = 4 * k::pi * k::pi * sim.starMass;
    star += (starWant() - star) * (1 - std::exp(-dt * 3));
    for (auto &[id, q] : shown) q.here = false;
    for (auto &p : sim.s.planets) {
        auto [it, fresh] = shown.try_emplace(p.id);
        Shown &q = it->second;
        Elements now{p.a, p.e, p.i, p.node, p.peri, p.phase};
        dvec3 before, place;
        if (fresh)
            q.since = engine.wall;
        else {
            now.M = q.orbit.M += go * spin(q.orbit.a);
            stateFromElements(mu, q.orbit, before, q.v);
        }
        stateFromElements(mu, now, place, q.v);
        q.shift = fresh ? dvec3(0) : (q.shift + before - place) * std::exp(-dt / .3);
        q.orbit = now;
        q.r = place + q.shift;
        q.size = float(sizeOf(p) * std::clamp((engine.wall - q.since) / .5 + .3, 0., 1.));
        q.here = true;
    }
    std::erase_if(shown, [](const auto &x) { return !x.second.here; });
}

// Starts a flash for each new collision.
void DiscSpace::news() {
    for (auto &e : sim.s.events) {
        if (e.time < seen) continue; // an event has the time at which its step starts
        const bool away = e.fate == Fate::Thrown;
        auto it = shown.find(away ? e.other : e.id);
        if (it == shown.end()) continue; // the planet appeared and disappeared between two pictures
        const Shown &q = it->second;
        flashes.push_back({q.r, glm::normalize(glm::normalize(q.v) * .8 + glm::normalize(q.r) * .5),
                           engine.wall, .048 * show * std::pow(e.small, .24) * std::pow(e.a, .3), e.id,
                           away});
    }
    seen = sim.s.time;
    std::erase_if(flashes, [&](const Flash &f) { return engine.wall - f.start > 2.5; });
    if (flashes.size() > 12) flashes.erase(flashes.begin(), flashes.end() - 12);
}

// ---- Selection
const Planet *DiscSpace::planet(uint32_t id) const {
    for (auto &p : sim.s.planets)
        if (p.id == id) return &p;
    return nullptr;
}

// Selects a planet (0 = the star). The camera flies with the planet along its orbit.
void DiscSpace::select(uint32_t id) {
    if (id == look) return;
    auto it = shown.find(id);
    if (!look) wide = cam.wantDist;
    look = it == shown.end() ? 0 : id;
    cam.wantDist = look ? 20 * sizeOf(*planet(id)) : wide;
    aim = 1.4;
}

// The planet that has eaten the planet `id`. The result is 0 if the planet has left the system.
uint32_t DiscSpace::eaterOf(uint32_t id) const {
    while (id && !planet(id)) // maybe a third planet has eaten the second one, too
        id = id <= sim.s.eater.size() ? sim.s.eater[id - 1] : 0;
    return id;
}

// Moves the target of the camera to the selected planet. The camera turns together with the orbit, thus
// the star stays on the same side of the picture.
void DiscSpace::watch(double dt) {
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

void DiscSpace::click(const View &v, vec2 m) {
    double best = 18 * engine.r.renderScale; // 18 pixels of the window, in pixels of the picture
    uint32_t found = 0;
    for (auto &[id, q] : shown) {
        vec2 s;
        if (!v.project(q.r, s)) continue;
        // Small planets are difficult to hit, thus a large planet near the mouse wins.
        const double d = glm::distance(s, m) - std::min(v.pixels(q.size, glm::distance(q.r, v.eye)), 300.f);
        if (d < best) best = d, found = id;
    }
    if (found) select(found);
}

bool DiscSpace::cancel() {
    if (!look) return false;
    select(0);
    return true;
}

// ---- Data for the graphics card

// Puts the swarms into the rings. The inner rings are small. Thus the number of swarms grows only with
// the root of the distance, otherwise the place where the Earth grows would be almost empty.
void DiscSpace::makeSwarms() {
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
void DiscSpace::makeClouds() {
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
                        const double p = u - i, q = w - j, s = p * p * (3 - 2 * p), t = q * q * (3 - 2 * q);
                        auto at = [&](int a, int b) {
                            return double(
                                       hash64(uint64_t((i + a) % nx + 4096 * ((j + b) % ny)) + 1000003 * n) >>
                                       11) *
                                   0x1.0p-53;
                        };
                        sum += size *
                               glm::mix(glm::mix(at(0, 0), at(1, 0), s), glm::mix(at(0, 1), at(1, 1), s), t);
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

// Sends the present state of all rings to the graphics card: the rocks for the swarms and the gas.
void DiscSpace::sendRings() {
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
double DiscSpace::starHeat() const {
    const double young = std::clamp(1 - std::log10(std::max(clock, 1e5) / 1e6) / 1.6, 0., 1.);
    return starTemperature(sim.starMass) * (1 - .2 * young * sim.starMass / (sim.starMass + .5) * 1.5);
}

// The radius of the star in the picture, au. It is much larger than a real star. But a planet can come
// very near to the star, and then the star must be smaller, otherwise it hides this planet.
double DiscSpace::starWant() const {
    double size = .085 * std::pow(sim.starMass, .8);
    for (auto &p : sim.s.planets)
        if (p.mass() > .05) size = std::min(size, .6 * p.a * (1 - p.e));
    return size;
}

// The camera adapts to the colour of the light, as an eye does.
vec3 DiscSpace::sunColour() const {
    const vec3 c = glm::mix(vec3(1), blackbodyColour(starHeat()) / blackbodyColour(5772), .55f);
    return c / glm::dot(c, vec3(.2126f, .7152f, .0722f));
}

// Temperature of a surface that glows. A planet is hot when many rocks fall on it, and after a large
// impact.
double DiscSpace::heatOf(const Planet &p) const {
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
PlanetLook DiscSpace::appearance(const View &v, const Planet &p, const Shown &q) const {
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

void DiscSpace::draw(const View &v) {
    auto &r = engine.r;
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
    eye.end(engine.wall);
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
    drawStar(engine, sunS, v, {0, 0, 0}, star, starHeat(), 1.5f, mat3(1), 0);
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

void DiscSpace::rocks(const View &v) {
    swarmS.use();
    swarmS.set("uStar", v.rel({0, 0, 0}));
    swarmS.set("uSunColour", sunColour());
    swarmS.set("uSize", float(.0026 * grain));
    swarmS.set("uWarm", int(engine.ov.radiation));
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, ringTable);
    engine.r.blend(1);
    swarmMesh.draw(GL_POINTS, perSwarm);
    engine.r.blend(0);
}

void DiscSpace::gas(const View &v) {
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
    auto &g = engine.r;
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
    gasS.set("uWarm", int(engine.ov.radiation));
    const GLuint tex[3] = {profile, cloudMap, g.copyDepth};
    glBindTextures(0, 3, tex);
    g.fullscreen();
    g.blend(0);
    glDepthMask(1);
    glEnable(GL_DEPTH_TEST);
}

// The light of the last collisions, and planets that leave the system
void DiscSpace::drawFlashes(const View &v) {
    auto &r = engine.r;
    for (auto &f : flashes) {
        const double t = engine.wall - f.start;
        Rng g{f.id * 31ull + uint64_t(f.start * 60)}; // the pieces have the same directions in each picture
        if (f.thrown) {
            const dvec3 p = f.r + f.way * t * 14.;
            const float fade = float(std::max(0., 1 - t / 2.5));
            r.line(v.rel(f.r), v.rel(p), {.6f, .75f, 1, 0}, {.6f, .75f, 1, .7f * fade}, 1.6f);
            r.points.push_back({v.rel(p), 9, vec4(.7f, .85f, 1, 1.6f * fade)});
            engine.label(v, p, "thrown out of the system", ink(170, 200, 255, int(230 * fade)));
            continue;
        }
        const double x = t / 1.2;
        if (x > 1) continue;
        if (auto it = shown.find(f.id); it != shown.end()) f.r = it->second.r;
        const float fade = float((1 - x) * (1 - x)), d = float(glm::distance(f.r, v.eye)),
                    px = std::clamp(v.pixels(f.size * 3, d), 12.f, 500.f);
        r.points.push_back({v.rel(f.r), px * float(.6 + .8 * x),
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
void DiscSpace::lines(const View &v) {
    // Only the heaviest planets get a line and a name, otherwise they hide the disc.
    std::vector<const Planet *> heavy;
    for (auto &p : sim.s.planets) heavy.push_back(&p);
    std::sort(heavy.begin(), heavy.end(), [](auto *a, auto *b) { return a->mass() > b->mass(); });
    const double mu = 4 * k::pi * k::pi * sim.starMass;
    for (size_t i = 0; i < std::min<size_t>(14, heavy.size()); ++i) {
        const Planet &p = *heavy[i];
        const Shown &q = shown.at(p.id);
        if (engine.ov.paths) {
            dvec3 place, speed;
            stateFromElements(mu, q.orbit, place, speed);
            orbitLine(engine, v, {0, 0, 0}, mu, place, speed,
                      vec4(colour(p), p.id == look
                                          ? .95f
                                          : .14f + .4f * float(std::pow(p.mass() / heavy[0]->mass(), .25))),
                      1.4f);
        }
        if (i < 9 && p.mass() > .01) // the text starts at the edge of the planet
            engine.label(v, q.r + dvec3(v.right) * double(q.size), massText(p.mass()),
                         ink(205, 218, 236, 235));
    }
    if (engine.ov.radiation) lightZones(engine, v, light(), sim.snowLine());
    if (engine.ov.magnetic) magnetLines(engine, v, {.3, .55, .9});
    if (engine.ov.gravity) {
        // The star is so heavy that nobody could see the planets. They get 60 times their real weight
        // here.
        const double half = std::clamp(cam.dist * .75, 2., sim.outer * 1.1);
        std::vector<Weight> w{{{0, 0, 0}, 1, .3}};
        for (auto *p : heavy)
            if (p->mass() > .02)
                w.push_back({shown.at(p->id).r, 60 * p->mass() * k::Mearth / k::Msun / sim.starMass, .05});
        gravityNet(engine, v, {0, 0, -.02 * half}, half, w);
        for (size_t i = 0; i < std::min<size_t>(8, heavy.size()); ++i) { // the zone that the planet rules
            const double h = 3.5 * sim.hill(heavy[i]->mass()) * heavy[i]->a;
            for (double s : {-h, h}) circleLine(engine, v, {0, 0, 0}, heavy[i]->a + s, {.3f, .75f, 1, .28f});
        }
    }
}

// ---- Menu

// Starts one of the prepared discs.
void DiscSpace::choose(int i) {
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

// The shortest time until the orbits of two neighbours cross, in years. Small bodies do not count.
double DiscSpace::stableTime() const {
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
const DiscSpace::Phase &DiscSpace::phase() const {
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

std::string DiscSpace::summary(const Planet &p) const {
    return std::string(kindOf(p)) + "\n" + massText(p.mass()) + "\n" + number(p.a) + " au";
}
} // namespace qc
