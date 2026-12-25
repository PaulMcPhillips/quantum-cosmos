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
               double seconds, double wall, double sunLon, double sunLat, double year = 0);

    // How fine the model and its picture are. `cells` is the width of the grid of the physics, which
    // must be a power of two, and `times` the pixels of the picture for each cell in each direction.
    // A stronger machine can take 512 and 4, which shows single storms; a weak one 128 and 1. The
    // change takes effect for the next body, thus the caller clears the maps after it.
    void setQuality(int cells, int times) {
        grid = std::clamp(cells, 64, 1024);
        detail = std::clamp(times, 1, 8);
    }

    int gridCells() const { return grid; }
    int gridDetail() const { return detail; }

    // ---- What the user may change -----------------------------------------------------------
    //
    // The model takes every one of its numbers from the real planet, thus a model that nobody
    // touches gives the real weather of that planet. These are the handles on those numbers: each
    // one scales or shifts what the planet brought, so the question "what if the Earth turned twice
    // as fast?" can be asked and answered without changing the planet itself. Setting them all back
    // to their start gives the real planet again.
    struct Tweak {
        double warmth = 0;    // kelvin added to the mean temperature of the ground
        double poleDrop = 1;  // scales equator minus pole, which drives the jet and the storms
        double water = 1;     // scales the part of the ground that can give water to the air
        double thickness = 1; // scales how thick the air is
        double spin = 1;      // scales how fast the planet turns
        double pace = 1;      // scales the clock of the weather alone, not of the solar system
        bool operator==(const Tweak &o) const = default;
    };
    Tweak tweak;

    // True while anything stands away from the real planet.
    bool tweaked() const { return !(tweak == Tweak{}); }

    void resetTweak() { tweak = Tweak{}; }

    // Forgets every body. A scene calls this when it changes the system or jumps in time.
    void clear();

    int running() const { return int(slots.size()); } // how many models run now

    // What the first model's picture says: the part of the planet the eye sees as white, the part of
    // the air that is water, and the rain in a day. These are the model's own numbers, measured the
    // same way the tests measure them, so what the panel says can be held against the picture.
    double seenCloud() const { return slots.empty() ? 0 : (*slots.begin())->model.meanPicture(); }
    double seenWater() const { return slots.empty() ? 0 : (*slots.begin())->model.meanWater(); }
    double seenRain() const { return slots.empty() ? 0 : (*slots.begin())->model.meanRain(); }
    double seenGround() const { return slots.empty() ? 0 : (*slots.begin())->model.meanGround(); }

private:
    Tweak was;        // the handles as they stood when the models were built
    double settle = 0; // real time at which to build again, 0 = nothing waiting
    int grid = 256;   // cells across the model
    int detail = 2;   // pixels of the picture for each cell, in each direction
    struct Slot {
        std::string name;
        Weather model;
        GLuint tex = 0;
        double seen = 0;    // the last real time at which the body was near
        double step = 0;    // the last real time at which the model ran
        double wallWas = 0; // real time at the last call, to give the air a clock of its own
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
