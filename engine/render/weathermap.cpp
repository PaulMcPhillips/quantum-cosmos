#include "weathermap.h"
#include "../core/constants.h"
#include <algorithm>

namespace qc {

// The weather starts when the body covers this many pixels and is at full strength at twice as many.
// Below the first number the cloud of the map is enough: one cloud is then smaller than one pixel.
// The model starts to run at kWake, but the cloud only begins to show at kNear: the air of the
// planet then already moves when a person first sees it.
static constexpr float kWake = 70, kNear = 170, kFull = 340;
static constexpr float kStarNear = 90, kStarFull = 260;

// Weather seconds for each second of real time, when the simulation itself is slower than this.
static constexpr double kLive = 900;

// Seconds the controls of the weather must stand still before the models are built again.
static constexpr double kSettle = .4;
static constexpr double kKeep = 6;  // seconds that a model stays after the body leaves the screen
static constexpr double kPace = .05; // the model runs at most this often, in seconds of real time

AirSetup airOf(const PlanetLook &p, double radiusKm, double spin) {
    AirSetup a;
    a.radius = radiusKm * 1000;
    a.spin = spin;
    a.gravity = 9.81;
    a.meanT = std::max(double(p.heat > 0 ? p.heat : 255), 40.);
    a.airDensity = std::max(p.airDensity, .05f);
    a.seed = p.seed;
    a.banded = p.kind > 1.5f;
    if (a.banded) {
        a.gasConstant = 3700;
        a.poleDrop = 3;
        a.jetSpeed = 60;
    } else {
        a.poleDrop = std::clamp(60 / (1 + a.airDensity), 3., 80.);
        a.water = p.kind > .9f ? .8 : 0; // kind 1 = a world with seas
        // A world that the player made needs a ground of its own: its seas feed the clouds and its
        // mountains make the rain. The name of the cache is the seed, thus two worlds with the same
        // seed share one map and a new world builds its own.
        a.ground = groundFor("made" + std::to_string(int(p.seed * 1000)), a, 2000 + p.seed * 4000);
    }
    return a;
}

// ---- The textures ----------------------------------------------------------------------------

// Makes a texture for one map. The picture goes around the planet in longitude, thus the filter must
// repeat there; at the poles it must stop, or the north would mix with the south.
static GLuint makeMap(int nx, int ny, GLenum format) {
    GLuint t = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &t);
    glTextureStorage2D(t, 1, format, nx, ny);
    glTextureParameteri(t, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(t, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(t, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(t, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

WeatherMaps::~WeatherMaps() { clear(); }

void WeatherMaps::clear() {
    for (auto &s : slots)
        if (s->tex) glDeleteTextures(1, &s->tex);
    slots.clear();
}

WeatherMaps::Slot *WeatherMaps::find(const std::string &name, const AirSetup &air, double wall) {
    for (auto &s : slots)
        if (s->name == name) return s.get();
    // Three models at the same time are enough: the camera cannot be near more bodies than that.
    if (slots.size() >= 3) {
        auto oldest = std::min_element(slots.begin(), slots.end(),
                                       [](auto &a, auto &b) { return a->seen < b->seen; });
        if (wall - (*oldest)->seen < kKeep) return nullptr; // all three are still in use
        if ((*oldest)->tex) glDeleteTextures(1, &(*oldest)->tex);
        slots.erase(oldest);
    }
    slots.push_back(std::make_unique<Slot>());
    Slot *s = slots.back().get();
    s->name = name;
    s->model.setDetail(detail);
    s->model.reset(air, grid, grid / 2);
    // Four channels, because the picture carries four numbers: the depth of the water cloud, the
    // depth of the ice cloud above it, how much of the cell is covered, and the wind. See
    // Weather::paintFine.
    s->tex = makeMap(s->model.width(), s->model.height(), GL_RGBA8);
    return s;
}

void WeatherMaps::apply(PlanetLook &p, const std::string &name, const AirSetup &air, float cloudy,
                        float pixels, double seconds, double wall, double sunLon, double sunLat,
                        double year) {
    if (cloudy <= 0) return;
    if (pixels < kWake) { // too far away: give the place to a body that is near
        for (size_t i = 0; i < slots.size(); ++i)
            if (slots[i]->name == name && wall - slots[i]->seen > kKeep) {
                if (slots[i]->tex) glDeleteTextures(1, &slots[i]->tex);
                slots.erase(slots.begin() + i);
                break;
            }
        return;
    }
    // The handles the user holds. A change throws the models away, because the size of the air, the
    // speed of its jet and the number of its bands are all worked out once, at the start, and so are
    // the nine days of weather that run before the first picture.
    //
    // Rebuilding costs about half a second, thus it must not happen while a slider is being dragged:
    // the model waits until the handles have stood still for a moment, and only then builds again.
    if (!(tweak == was)) {
        was = tweak;
        settle = wall + kSettle;
    } else if (settle > 0 && wall >= settle) {
        settle = 0;
        clear();
    }
    AirSetup set = air;
    set.meanT = std::clamp(set.meanT + tweak.warmth, 60., 900.);
    set.poleDrop = std::clamp(set.poleDrop * tweak.poleDrop, 0., 300.);
    set.water = std::clamp(set.water * tweak.water, 0., 1.);
    set.airDensity = std::clamp(set.airDensity * tweak.thickness, .02, 60.);
    set.spin *= tweak.spin;

    Slot *s = find(name, set, wall);
    if (!s) return;
    s->seen = wall;
    // The weather keeps its own clock.
    //
    // A person who stops the simulation, or who watches it at an hour to the second, still wants to
    // see the cloud form and drift: it is what makes the planet feel alive. So the air is given at
    // least kLive seconds of its own for each second of real time. Fifteen minutes to the second is
    // slow enough that nothing jumps and fast enough that a mass grows and fades while you watch.
    // When the simulation itself runs faster than that, its own clock wins and the air keeps up.
    const double real = std::clamp(wall - s->wallWas, 0., .25);
    s->wallWas = wall;
    s->pending += std::max(seconds, real * kLive) * std::clamp(tweak.pace, 0., 400.);
    // The model runs at most twenty times in each second. More steps would cost time and change
    // nothing that a person can see, because the cloud moves slowly.
    if (wall - s->step >= kPace) {
        s->model.step(s->pending, sunLon, sunLat, 2, year);
        s->pending = 0;
        s->step = wall;
        glTextureSubImage2D(s->tex, 0, 0, 0, s->model.width(), s->model.height(), GL_RGBA,
                            GL_UNSIGNED_BYTE, s->model.image().data());
    }
    // The model comes in slowly while the camera approaches, thus the cloud of the map does not jump
    // to the cloud of the model.
    const float want = std::clamp((pixels - kNear) / (kFull - kNear), 0.f, 1.f);
    s->mix += std::clamp(want - s->mix, -.03f, .03f); // at most three parts in a hundred in each frame
    p.cloudSim = s->tex;
    p.cloudMix = s->mix;
    p.cloudAge = float(s->model.age());
    p.cloudPerMetre = float(1. / std::max(air.radius, 1.));
    p.simBands = set.banded;
    if (!set.banded) p.clouds = std::max(p.clouds, cloudy * s->mix);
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
