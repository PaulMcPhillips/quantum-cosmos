#include "weathermap.h"
#include "../../third_party/stb_image.h"
#include "../core/constants.h"
#include "../core/util.h"
#include "../physics/cloudshapes.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <thread>

namespace qc {

// The range of zoom, as the radius of the planet on the screen in pixels. The thread starts at kWake. It
// needs 3 to 5 seconds, and most of the time the camera needs longer to come nearer. From kNear to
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

// The small shapes of the clouds (see physics/cloudshapes.h), one table for all planets.
//
// A thread reads the photo and works the table out while the first weather grows; both need about three
// seconds. Then the table goes to the graphics card in slices, one in each frame, because 33 million pixels
// at once would stop the picture for a moment.
//
// The thread is a std::thread of its own and not std::async: Windows uses the threads of std::async again for
// other jobs, and these jobs would keep the low priority that workAlone() gives.
//
// The table is a static object, thus it ends after main(). When the user closes the program in the first
// seconds, the window goes at once, and the thread then needs up to a second to end. It must not use another
// static object that frees memory at the end, because that object can be gone already.
class ShapeTable {
public:
    ShapeTable()
        : worker([this] {
              workAlone();
              // The map pack holds the full photo. A smaller copy comes with every program, thus the clouds
              // have their shapes also without the map pack.
              for (const char *file : {"assets/textures/8k_earth_clouds.jpg", "data/earth_clouds.jpg"}) {
                  int w = 0, h = 0, channels = 0;
                  uint8_t *photo = shapes.width || stop
                                       ? nullptr
                                       : stbi_load(findPath(file).c_str(), &w, &h, &channels, 1);
                  if (!photo) continue;
                  shapes = cloudShapes(photo, w, h, 700, &stop);
                  stbi_image_free(photo);
              }
              done = true;
          }) {}

    ~ShapeTable() { // the program ends
        stop = true;
        worker.join();
    }

    // The texture, or 0 while it is not complete. Each call sends one slice.
    GLuint texture() {
        if (complete || !done) return complete ? tex : 0;
        if (!tex) {
            if (!shapes.width) { // there is no photo. One pixel with the share 1 spreads all water evenly
                shapes.width = shapes.height = 1;
                shapes.root = {uint8_t(std::lround(255 / std::cbrt(kShareMost)))};
            }
            glCreateTextures(GL_TEXTURE_2D, 1, &tex);
            glTextureStorage2D(tex, 1 + int(std::log2(shapes.width)), GL_R8, shapes.width, shapes.height);
            // The smaller copies and the filter for long, thin areas keep the cloud calm at the edge of the
            // planet.
            glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTextureParameterf(tex, GL_TEXTURE_MAX_ANISOTROPY, 8);
        }
        const int count = std::min(256, shapes.height - rows);
        glTextureSubImage2D(tex, 0, 0, rows, shapes.width, count, GL_RED, GL_UNSIGNED_BYTE,
                            &shapes.root[size_t(rows) * shapes.width]);
        rows += count;
        if (rows < shapes.height) return 0;
        glGenerateTextureMipmap(tex);
        shapes = {}; // the graphics card holds the numbers now
        complete = true;
        return tex;
    }

private:
    CloudShapes shapes; // the thread writes it, and after `done` only the thread of the picture reads it
    std::atomic<bool> stop{false}, done{false};
    GLuint tex = 0;
    int rows = 0; // rows that the graphics card has already
    bool complete = false;
    std::thread worker; // the last one, thus all others exist when it starts
};

// ---- The weather of each body ------------------------------------------------------------------

struct WeatherMaps::Slot {
    std::string name;
    int made = 0;                      // the number of an object that the player made, 0 = a real body
    std::unique_ptr<LiveWeather> live; // the weather on the screen
    std::unique_ptr<LiveWeather> next; // one that still grows, and that will take the place of `live`
    int version = 0;                   // the handles for which the newest of the two was built
    GLuint sky = 0, wind = 0;          // two layers each: the pictures before and after the present moment
    int width = 0, height = 0, wide = 0;
    double held[2] = {-1, -1};   // the times of the pictures in the layers. -1 = empty
    GLuint ink = 0;              // the maps of the ink, and the newest one a second time
    int inkWide = 0;
    std::shared_ptr<const InkSheet> inkHeld[InkMaps::kMaps + 1]; // the map in each layer
    double seen = 0;             // the clock when the body was near for the last time
    double pace = kLive;         // seconds of weather for each second of real time, smoothed
    double swing = 1;            // see StarLight::swing
    double season = 0, flux = 0; // the season and the light to which the air is used by now
    double lastSeason = 0, lastFlux = 0; // the ones of the star at the last picture
    double gravity = 0;                  // the gravity at the surface with which the model started, m/s^2
    double tilt = 0;             // the real tilt of the axis, radians
    float pixels = 0;
    float mix = 0;  // 0 = only the map of the body, 1 = only the model
    float want = 0; // where `mix` goes
    bool banded = false;

    ~Slot() {
        for (GLuint t : {sky, wind, ink})
            if (t) glDeleteTextures(1, &t);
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

WeatherMaps::Slot *WeatherMaps::find(const std::string &name, int made) {
    for (auto &s : slots)
        if (s->name == name && s->made == made) return s.get();
    return nullptr;
}

// What the five levels of the picture quality mean for the weather. Each step up adds one thing, thus each
// step down saves work:
//   0 Lowest   a picture of 256 x 128 pixels, and the shapes of the photo that flow with the air
//   1 Low      + relief and shadow of the clouds, and lightning
//   2 Medium   + a picture of 512 x 256 pixels, thus smaller eddies too
//   3 High     + single heaps, about 10 to 1 km wide, when the camera is near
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
    for (auto &s : slots) {
        if (clock - s->seen >= .5) continue;            // not on the screen
        if (settle > 0 || !(tweak == was)) return true; // a handle has moved, the new start comes soon
        if (s->next || !s->live || std::fabs(s->mix - s->want) > .001f) return true;
    }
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

AirSetup WeatherMaps::changed(AirSetup air) const {
    air.meanT = std::clamp(air.meanT + tweak.warmth, 60., 900.);
    air.poleDrop = std::clamp(air.poleDrop * tweak.poleDrop, 0., 300.);
    air.water = std::clamp(air.water * tweak.water, 0., 1.);
    air.airDensity = std::clamp(air.airDensity * tweak.thickness, .02, 60.);
    air.spin *= tweak.spin;
    return air;
}

StarLight WeatherMaps::changed(StarLight star) const {
    star.flux *= tweak.light;
    star.others *= tweak.light;
    if (tweak.tilt >= 0) star.tilt = tweak.tilt * k::pi / 180;
    return star;
}

// Starts a thread with the air of this planet and with the handles of the user.
std::unique_ptr<LiveWeather> WeatherMaps::make(Slot &s, const AirSetup &air, const StarLight &star) const {
    AirSetup set = changed(air);
    // `poleDrop` belongs to a tilt. For a real planet both are measured. A made planet has the value that
    // belongs to the tilt of the Earth, with which AirSetup starts.
    if (!s.made) set.tilt = s.tilt;
    s.version = version;
    s.season = star.season;
    s.flux = star.flux;
    s.gravity = air.gravity;
    return std::make_unique<LiveWeather>(set, star, fineOf(level));
}

void WeatherMaps::tick(double wall) {
    // The clock counts only while this scene is on the screen. When the user comes back from another scene,
    // the weather goes on where it was.
    clock += std::clamp(wall - last, 0., .25);
    last = wall;
    // Threads that were told to end, and that have ended by now.
    std::erase_if(ending, [](auto &w) { return w->ended(); });
    for (size_t i = slots.size(); i-- > 0;)
        if (clock - slots[i]->seen > kKeep) drop(i); // too far away since some seconds
}

bool WeatherMaps::wants(const std::string &name, int made, float pixels) {
    return pixels >= kWake || find(name, made);
}

void WeatherMaps::apply(PlanetLook &p, const std::string &name, int made, const AirSetup &air, float cloudy,
                        float pixels, double seconds, const StarLight &star) {
    if (cloudy <= 0) return;
    Slot *s = find(name, made);
    if (pixels < kWake && (!s || s->mix <= 0)) { // too far away: this body needs no weather
        if (s) s->want = 0;
        return;
    }
    if (!s) {
        if (slots.size() >= kMost) { // give the place of the body that was near longest ago to this one
            size_t old = 0;
            for (size_t i = 1; i < slots.size(); ++i)
                if (slots[i]->seen < slots[old]->seen) old = i;
            if (clock - slots[old]->seen < .5) return; // all of them are still on the screen
            drop(old);
        }
        slots.push_back(std::make_unique<Slot>());
        s = slots.back().get();
        s->name = name;
        s->made = made;
        s->seen = clock;
    }
    const double real = std::clamp(clock - s->seen, 0., .25); // since the last picture
    s->seen = clock;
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
    StarLight sun = changed(star);
    sun.swing = s->swing;
    sun = sun.after(0, 0); // works out the latitude below the star again

    // 3. A new start. The model takes the size of the air, the speed of the rotation and the days before
    //    the first picture at its start, thus a change of a handle needs a new one. It grows beside the
    //    old one, which stays on the screen. While a slider moves, nothing happens.
    if (!(tweak == was)) {
        Tweak a = tweak, b = was;
        a.pace = b.pace = 1; // the speed of the clock needs no new start
        if (!(a == b)) settle = clock + kSettle;
        was = tweak;
    } else if (settle > 0 && clock >= settle) {
        settle = 0;
        ++version;
    }
    // The air follows the season with a delay of about three weeks. The user can move the date by half a
    // year in one second, and then the air would still have its winter in July. Only such a jump counts. When
    // the season or the light changes slowly, the weather goes along: a year goes by, or a planet leaves its
    // star. A new start would not help there, because the next one would have to come soon after it. A clock
    // that is too fast for the weather is no reason for a new start either: it would never end. The handle
    // for the sunlight changes `flux` while the user moves it, thus the program waits until the handle stands
    // still (settle).
    const double turned = std::remainder(sun.season - s->lastSeason, 2 * k::pi),
                 brighter = sun.flux - s->lastFlux;
    if (std::fabs(seconds) <= real * LiveWeather::kMostPace) {
        if (std::fabs(turned) < real) s->season += turned; // less than one radian in each second
        if (std::fabs(brighter) < .1 * real * sun.flux)
            s->flux += brighter; // less than a tenth in each second
    }
    s->lastSeason = sun.season;
    s->lastFlux = sun.flux;
    const double lag = std::remainder(sun.season - s->season, 2 * k::pi),
                 used = 1 - std::exp(-real * s->pace / (20 * k::day));
    const bool late = settle <= 0 && std::fabs(seconds) <= real * LiveWeather::kMostPace &&
                      (std::fabs(air.gravity - s->gravity) > .05 * air.gravity ||
                       (!air.banded && ((std::fabs(lag) > .6 && sun.tilt > .05) ||
                                        std::fabs(sun.flux - s->flux) > .05 * sun.flux)));
    if (s->live && !late) {
        s->season += lag * used;
        s->flux += (sun.flux - s->flux) * used;
    }
    // The user changed something again while the new weather still grows: it would come too late, thus it
    // ends.
    if (s->next && (s->version != version || late)) retire(std::move(s->next));
    if (!s->next && (!s->live || s->version != version || late)) s->next = make(*s, air, sun);

    // 4. The fade. A new weather comes when the old one has faded out.
    static ShapeTable table; // its thread starts here, together with the first weather
    const GLuint shapes = table.texture();
    if (s->next) {
        s->next->advance(0, s->pace, sun);
        if (s->next->ready() && shapes && s->mix <= 0) {
            retire(std::move(s->live));
            s->live = std::move(s->next);
            s->held[0] = s->held[1] = -1;
        }
    }
    const bool waits = s->next && s->next->ready() && shapes;
    s->want = s->live && !waits ? std::clamp((pixels - kNear) / (kFull - kNear), 0.f, 1.f) : 0.f;
    s->mix += std::clamp(s->want - s->mix, -float(real * kFade), float(real * kFade));
    if (!s->live) return;
    s->live->advance(real, s->pace, sun);
    if (s->mix <= 0 || !s->live->ready()) return;

    // 5. The picture.
    p.cloudMix = s->mix;
    p.cloudShapes = shapes;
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

    // The maps of the ink, see physics/ink.h. The newest map changes with each picture, thus the GPU needs it
    // as it was in both of them. The older ones never change again.
    p.inkMaps = int(std::min<size_t>(b.ink.chain.size(), InkMaps::kMaps));
    p.cloudInk = 0;
    if (p.inkMaps) {
        const InkPicture::Link &top = b.ink.chain[0];
        std::shared_ptr<const InkSheet> old;
        if (&a != &b && !a.ink.chain.empty() && a.ink.chain[0].sheet->id == top.sheet->id)
            old = a.ink.chain[0].sheet;
        if (s.inkWide != top.sheet->width) {
            if (s.ink) glDeleteTextures(1, &s.ink);
            s.inkWide = top.sheet->width;
            s.ink = makeMap(top.sheet->width, top.sheet->height, GL_RGBA16_SNORM, InkMaps::kMaps + 1);
            for (auto &h : s.inkHeld) h.reset();
        }
        // The layer of a map. A map that no layer holds yet goes into one that this moment does not need.
        auto needed = [&](const std::shared_ptr<const InkSheet> &q) {
            if (q == old) return true;
            for (int n = 0; n < p.inkMaps; ++n)
                if (b.ink.chain[n].sheet == q) return true;
            return false;
        };
        auto layerOf = [&](const std::shared_ptr<const InkSheet> &q) {
            for (int l = 0; l <= InkMaps::kMaps; ++l)
                if (s.inkHeld[l] == q) return float(l);
            int l = 0;
            while (l < InkMaps::kMaps && s.inkHeld[l] && needed(s.inkHeld[l])) ++l;
            glTextureSubImage3D(s.ink, 0, 0, 0, l, q->width, q->height, 1, GL_RGBA, GL_SHORT, q->way.data());
            s.inkHeld[l] = q;
            return float(l);
        };
        p.cloudInk = s.ink;
        p.inkFrom = old ? layerOf(old) : -1.f;
        // A map that started between the two pictures held at its start the place of each cell itself.
        const double born = b.time - top.age;
        p.inkTime = vec3(float(now - (old ? a.time : born)), float(b.time - now), &a == &b ? 1.f : blend);
        // The list in PlanetLook and the one in shaders/planet.frag must have a place for each map.
        static_assert(std::extent_v<decltype(PlanetLook::inkMap)> >= InkMaps::kMaps);
        for (int n = 0; n < p.inkMaps; ++n) {
            const InkPicture::Link &link = b.ink.chain[n];
            const InkMaps::Photo photo = InkMaps::photoOf(link.sheet->id);
            p.inkMap[n] = vec4(float((link.age - (b.time - now)) / 3600), photo.shift, photo.flip ? 1.f : 0.f,
                               layerOf(link.sheet));
        }
    }

    // The hurricanes of both pictures. One that is only in the first picture dies, and one that is only in
    // the second picture is born.
    static_assert(PlanetLook::kCyclones >= Atmosphere::kMostCyclones + 2); // two can die in one step
    p.cyclones = 0;
    p.shieldOut = float(Atmosphere::kShieldOut);
    auto add = [&](const Cyclone &c, double lon, double lat, double wind) {
        if (p.cyclones == PlanetLook::kCyclones || wind < 13) return;
        Cyclone now_ = c;
        now_.wind = wind;
        const int n = p.cyclones++;
        p.cyclone[n] = vec4(std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat),
                            c.size * p.cloudPerMetre);
        // The eye opens above 33 m/s, and it is about 45 km wide.
        p.cycloneNow[n] = vec4(now_.strength(), Atmosphere::shieldTurn(wind),
                               Atmosphere::kShieldWide * c.size * p.cloudPerMetre,
                               std::clamp((wind - 33) / 10, 0., 1.) * 24e3 * p.cloudPerMetre);
        const dvec3 east(-std::sin(lon), std::cos(lon), 0),
            north(-std::sin(lat) * std::cos(lon), -std::sin(lat) * std::sin(lon), std::cos(lat));
        p.cycloneWay[n] = vec4((c.east * east + c.north * north) * double(p.cloudPerMetre), 0);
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
