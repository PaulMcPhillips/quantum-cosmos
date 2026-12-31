#include "weathermap.h"
#include "../core/constants.h"
#include "../core/util.h"
#include "../physics/cloudnoise.h"
#include <algorithm>
#include <cmath>
#include <future>
#include <map>

namespace qc {

// The range of zoom, as the radius of the planet on the screen in pixels. The thread starts at kWake. It
// needs about three seconds, and most of the time the camera needs longer to come nearer. From kNear to
// kFull the cloud goes over from the map of the body to the model. Below kNear one storm is only some
// pixels wide, and nobody could see that it moves.
static constexpr float kWake = 150, kNear = 190, kFull = 300;
static constexpr float kStarNear = 90, kStarFull = 260;

// Seconds of weather for each second of real time, when the simulation itself is slower than this. A
// person who stops the clock, or who watches at one hour in a second, still wants to see that the cloud
// lives. Fifteen minutes in each second is slow enough that nothing jumps.
static constexpr double kLive = 900;

static constexpr double kSettle = .4; // the handles must stand still for this time before a new start, s
static constexpr double kKeep = 6;    // the weather of a body stays for this time after it left the screen, s
static constexpr double kFade = 1.5;  // speed of the fade: 1.5 = two thirds of a second
static constexpr size_t kMost = 3;    // bodies with weather at the same time. The camera is near one or two

// The small shapes of the cloud. The block of noise covers 640 km and then repeats; its shapes are 160 to 20
// km wide, thus they begin where the pixels of the model end. The wind carries them for six hours, then
// fresh ones take over (see send()).
static constexpr int kGrain = 64;
static constexpr double kGrainWide = 6.4e5, kGrainTime = 6 * 3600.;

// ---- Worlds that the player made ----------------------------------------------------------------
//
// The planet shader invents the land of such a world from noise. The model needs the same land, or the
// rain would fall on mountains that nobody sees. The five functions below are copies of the functions
// with the same names in shaders/common.glsl and shaders/planet.frag. When you change one, change its
// copy too.

static float hash1(vec3 p) { // a "random" number from 0 to 1 for each corner of the lattice
    p = glm::fract(p * .1031f);
    p += glm::dot(p, vec3(p.z, p.y, p.x) + 31.32f);
    return glm::fract((p.x + p.y) * p.z);
}

static float noise(vec3 p) { // smooth random field, 0 to 1
    const vec3 i = glm::floor(p);
    vec3 f = glm::fract(p);
    f = f * f * (3.f - 2.f * f);
    float corner[8];
    for (int n = 0; n < 8; ++n) corner[n] = hash1(i + vec3(n & 1, n >> 1 & 1, n >> 2));
    auto line = [&](int n) { return glm::mix(corner[n], corner[n + 1], f.x); };
    return glm::mix(glm::mix(line(0), line(2), f.y), glm::mix(line(4), line(6), f.y), f.z);
}

static float fbm(vec3 p, int n) {
    float a = .5f, s = 0;
    for (int i = 0; i < n; ++i) {
        s += a * noise(p);
        p = p * 2.03f + 17.1f;
        a *= .5f;
    }
    return s;
}

static float ridged(vec3 p, int n) { // noise with sharp ridges: mountain chains
    float a = .5f, s = 0, w = 1;
    for (int i = 0; i < n; ++i) {
        float r = 1 - std::fabs(noise(p) * 2 - 1);
        r *= r * w;
        w = std::clamp(r * 1.6f, 0.f, 1.f);
        s += r * a;
        p = p * 2.07f + 11.3f;
        a *= .5f;
    }
    return s;
}

static float worldHeight(vec3 p, float seed, float seaLevel) { // 0 = sea level, 1 = about 8 km
    vec3 q = p * 1.35f + seed * 1.7f;
    q += (vec3(fbm(q * 1.7f + 3.f, 3), fbm(q * 1.7f + 19.f, 3), fbm(q * 1.7f + 41.f, 3)) - .44f) * .9f;
    const float c = fbm(q, 7) - .47f;
    return c * 1.6f + glm::smoothstep(-.02f, .12f, c) * ridged(p * 4.3f + seed, 6) * .42f - seaLevel;
}

std::shared_ptr<const Surface> groundOf(const PlanetLook &p) {
    // One map for each world. Its sea falls a little when it comes near its star, and a new map for each
    // small change would cost too much. Thus the level goes in steps of a fiftieth.
    static std::map<std::pair<int, int>, std::shared_ptr<const Surface>> made;
    const std::pair<int, int> key{int(std::lround(p.seed * 1000)), int(std::lround(p.seaLevel * 50))};
    if (const auto it = made.find(key); it != made.end()) return it->second;
    auto g = std::make_shared<Surface>();
    g->nx = 256;
    g->ny = 128;
    g->sea.resize(size_t(g->nx) * g->ny);
    g->height.resize(g->sea.size());
    parallelFor(
        g->ny,
        [&](int from, int to) {
            for (int j = from; j < to; ++j)
                for (int i = 0; i < g->nx; ++i) {
                    const float lat = float(latOf(j, g->ny)), lon = float(lonOf(i, g->nx));
                    const vec3 at(std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon),
                                  std::sin(lat));
                    const float h = worldHeight(at, p.seed, key.second / 50.f);
                    const size_t n = size_t(j) * g->nx + i;
                    g->sea[n] = std::clamp(.5f - h * 25, 0.f, 1.f); // a soft coast, one cell wide
                    g->height[n] = std::max(h, 0.f) * 8000;
                }
        },
        4);
    made[key] = g;
    return g;
}

AirSetup airOf(const PlanetLook &p, double radiusKm, double gravity, double light, float &cloudy) {
    AirSetup a;
    cloudy = 0;
    // Only worlds with seas (kind 1). A thick haze hides everything below it, and a world without air has
    // no weather.
    if (p.kind < .9f || p.kind > 1.5f || p.airDensity <= 0 || p.haze > .3f) return a;
    a.radius = radiusKm * 1000;
    a.gravity = gravity;
    a.airDensity = std::max(p.airDensity, .05f);
    a.seed = p.seed;
    // The air of a world with seas works as a greenhouse: the Earth would be at 255 K without its air and
    // is at 288 K with it. groundTemperature() is the value for black ground without air: 279 K at 1 au.
    a.meanT = groundTemperature(light) + 9.5 * std::sqrt(a.airDensity);
    a.flux = 1361. / 4 * light;
    a.poleDrop = std::clamp(90 / (1 + a.airDensity), 5., 80.); // the Earth has 45 K
    a.ground = groundOf(p);
    double sea = 0, area = 0;
    for (int j = 0; j < a.ground->ny; ++j) {
        const double part = std::cos(latOf(j, a.ground->ny));
        for (int i = 0; i < a.ground->nx; ++i) sea += part * a.ground->seaAt(i, j);
        area += part * a.ground->nx;
    }
    a.water = sea / area;
    cloudy = 1;
    return a;
}

// ---- The textures ----------------------------------------------------------------------------

// Makes a texture for one map. The picture goes around the planet in longitude, thus the filter must
// repeat there; at the poles it must stop, or the north would mix with the south. With `layers` = 2 the
// texture holds two pictures of the same size one behind the other.
static GLuint makeMap(int nx, int ny, GLenum format, int layers = 0) {
    GLuint t = 0;
    glCreateTextures(layers ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D, 1, &t);
    if (layers)
        glTextureStorage3D(t, 1, format, nx, ny, layers);
    else
        glTextureStorage2D(t, 1, format, nx, ny);
    glTextureParameteri(t, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(t, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(t, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(t, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

// The block of noise, one for all planets. A thread works it out while the first weather grows. Until it
// is ready, the result is 0.
static GLuint grainTexture() {
    static GLuint t = 0;
    static std::future<std::vector<uint8_t>> work = std::async(std::launch::async, [] {
        workAlone();
        return cloudNoise(kGrain);
    });
    if (t || work.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return t;
    const std::vector<uint8_t> bytes = work.get();
    glCreateTextures(GL_TEXTURE_3D, 1, &t);
    glTextureStorage3D(t, 6, GL_RG8, kGrain, kGrain, kGrain); // 64, 32, ... 2: smaller copies for far away
    glTextureSubImage3D(t, 0, 0, 0, 0, kGrain, kGrain, kGrain, GL_RG, GL_UNSIGNED_BYTE, bytes.data());
    glGenerateTextureMipmap(t);
    glTextureParameteri(t, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(t, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    for (GLenum side : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R})
        glTextureParameteri(t, side, GL_REPEAT);
    return t;
}

// ---- The weather of each body ------------------------------------------------------------------

struct WeatherMaps::Slot {
    std::string name;
    std::unique_ptr<LiveWeather> live; // the weather on the screen
    std::unique_ptr<LiveWeather> next; // one that still grows, and that will take the place of `live`
    int version = 0;                   // the handles for which the newest of the two was built
    GLuint sky = 0, wind = 0;          // two layers each: the pictures before and after the present moment
    int width = 0, height = 0, wide = 0;
    double held[2] = {-1, -1};   // the times of the pictures in the layers. -1 = empty
    double seen = 0;             // the last real time at which the body was near
    double pace = kLive;         // seconds of weather for each second of real time, smoothed
    double round = 0;            // counts the rounds of the small shapes
    double swing = 1;            // see StarLight::swing
    double season = 0, flux = 0; // the season and the light to which the air is used by now
    double tilt = 0;             // the real tilt of the axis, radians
    float pixels = 0;
    float mix = 0;  // 0 = only the map of the body, 1 = only the model
    float want = 0; // where `mix` goes
    bool banded = false;

    ~Slot() {
        if (sky) glDeleteTextures(1, &sky);
        if (wind) glDeleteTextures(1, &wind);
    }
};

WeatherMaps::WeatherMaps() = default;
WeatherMaps::~WeatherMaps() = default; // the threads end when their objects go

void WeatherMaps::clear() {
    for (auto &s : slots) {
        retire(std::move(s->live));
        retire(std::move(s->next));
    }
    slots.clear();
}

void WeatherMaps::retire(std::unique_ptr<LiveWeather> w) {
    if (!w) return;
    w->stop();
    ending.push_back(std::move(w));
}

void WeatherMaps::drop(size_t index) {
    retire(std::move(slots[index]->live));
    retire(std::move(slots[index]->next));
    slots.erase(slots.begin() + index);
}

WeatherMaps::Slot *WeatherMaps::find(const std::string &name) {
    for (auto &s : slots)
        if (s->name == name) return s.get();
    return nullptr;
}

// What the five levels of the picture quality mean for the weather. Each step up adds one thing, thus each
// step down saves work:
//   0 Lowest   a picture of 256 x 128 pixels, and soft small shapes
//   1 Low      + relief and shadow of the small shapes, longer streaks of ice, lightning
//   2 Medium   + a picture of 512 x 256 pixels
//   3 High     + shapes that are seven times smaller, when the camera is near
//   4 Highest  the same as High
static int fineOf(int level) { return level >= 2 ? 4 : 2; } // see Weather::reset()

static int workOf(int level) { return level >= 3 ? 2 : level >= 1 ? 1 : 0; } // see uWork in planet.frag

void WeatherMaps::setLevel(int l) {
    if (l == level) return;
    level = l;
    for (auto &s : slots)
        for (LiveWeather *w : {s->live.get(), s->next.get()})
            if (w) w->refine(fineOf(level));
}

bool WeatherMaps::building() const {
    if (settle > 0 || !(tweak == was)) return !slots.empty(); // a handle has moved, the new start comes soon
    for (auto &s : slots)
        if (clock - s->seen < .5 && (s->next || !s->live || std::fabs(s->mix - s->want) > .001f)) return true;
    return false;
}

WeatherMaps::Shown WeatherMaps::shown() const {
    Shown r;
    const Slot *best = nullptr;
    for (auto &s : slots)
        if (clock - s->seen < .5 && (!best || s->pixels > best->pixels)) best = s.get();
    if (!best) return r;
    r.name = best->name;
    r.tilt = best->tilt * 180 / k::pi;
    r.banded = best->banded;
    r.ready = best->live && best->live->ready();
    if (r.ready) {
        const WeatherPicture &p = best->live->to();
        r.width = p.width;
        r.height = p.height;
        r.report = p.report;
    }
    return r;
}

// Starts a thread with the air of this planet and with the handles of the user.
std::unique_ptr<LiveWeather> WeatherMaps::make(Slot &s, const AirSetup &air, const StarLight &star) const {
    AirSetup set = air;
    set.tilt = s.tilt;
    set.meanT = std::clamp(set.meanT + tweak.warmth, 60., 900.);
    set.poleDrop = std::clamp(set.poleDrop * tweak.poleDrop, 0., 300.);
    set.water = std::clamp(set.water * tweak.water, 0., 1.);
    set.airDensity = std::clamp(set.airDensity * tweak.thickness, .02, 60.);
    set.spin *= tweak.spin;
    s.version = version;
    s.season = star.season;
    s.flux = star.flux;
    return std::make_unique<LiveWeather>(set, star, fineOf(level));
}

bool WeatherMaps::wants(const std::string &name, float pixels) { return pixels >= kWake || find(name); }

void WeatherMaps::apply(PlanetLook &p, const std::string &name, const AirSetup &air, float cloudy,
                        float pixels, double seconds, double wall, const StarLight &star) {
    // Threads that were told to end, and that have ended by now.
    std::erase_if(ending, [](auto &w) { return w->ended(); });
    clock = wall;
    if (cloudy <= 0) return;
    Slot *s = find(name);
    const bool near_ = pixels >= kWake;
    if (!near_ && (!s || s->mix <= 0)) { // too far away: this body needs no weather
        if (!s) return;
        s->want = 0;
        if (wall - s->seen > kKeep)
            for (size_t i = 0; i < slots.size(); ++i)
                if (slots[i].get() == s) {
                    drop(i); // `s` does not exist after this line
                    break;
                }
        return;
    }
    if (!s) {
        if (slots.size() >= kMost) { // give the place of the body that was near longest ago to this one
            size_t old = 0;
            for (size_t i = 1; i < slots.size(); ++i)
                if (slots[i]->seen < slots[old]->seen) old = i;
            if (wall - slots[old]->seen < .5) return; // all of them are still on the screen
            drop(old);
        }
        slots.push_back(std::make_unique<Slot>());
        s = slots.back().get();
        s->name = name;
        s->seen = wall;
    }
    const double real = std::clamp(wall - s->seen, 0., .25);
    s->seen = wall;
    s->pixels = pixels;
    s->banded = air.banded;
    s->tilt = star.tilt;

    // 1. The clock. The weather runs with the simulation, but never slower than kLive.
    const double simulated = real > 0 ? std::max(0., seconds) / real : 0;
    const double pace = std::clamp(std::max(simulated, kLive) * tweak.pace, 0., LiveWeather::kMostPace);
    const double calm = 1 - std::exp(-real * 3);
    s->pace += (pace - s->pace) * calm;
    // When the weather runs faster than the date, or the date faster than the weather, the star does not
    // rise and set in step with the air. The ground then feels the mean of the day.
    const double ratio = simulated / std::max(pace, 1.);
    s->swing += (std::clamp(std::min(ratio, 1 / std::max(ratio, 1e-6)), 0., 1.) - s->swing) * calm;

    // 2. The star, with the handles of the user.
    StarLight sun = star;
    sun.flux *= tweak.light;
    if (tweak.tilt >= 0) sun.tilt = tweak.tilt * k::pi / 180;
    sun.swing = s->swing;
    sun = sun.after(0, 0); // works out the latitude below the star again

    // 3. A new start. The model takes the size of the air, the speed of the rotation and the days before
    //    the first picture at its start, thus a change of a handle needs a new one. It grows beside the
    //    old one, which stays on the screen. While a slider moves, nothing happens.
    if (!(tweak == was)) {
        Tweak a = tweak, b = was;
        a.pace = b.pace = 1; // the speed of the clock needs no new start
        if (!(a == b)) settle = wall + kSettle;
        was = tweak;
    } else if (settle > 0 && wall >= settle) {
        settle = 0;
        ++version;
    }
    // The air follows the season with a delay of about three weeks. The user can move the date by half a
    // year in one second, and then the air would still have its winter in July. A fast clock is no reason
    // for a new start: it would never end.
    const double lag = std::remainder(sun.season - s->season, 2 * k::pi),
                 used = 1 - std::exp(-real * s->pace / (20 * k::day));
    const bool late =
        !air.banded && std::fabs(seconds) <= real * k::day &&
        ((std::fabs(lag) > .6 && sun.tilt > .05) || std::fabs(sun.flux - s->flux) > .05 * sun.flux);
    if (s->live && !late) {
        s->season += lag * used;
        s->flux += (sun.flux - s->flux) * used;
    }
    if (s->next && s->version != version) retire(std::move(s->next)); // the user changed something again
    if (!s->next && (!s->live || s->version != version || late)) s->next = make(*s, air, sun);

    // 4. The fade. A new weather comes when the old one has faded out.
    const GLuint grain = grainTexture();
    if (s->next) {
        s->next->advance(0, s->pace, sun);
        if (s->next->ready() && grain && s->mix <= 0) {
            retire(std::move(s->live));
            s->live = std::move(s->next);
            s->held[0] = s->held[1] = -1;
        }
    }
    const bool waits = s->next && s->next->ready();
    s->want = s->live && !waits ? std::clamp((pixels - kNear) / (kFull - kNear), 0.f, 1.f) : 0.f;
    s->mix += std::clamp(s->want - s->mix, -float(real * kFade), float(real * kFade));
    if (!s->live) return;
    s->live->advance(real, s->pace, sun);
    if (s->mix <= 0 || !s->live->ready()) return;

    // 5. The picture.
    s->round += real / std::clamp(kGrainTime / std::max(s->pace, 1.), 1.5, 60.);
    p.cloudMix = s->mix;
    p.cloudGrain = grain;
    p.simBands = air.banded;
    p.cloudPerMetre = float(1. / std::max(air.radius, 1.));
    p.cloudWork = workOf(level);
    if (!air.banded) p.clouds = std::max(p.clouds, cloudy * s->mix);
    send(*s, p);
}

void WeatherMaps::send(Slot &s, PlanetLook &p) {
    const WeatherPicture &b = s.live->to();
    // After a change of the quality the two pictures have different sizes. Then the new one stands for both.
    const WeatherPicture &a = s.live->from().width == b.width ? s.live->from() : b;
    if (s.width != b.width || s.height != b.height || s.wide != b.wide) {
        if (s.sky) glDeleteTextures(1, &s.sky);
        if (s.wind) glDeleteTextures(1, &s.wind);
        s.width = b.width;
        s.height = b.height;
        s.wide = b.wide;
        s.sky = makeMap(b.width, b.height, GL_RGBA8, 2);
        s.wind = b.wide ? makeMap(b.wide, b.high, GL_RGBA8, 2) : 0;
        s.held[0] = s.held[1] = -1;
    }
    // Sends a picture to the GPU, but only when no layer holds it yet. `other` is the time of the second
    // picture, whose layer must stay. The result is the number of the layer.
    auto put = [&](const WeatherPicture &w, double other) {
        for (int l = 0; l < 2; ++l)
            if (s.held[l] == w.time) return l;
        const int l = s.held[0] == other ? 1 : 0;
        glTextureSubImage3D(s.sky, 0, 0, 0, l, w.width, w.height, 1, GL_RGBA, GL_UNSIGNED_BYTE, w.sky.data());
        if (s.wind)
            glTextureSubImage3D(s.wind, 0, 0, 0, l, w.wide, w.high, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                                w.winds.data());
        s.held[l] = w.time;
        return l;
    };
    const int first = put(a, b.time), second = put(b, a.time);
    const double now = s.live->shown();
    const float blend = first == second ? 0.f : s.live->blend();
    p.cloudSim = s.sky;
    p.cloudWind = s.wind;
    p.cloudTime = vec4(blend, float(now - a.time), float(b.time - now), float(first));

    // The small shapes travel with the wind. A pattern that follows a wind for ever would be pulled into
    // threads. Therefore the shader reads it two times: each reading starts three hours of weather before
    // its own middle and ends three hours after it, and it is invisible when it starts again. This is a
    // "flow map" (Neyret, 2003).
    const double whole = std::floor(s.round), part = s.round - whole; // 0 to 1
    const double late = part + .5 - (part >= .5 ? 1 : 0); // the second reading, half a round later
    const double hours = std::clamp(kGrainTime / std::max(s.pace, 1.), 1.5, 60.) * s.pace; // of one round, s
    p.cloudFlow =
        vec4(float((part - .5) * hours), float((late - .5) * hours), float(1 - std::fabs(2 * part - 1)),
             float(std::clamp(1 / (kGrainWide * p.cloudPerMetre), 2., 24.)));
    // Each round reads another place of the noise, thus no shape comes back.
    auto place = [](double n) { return float(n * .618034 - std::floor(n * .618034)); };
    p.cloudShift2 = vec2(place(whole), place(std::floor(s.round + .5) + 37));

    // The hurricanes of both pictures. One that is only in the first picture dies, and one that is only in
    // the second picture is born.
    p.cyclones = 0;
    auto add = [&](const Cyclone &c, double lon, double lat, double wind) {
        if (p.cyclones == 6 || wind < 13) return;
        const double side = lat > 0 ? 1 : -1, strength = std::clamp((wind - 13) / 25, 0., 1.);
        const int n = p.cyclones++;
        p.cyclone[n] = vec4(std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat),
                            c.size * p.cloudPerMetre);
        // The arms go round in 14 hours. The eye opens above 33 m/s, and it is about 45 km wide.
        p.cycloneNow[n] = vec4(strength, side * 2 * k::pi / (14 * 3600.), side * 2.,
                               std::clamp((wind - 33) / 10, 0., 1.) * 24e3 * p.cloudPerMetre);
    };
    for (const Cyclone &c : b.storms) {
        const Cyclone *old = &c;
        double born = blend;
        for (const Cyclone &o : a.storms)
            if (o.id == c.id) {
                old = &o;
                born = 1;
            }
        const double turn = std::remainder(c.lon - old->lon, 2 * k::pi);
        add(c, old->lon + turn * blend, glm::mix(old->lat, c.lat, double(blend)),
            glm::mix(old->wind, c.wind, double(blend)) * born);
    }
    for (const Cyclone &o : a.storms)
        if (std::none_of(b.storms.begin(), b.storms.end(), [&](const Cyclone &c) { return c.id == o.id; }))
            add(o, o.lon, o.lat, o.wind * (1 - blend));
}

// ---- The star ------------------------------------------------------------------------------

StarPlasma::~StarPlasma() {
    if (tex) glDeleteTextures(1, &tex);
}

GLuint StarPlasma::map(double temperature, double spinDays, float pixels, double seconds,
                       float &strength) {
    strength = 0;
    if (pixels < kStarNear) {
        mix = 0;
        return 0;
    }
    if (!tex || std::fabs(temperature - temp) > 1) {
        // A cool star has spots and cells, a hot one has neither: above about 7500 K the surface of a
        // star carries no convection. The model runs for both; the shader decides what it shows.
        if (!tex) {
            model.reset({6.957e8, temperature, spinDays, 1}, 128, 64);
            tex = makeMap(model.width(), model.height(), GL_RG8);
        }
        temp = temperature;
    }
    model.step(seconds, 4);
    glTextureSubImage2D(tex, 0, 0, 0, model.width(), model.height(), GL_RG, GL_UNSIGNED_BYTE,
                        model.image().data());
    mix += std::clamp(std::clamp((pixels - kStarNear) / (kStarFull - kStarNear), 0.f, 1.f) - mix, -.04f,
                      .04f);
    strength = mix;
    return tex;
}
} // namespace qc
