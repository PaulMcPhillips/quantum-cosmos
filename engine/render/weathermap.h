// The bridge between the weather model (engine/physics/weather.h) and the GPU. It runs the model only
// for a body that is large on the screen, and it keeps the result in a texture that the shaders read.
#pragma once
#include "../physics/weather.h"
#include "planet.h"

namespace qc {

// The air of a world that the player made, from the numbers that the planet shader already has.
AirSetup airOf(const PlanetLook &p, double radiusKm, double spin);

// Runs the weather of the bodies that are near and keeps one texture for each of them. A scene holds
// one of these. Bodies that leave the screen lose their place again after a short time.
class WeatherMaps {
public:
    ~WeatherMaps();

    // Runs the air of this body and fills p.cloudSim and p.cloudMix. `pixels` is the size of the body
    // on the screen, `seconds` the simulated time since the last frame, `wall` the real time in
    // seconds. (sunLon, sunLat) is the point above which the star stands, in the axes of the body.
    void apply(PlanetLook &p, const std::string &name, const AirSetup &air, float cloudy, float pixels,
               double seconds, double wall, double sunLon, double sunLat);

    // Forgets every body. A scene calls this when it changes the system or jumps in time.
    void clear();

    int running() const { return int(slots.size()); } // how many models run now

private:
    struct Slot {
        std::string name;
        Weather model;
        GLuint tex = 0;
        double seen = 0;    // the last real time at which the body was near
        double step = 0;    // the last real time at which the model ran
        double pending = 0; // simulated seconds that the model has not used yet
        float mix = 0;   // 0 = only the map of the body, 1 = only the model
    };

    Slot *find(const std::string &name, const AirSetup &air, double wall);
    std::vector<std::unique_ptr<Slot>> slots;
};

// The surface of the star that the camera looks at. One is enough: the scenes show one star from near
// at a time. The field does not depend on the star, thus a second star can use the same picture.
class StarPlasma {
public:
    ~StarPlasma();
    // Gives the texture of the plasma, or 0 when the star is too small on the screen to show it.
    // `strength` says how much of it the shader must use (it grows while the camera comes near).
    GLuint map(double temperature, double spinDays, float pixels, double seconds, float &strength);

private:
    StarSurface model;
    GLuint tex = 0;
    double temp = 0;
    float mix = 0;
};
} // namespace qc
