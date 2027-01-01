// The appearance of planets and moons. All scenes use this file, thus a planet looks the same everywhere.
#pragma once
#include "../physics/cosmic.h"
#include "render.h"

namespace qc {
struct CustomBody;

// All numbers that the planet shader needs for one body. Lengths are in units of the planet radius.
struct PlanetLook {
    vec3 centre{0, 0, -5};     // position relative to the camera
    vec3 sun{1, 0, 0};         // direction to the star
    float sunAngle = .0047f;   // angular radius of the star in radians. It gives soft shadows.
    mat3 rot{1};               // from the axes of the body to the axes of the scene
    float flat = 0;            // flattening at the poles
    float unit = 1;            // radius in scene units
    float seed = 0;            // selects the random shapes of a surface without a map
    vec3 colour{.5f}, tint{1}; // tint corrects the colours of the map
    float kind = 0;            // 0 rock or ice, 1 planet with seas, 2 gas giant
    bool craters = false;
    float light = 1; // real brightness of the surface / brightness of the map
    float fill = 0;  // light from all directions, for users who want to see the night side
    // Atmosphere: colour that it scatters, scale height, density (1 = Earth), ozone, amount of clouds
    vec3 airColour{.175f, .409f, 1};
    float airHeight = 0, airDensity = 0, ozone = 0, clouds = 1, cloudShift = 0;
    float haze = 0;    // 1 = a layer of haze with the colour `colour` hides the ground
    float heat = 0;    // temperature of a molten surface in kelvin
    float glow = 1;    // brightness of the glow of a hot gas giant, see glowOf
    vec3 sunColour{1}; // colour of the light. 1 = our Sun
    // Planets with seas (kind 1) without a map
    float seaLevel = 0;   // 0 = as on the Earth, .5 = almost no land
    float iceFrom = .93f; // sine of the latitude where the ice starts. 0 = ice everywhere, 2 = no ice
    float plants = 1;     // 0 = bare rock
    // Impacts: direction in the axes of the body and size (radius of the crater / radius of the planet),
    // and for each one its temperature in K and its strength
    vec4 scar[6], scarNow[6];
    int scars = 0;
    vec3 shineDir{0}, shine{0}; // light from a near planet
    vec4 shadow[6];             // other bodies that can hide the star: position and radius
    int shadows = 0;
    float ringIn = 0, ringOut = 0;
    GLuint day = 0, night = 0, cloudMap = 0, ringMap = 0, heightMap = 0; // textures, 0 = none
    // The weather model (see render/weathermap.h). cloudMix goes from 0 (only the cloud map of the
    // body) to 1 (only the model), thus the cloud does not jump when the camera comes near. A planet
    // with bands keeps the bands of its map and the model adds only the vortices that move.
    GLuint cloudSim = 0;   // two pictures of the weather, one before the present moment and one after it
    GLuint cloudWind = 0;  // the wind at the same two moments
    GLuint cloudShapes = 0; // the small shapes of the clouds, see physics/cloudshapes.h
    float cloudMix = 0;
    vec4 cloudTime{0};       // x = how far the moment is between the two pictures, 0 to 1. y = seconds since
                             // the first one, z = seconds until the second one, w = layer of the first one
    float cloudPerMetre = 0; // radians of arc for each metre along the ground, = 1 / radius
    // The ink (see physics/ink.h): two maps that say where the air of each place stood before. They are
    // layers of one texture. The first one is the newest.
    GLuint cloudInk = 0;
    int inkMaps = 0;
    float inkFrom = -1; // layer of the newest map in the first of the two pictures. -1 = it did not exist yet
    vec3 inkTime{0}; // x = seconds since the first picture, or since the start of the newest map. y = seconds
                     // until the second picture. z = place between the two, 0 to 1
    vec4 inkMap[2];  // age in hours | how it reads the photo: movement, upside down | layer
    bool simBands = false;
    int cloudWork = 2; // 0 = least work, 1 = with relief, shadow and lightning, 2 = with the smallest heaps
    // Hurricanes: direction in the axes of the body and radius in radians. For each one: its strength (0 to
    // 1), how fast its shield turns (1/s), the width of the part that turns like a wheel (radians), and the
    // radius of its eye. The third list says how it travels, in radians for each second along the ground.
    static constexpr int kCyclones = 10; // the model holds up to 8, and a dying one needs a place too
    vec4 cyclone[kCyclones], cycloneNow[kCyclones], cycloneWay[kCyclones];
    int cyclones = 0;
    float shieldOut = 0; // the wind out of a hurricane, as a part of the wind round it
    float relief = 0; // planet radii for each metre of height
    vec2 heightShift{0}; // moves the height map to its right place, in parts of its width and height
    bool earth = false;
    // Snow and ice with the seasons (see render/seasonmap.h). Only the Earth has them.
    // Two pictures of the year, the one before the present date and the one after it. 0 = off
    GLuint season = 0;
    GLuint glaciers = 0;   // where ice lies in all seasons, and which water is a lake
    GLuint bareGround = 0; // the colours of the ground below the painted snow of the map
    GLuint packIce = 0;    // a satellite picture of ice on the sea
    float seasonPart = 0;  // how much of the snow shows, 0 to 1
    float seasonMix = 0;   // how far the date is between the two pictures, 0 to 1
    float seasonFirst = 0; // layer of the first picture
    // The number of the snow storms, how far the next ones have come (0 to 1), and the age of the ice edge in
    // months
    vec3 seasonAges{0};
    // Random numbers and eddies for the shader, see snowTables() in render/seasonmap.cpp
    GLuint seasonTables = 0;

    // The snow needs these maps. Some of them belong to the map pack, and all of them load in the background.
    bool snowMaps() const { return glaciers && bareGround && packIce && day && heightMap; }

    // Plate tectonics (see plates.h). plates: 0 = off, 1 = published past, 2 = force model, 3 = today
    int plates = 0;
    GLuint plateId = 0, plateData = 0, plateTable = 0;
    float plateCell = 0;  // size of one map cell in radians
    vec4 geo{0, 1, 1, 1}; // sea level in m, height of young mountains, plants, colours of today
    vec3 ice{.978f, .914f,
             0};            // sine of the latitude where the ice starts (north, south), 1 = old ice is gone
    float plateColours = 0; // 1 = each plate has its own colour
    bool seaFloor = false;  // no water, colours for the age of the sea floor
    float basin = 0;        // m, see uBasin in planet.frag
};

// Data of a real planet or moon that only the renderer needs.
struct SurfaceMap {
    const char *name, *day, *height; // file names in assets/textures
    float albedo;                    // part of the sunlight that the body reflects (geometric albedo)
    float mapMean;                   // mean brightness of the map. albedo / mapMean gives PlanetLook::light.
    vec3 tint;                       // correction of the colours
    float relief;                    // 1 = real height of the mountains, 2 = two times too high
};

const SurfaceMap *surfaceMap(const std::string &name); // nullptr when the body has no entry

// Fills in the maps, the colours, the air and the rings of a real planet or moon. `radius` is in km. A body
// with a size of a few pixels does not need its maps, then `close` is false. Without clouds, you see the
// ground of Venus and Titan (radar and infrared pictures).
void realLook(PlanetLook &p, TextureCache &files, const std::string &name, double radius, bool close,
              bool clouds);

// A world without a map: the player made it in the Forge or in the Sandbox.
struct WorldData {
    double mass = 0;          // kg
    double escape = 0;        // escape speed, km/s
    Layers mix;               // parts of metal, rock, water and gas
    double temperature = 255; // of the ground, K
    double heat = 0;          // of a molten surface after an impact, K
    float seed = 0;           // each number gives a different world
    bool dark = false;        // no star is near, thus no plants
};

// Fills in the colours, the air, the seas, the ice and the clouds of such a world. They depend on its
// temperature and its mass.
void inventedLook(PlanetLook &p, const WorldData &w);

// The same for a planet from the Forge. `light` is the light that it gets, 1 = as the Earth gets from the
// Sun.
void forgedLook(PlanetLook &p, const CustomBody &c, double light);

// Temperature (K) of dark ground in this light. A ball that is in balance sends out as much energy as it
// gets, and the law of Stefan and Boltzmann (energy ~ T^4) gives the fourth root.
double groundTemperature(double light);

// How bright a hot gas giant glows, in relation to the daylight. `heat` is its temperature in K, `ground` is
// the temperature that its star gives to it, also in K.
float glowOf(double heat, double ground);

// The number that selects the random shapes of a surface. It comes from the name of the object, thus the
// object has the same surface in all scenes.
float seedOf(const std::string &name);

// Holds the GPU program. Each scene that draws planets has one painter.
class PlanetPainter {
public:
    void draw(Renderer &r, const PlanetLook &p);

private:
    Shader s{"planet.vert", "planet.frag"};
    GLuint vao = 0;
};
} // namespace qc
