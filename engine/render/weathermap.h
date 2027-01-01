// The bridge between the weather model (engine/physics/weather.h) and the GPU.
//
// The weather exists only in one range of zoom. Far away the planet shows its cloud map, which costs almost
// nothing. When the planet becomes large on the screen, a thread starts to build its weather (see
// physics/liveweather.h), and when the weather is ready, it fades in. When the planet becomes small again,
// the weather fades out and the thread ends. The picture never waits for the weather.
#pragma once
#include "../physics/liveweather.h"
#include "planet.h"

namespace qc {

// The air of a world that the player made, from the numbers that the planet shader already has. `light` is
// the light of its star, 1 = as the Earth gets from the Sun, and `gravity` is in m/s^2. `cloudy` stays 0 when
// this world has no weather: it has no seas, no air, or a haze that hides everything.
AirSetup airOf(const PlanetLook &p, double radiusKm, double gravity, double light, float &cloudy);

// The land of such a world, the same as the shader draws it.
std::shared_ptr<const Surface> groundOf(const PlanetLook &p);

// Runs the weather of the bodies that are near and keeps the textures for each of them. A scene holds one
// of these.
class WeatherMaps {
public:
    WeatherMaps();
    ~WeatherMaps();

    // Call it at the start of each picture, also when no body with air is on the screen. `wall` is the real
    // time in seconds. A body that nobody drew for half a second is not on the screen, and after some seconds
    // its weather ends.
    void tick(double wall);

    // True when apply() has something to do for this body: it is near, or its weather still fades out. It
    // saves the work of collecting the numbers for the many bodies that are far away. `made` is the number of
    // an object that the player made, and 0 for a real body. Two such objects can have the same name.
    bool wants(const std::string &name, int made, float pixels);

    // Runs the air of this body and fills in the cloud of `p`. `pixels` is the radius of the body on the
    // screen, `seconds` the time of the simulation since the last frame, and `star` the star as this body
    // sees it now.
    void apply(PlanetLook &p, const std::string &name, int made, const AirSetup &air, float cloudy,
               float pixels, double seconds, const StarLight &star);

    // How much work the weather is worth, 0 to 4 (see core/quality.h). It changes how fine the
    // picture is and how much the shader does. The weather runs on: no storm is lost.
    void setLevel(int level);

    // ---- What the user may change -----------------------------------------------------------
    //
    // The model takes every one of its numbers from the real planet and from its star, thus a model that
    // nobody touches gives the real weather of that planet. These are the handles on those numbers. With
    // them the question "what if the Earth turned twice as fast?" gets an answer.
    struct Tweak {
        double light = 1;     // scales the light of the star: 1.1 = as if the planet stood 5 % nearer
        double tilt = -1;     // tilt of the axis in degrees, below 0 = the real one
        double warmth = 0;    // kelvin added to the mean temperature of the ground (more greenhouse gas)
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

    // The air and the star after the changes of the user. The snow follows the same handles as the weather.
    AirSetup changed(AirSetup air) const;
    StarLight changed(StarLight star) const;

    // Forgets every body. A scene calls this when it changes the system.
    void clear();

    // True while a weather that belongs to the screen is not on the screen yet. A window that nobody sees
    // waits for it before it takes a picture.
    bool building() const;

    // What the panel shows: the weather of the body that is largest on the screen.
    struct Shown {
        std::string name;          // empty = no weather runs
        bool ready = false;        // false = the thread still builds the first days
        bool banded = false;       // a giant planet: it has no ground and no rain
        int width = 0, height = 0; // of the picture
        double tilt = 0;           // the real tilt of the axis, degrees
        WeatherReport report;
    };

    Shown shown() const;

private:
    struct Slot;

    Slot *find(const std::string &name, int made);
    std::unique_ptr<LiveWeather> make(Slot &s, const AirSetup &air, const StarLight &star) const;
    void retire(std::unique_ptr<LiveWeather> w); // ends a thread without waiting for it
    void drop(size_t index);
    void send(Slot &s, PlanetLook &p); // brings the two pictures to the GPU

    std::vector<std::unique_ptr<Slot>> slots;
    std::vector<std::unique_ptr<LiveWeather>> ending; // threads that were told to end
    Tweak was;                                        // the handles as they stood at the last frame
    double settle = 0;                                // the clock at which to build again, 0 = nothing waits
    double clock = 0;                                 // real time in which this scene was drawn, s
    double last = 0;                                  // `wall` of the last picture
    int version = 1; // counts the changes of the handles
    int level = 3;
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
