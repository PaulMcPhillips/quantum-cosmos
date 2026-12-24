// The picture of a system of the sandbox: planets, stars, black holes, debris, explosions and trails.
// This class only reads the simulation. The scene in build.cpp adds the tools of the player.
#pragma once
#include "../physics/timeline.h"
#include "draw.h"
#include "planet.h"
#include <map>
#include <unordered_map>

namespace qc {
class SystemView {
public:
    // One object as it looks at the time of the picture. The simulation knows the start and the end of a
    // step. The picture shows a time between them.
    struct Shown {
        const Thing *t = nullptr; // its data at the start of the step
        size_t index = 0;         // its number in the list Sandbox::before.things
        dvec3 r{0}, v{0};         // position in km, velocity in km/s
        double heat = 0;          // temperature after an impact, K
        double warm = 0;          // temperature of the ground in the light of all stars, K
        bool dark = false;        // there is no star, only the lamp
        double turn = 0;          // angle of its rotation in the picture, radians
        int sun = -1;             // the brightest star in its sky, a number in the list `bodies`
        int second = -1;          // and the second brightest star
        bool real = false;        // a real planet or moon: the picture uses its map
        double radius = 0;        // radius in the picture, km. Small objects are larger than in reality
        float pixels = 0;         // this radius on the screen
    };

    std::vector<Shown> bodies;

    // The debris of a broken object, as long as it stays together in space. The number is the number of the
    // old object, thus the camera can continue to follow it.
    struct Swarm {
        uint32_t id = 0;
        std::string name;
        dvec3 r{0}, v{0};          // the centre of the pieces
        double size = 0, mass = 0; // usual distance of a piece from the centre (km), kg
        int count = 0;
    };

    std::vector<Swarm> clouds;
    uint32_t still = 0; // the paths are relative to this object (the camera follows it). 0 = to space

    // Settings of the menu
    float smallest = 3.5f; // an object on the screen never has a smaller radius, in pixels
    bool trails = true;    // the way that an object went
    bool orbits = true;    // the ellipse of its present orbit
    float fill = 0;        // light on the night side

    explicit SystemView(Engine &e) : engine(e) {}

    void load();                   // reads the sky and the data of the real planets. Call it one time
    void clear();                  // a new system starts: forget the trails and the flashes
    void record(const Sandbox &w); // call it after each step. It writes the trails
    // Calculates all objects for the time `time`. dt = real time since the last picture, `rate` = simulated
    // seconds in one real second. `jump`: the player moved the time slider, thus old events give no flash.
    void prepare(const Sandbox &w, double time, double dt, double rate, bool jump);

    // The next picture also shows the events that happen exactly at the time t.
    void watchFrom(double t) { last = std::nextafter(t, -1e300); }

    // The player changed something at the time t: the recorded paths after this time are not correct now.
    void forget(double t);

    void measure(const View &v); // calculates the sizes on the screen, and the light for the camera
    void draw(const View &v, const Sandbox &w, double time);

    const Shown *find(uint32_t id) const;
    const Swarm *cloud(uint32_t id) const;
    uint32_t pickCloud(const View &v, vec2 mouse, float reach) const; // the cloud at this place, or 0
    int pick(const View &v, vec2 mouse, float reach) const; // the object at this place of the screen, or -1
    vec3 colour(const Shown &b) const;                      // for its trail and its name
    // The centre of the orbit of an object at the time of the picture. The result is false if it has none.
    bool centre(const Sandbox &w, const Shown &b, double time, dvec3 &r, dvec3 &v, double &mass) const;
    bool lit() const; // is there a star? Without a star, a lamp gives light to the planets

    LightMeter eye;

private:
    struct Sample {    // one point of a trail
        double t;      // s
        dvec3 r;       // place relative to the centre of the orbit, km
        uint32_t home; // the object in this centre. 0 = the place is absolute
        dvec3 way;     // direction of the motion
    };

    struct Moment {      // one point of the complete path of an object in space
        double t, limit; // s, km. A new point is necessary if a straight line has a larger error than this
        dvec3 r, v;
    };

    // The path of one object. After a jump back in time, the same steps come again, and the points are still
    // here. After a jump forward, a part of the path can be missing: `known` has the times without a gap.
    struct Trail {
        std::vector<Sample> points; // for the picture
        std::vector<Moment> way;    // the complete path in space
        std::vector<std::pair<double, double>> known;
        vec3 colour{1};

        bool has(double from, double to) const; // is this step already here?
        void cut(double t);                     // removes everything after the time t
        size_t part(double t) const;            // number of the part without a gap that contains the time t
    };

    struct Flash {        // a short light after an event
        double start = 0; // time of the app in s
        Event event;
        float size = 0; // pixels at the start
    };

    struct Ring { // the debris around a planet as one thin disc
        uint32_t host = 0;
        dvec3 up{0, 0, 1};           // axis of the ring
        double inner = 0, outer = 0; // km
        GLuint map = 0;              // colour and density for each distance
        std::vector<vec4> table;
        bool used = false;
    };

    struct Grain { // the data of debris.vert
        vec4 place, look, more;
    };

    PlanetLook look(const View &v, const Shown &b);
    void world(PlanetLook &p, const Shown &b) const;
    void star(const View &v, const Shown &b);
    void debris(const View &v, const Sandbox &w, double time);
    void findClouds(const Sandbox &w, double time);
    void findRings(const Sandbox &w);
    void ring(const View &v, const Ring &q);
    void contacts(const View &v, const Sandbox &w);
    void streams(const View &v, const Sandbox &w, const std::vector<vec3> &place,
                 const std::vector<char> &gone, const std::vector<float> &warm, std::vector<float> &wide);
    dvec3 where(uint32_t id, double t) const;
    void flashes(const View &v, bool nova);
    void lines(const View &v, const Sandbox &w, double time);
    void hole(const View &v, const Shown &b);
    void explosion(const View &v, const Blast &b, double time);

    Engine &engine;
    StarField sky;
    PlanetPainter painter;
    Shader sunS{"planet.vert", "sun.frag"}, rockS{"debris.vert", "debris.frag"},
        puffS{"debris.vert", "puff.frag"}, ringS{"planet.vert", "ring.frag"},
        holeS{"planet.vert", "hole.frag"}, novaS{"planet.vert", "nova.frag"};
    Mesh grainM{sizeof(Grain), {{4, 0}, {4, 16}, {4, 32}}, 1};
    GLuint vao = 0;
    std::map<std::string, double> realMass; // of the real planets and moons in kg
    std::unordered_map<uint32_t, Trail> trail;

    std::unordered_map<uint32_t, double> slip; // see prepare(): rotation of the picture - real rotation
    std::unordered_map<uint32_t, float> gap;   // distance of a piece to its neighbours, km
    std::vector<Flash> flash;
    std::vector<Ring> rings;
    double last = 0; // time of the last picture
    int frame = 0;
};
} // namespace qc
