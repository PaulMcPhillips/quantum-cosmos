// Drawing functions that more than one scene uses: stars, orbits, circles, the sky and the light meter.
#pragma once
#include "../physics/solar.h"
#include "../world/space.h"
#include "sky.h"

namespace qc {
// Draws a star with its corona. The shader calculates the exact sphere for each pixel, thus the edge is
// always round. `radius` is in scene units. `tex` is a map of the surface, or 0.
void drawStar(Engine &a, Shader &s, const View &v, dvec3 centre, double radius, double T, float power,
              const mat3 &rot, GLuint tex);

// Draws the Kepler ellipse for a position and a speed relative to `centre`. mu = G * mass of both bodies.
// With `open`, the function also draws a part of a parabola or a hyperbola: the path of a body that escapes.
void orbitLine(Engine &a, const View &v, dvec3 centre, double mu, dvec3 r, dvec3 vel, vec4 c, float width,
               bool open = false);

// A circle in the plane of the axes x and y.
void circleLine(Engine &a, const View &v, dvec3 centre, double radius, vec4 colour, dvec3 x = {1, 0, 0},
                dvec3 y = {0, 1, 0}, float width = 1.7f);

// The coma, the dust tail and the ion tail of a comet.
//   star, r, vel:  place of the star in km; the comet relative to it in au and au/day
//   mu, push:      G * mass of the star (au^3/day^2); light of the star / its mass (Sun = 1)
//   active:        how strong the ice becomes gas, 0 to 30. `id` selects the random numbers
void cometTail(Engine &a, const View &v, dvec3 star, dvec3 r, dvec3 vel, double mu, double push,
               double active, int id);

// A net that goes down where gravity is strong. It shows the potential of all bodies in the plane z =
// centre.z. `half` = half the width of the net. Units: km, km^3/s^2.
struct Weight {
    dvec3 r;
    double gm, radius;
};

void gravityNet(Engine &a, const View &v, dvec3 centre, double half, const std::vector<Weight> &bodies);

// The camera adapts to the light, as a real camera or an eye does. Next to a sunlit planet the exposure is
// short, thus the faint stars and the Milky Way almost disappear and space is black. A dark body, for example
// the Moon, needs a longer exposure than white Enceladus.
class LightMeter {
public:
    double exposure = 1; // brightness of the picture
    double dark = 0;     // how much the bright objects hide the faint stars, 0 to 1

    void begin() { sum = weight = lit = star = 0; }

    // Is this body large enough in the picture to have an influence?
    static bool sees(const View &v, dvec3 place, double radius);
    // A planet or moon. day = lit part of its disc, albedo = part of the light that it reflects.
    void body(const View &v, dvec3 place, double radius, double day, double albedo);
    // A star that fills the picture. Then the camera uses a dark filter, as each Sun telescope does.
    void sun(const View &v, dvec3 place, double radius);
    void end(double wall); // `wall` = real time in s. The eye needs some time to adapt.

private:
    double sum = 0, weight = 0, lit = 0, star = 0, last = -1;
};

// The sky near the Sun: 109 000 real stars and the glow of the Milky Way.
class StarField {
public:
    std::vector<Star> stars;
    mat3 toWorld{1}; // from the axes of the galaxy to the axes of the scene (ecliptic)
    MilkyWay milky;

    void load(); // reads the star catalogue and sends it to the GPU
    // eye = position in parsec relative to the Sun, years = time after the year 2000.
    void drawStars(vec3 eye, double years, float bright, float fade);
    // The complete sky for a scene that does not move through the galaxy.
    void draw(Renderer &r, const LightMeter &m);

private:
    Shader s{"stars.vert", "stars.frag"};
    Mesh mesh{sizeof(Star), {{3, 0}, {3, 12}, {2, 24}}, 0};
};

// The 12 edges of a cube with the side `size` and its centre at the origin.
void drawBox(Engine &e, const View &v, double size, vec4 colour);
// The field lines of a magnet at the origin. Each number is the largest distance of one line.
void magnetLines(Engine &e, const View &v, std::initializer_list<double> sizes);
// A circle around the origin, with a name.
void namedCircle(Engine &e, const View &v, double radius, vec4 colour, const char *text);
// Around a star with this light (Sun = 1): the zone where water is liquid, and the distance where ice is
// solid (au).
void lightZones(Engine &e, const View &v, double light, double snow);
} // namespace qc
