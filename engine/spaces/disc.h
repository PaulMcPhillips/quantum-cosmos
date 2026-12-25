// The growth of planets in a disc of rocks, ice and gas: millions of years in some seconds (PlanetaryDisc).
#pragma once
#include "../physics/pacing.h"
#include "../core/recorder.h"
#include "../physics/formation.h"
#include "../render/draw.h"
#include "../render/planet.h"

namespace qc {
using Planet = PlanetaryDisc::Planet;
using Fate = PlanetaryDisc::Fate;
std::string ageText(double years);   // "3.41 million years"
std::string massText(double earths); // "1.20 Earth masses"
const char *kindOf(const Planet &p); // "Rocky planet", "Gas giant"

class DiscSpace : public Space {
public:
    // A planet in the picture. Its orbit comes from the calculation, but it moves much slower along this
    // orbit.
    struct Shown {
        Elements orbit{}; // the orbit in the last frame. M is the place on the orbit
        dvec3 shift{0}; // after a sudden change of the orbit, the planet needs half a second to arrive there
        dvec3 r{0}, v{0}; // place (au) and speed
        double since = 0; // it appeared at this time of the program, s
        float size = 0;   // radius in the picture, au
        bool here = true;
    };

    // The light of a collision
    struct Flash {
        dvec3 r, way;       // place (au). For a planet that leaves the system: also its direction
        double start, size; // time of the program (s), radius of the small planet in the picture (au)
        uint32_t id;        // the light moves together with this planet
        bool thrown;        // no collision: the small planet leaves the system
    };

    PlanetaryDisc sim;

    // What happens in the disc now
    struct Phase {
        const char *name, *text;
    };

    static constexpr Phase phases[] = {
        {"Rocks become planets", "The largest rock of each zone pulls in the small ones and grows fastest. "
                                 "In some 100 000 years, it becomes a small planet."},
        {"Cores collect gas", "Outside of the snow line there is also ice, thus the bodies become heavier "
                              "there. From about 10 Earth masses, a core pulls in more and more gas."},
        {"Gas giants grow", "The air of a heavy core falls in, and new gas follows faster and faster. "
                            "The giant makes a gap in the disc and spiral waves in the gas."},
        {"The gas disappears", "The light of the star blows the gas away, first near the star. "
                               "After this, no gas giant can grow."},
        {"Giant impacts", "Without gas, the orbits become more and more elliptic until they cross. Then the "
                          "planets hit each other. The Moon of the Earth probably comes from such a hit."},
        {"Stable system", "The distances between the planets are large now. The orbits can stay as they are "
                          "for a very long time."}};
    static constexpr double slowest = 2e6 / 60; // start speed: 2 million years per minute
    static constexpr int swarms = 16000, perSwarm = 48;
    Recorder<PlanetaryDisc::State> rec;
    double clock = 0; // time in the picture, years. The state of the calculation is up to one step behind it
    double target = -1;  // the time slider wants this time. -1: no jump
    double lastRate = 0; // speed in the last frame
    bool slow = false;   // the computer is too slow for the selected speed
    bool follow = true;  // the speed grows with the age
    bool ended = false;  // the clock stopped by itself at the end of the history
    double star = .085;  // radius of the star in the picture, au
    // The random numbers of the disc. With 605, three rocky planets end near the distances of Mercury, Venus
    // and the Earth, and a gas giant grows outside of them. This is one of the best results of 1100 discs.
    int seed = 605;
    double turn = 0;                           // clock for the motion in the picture, s
    double pace = 1;                           // speed of the orbits
    double show = 1, grain = 1;                // size of the planets and of the rocks
    double fog = 1;                            // density of the gas
    std::unordered_map<uint32_t, Shown> shown; // key: the number of the planet
    std::vector<Flash> flashes;
    double seen = 0;          // the picture has shown all collisions up to this time
    uint32_t look = 0;        // the camera follows this planet. 0 = the star
    uint32_t followed = 0;    // the same, in the last frame
    double lastAngle = 0;     // direction from the star to this planet in the last frame, radians
    dvec3 lastPlace{0};       // place of this planet in the last frame, au
    double wide = 15;         // distance of the camera from the star, before the player selected a planet
    double aim = 0;           // for this time (s), the camera turns by itself after a new selection
    double gasShown = 0;      // largest density of the gas in the picture
    double gasInside = 0;     // the same, for the bright area near the star
    double rocksPerPoint = 0; // real rocks for each point of the picture
    StarField sky;
    LightMeter eye;
    PlanetPainter painter;
    Shader sunS{"planet.vert", "sun.frag"}, swarmS{"swarm.vert", "swarm.frag"},
        gasS{"full.vert", "gasdisc.frag"};
    Mesh swarmMesh{sizeof(vec4), {{4, 0}}, 1};
    GLuint ringTable = 0, profile = 0, cloudMap = 0;

    explicit DiscSpace(Engine &e);

    ~DiscSpace() override;

    const char *name() const override { return "Planet formation"; }

    const char *scale() const override { return "10\u00b9\u00b2 m"; }

    // Units: astronomical units and years.
    double metre() const override { return k::au_km * 1000; }

    double second() const override { return k::year; }

    const char *info() const override;
    void start() override;
    void wake();

    double now() const override { return clock; }

    // The star stops to burn hydrogen after this time. Then the planets near it do not survive.
    double tMax() const override { return std::min(1e10, starLifetimeMyr(sim.starMass) * 1e6); }

    // The first million years are as interesting as the next hundred. Thus the time slider is logarithmic.
    double timeCurve() const override { return 2e5; }

    double rateMin() const override { return 100; }

    double rateMax() const override { return 1e8; }

    // One orbit at the radius that fills the picture. In a system with one star, a circle of a au around
    // a star of M suns takes sqrt(a^3 / M) years. The planets that the player watches are building
    // themselves from the rocks on exactly these orbits.
    double viewPeriod() const override {
        const double a = std::max(cam.dist, .02), m = std::max(sim.starMass, .01);
        return std::sqrt(a * a * a / m) * k::year;
    }

    std::string timeText(double t) const override { return ageText(t); }

    std::string rateText() const override;

    bool busy() const override { return target >= 0; }

    float nearPlane() const override { return float(cam.dist * .004); }

    void seek(double t) override;
    void update(double dt) override;
    void save();
    void forget();

    // ---- Motion in the picture

    // Angular speed in the picture, radians per s. It obeys the third law of Kepler, but it is much too slow:
    // at one million years per minute, the real Earth goes around the Sun 17 000 times in each second.
    double spin(double a) const { return 2 * k::pi / 12 * std::sqrt(sim.starMass / (a * a * a)); }

    double sizeOf(const Planet &p) const;
    void move(double go, double dt);
    void news();
    const Planet *planet(uint32_t id) const;
    void select(uint32_t id);
    uint32_t eaterOf(uint32_t id) const;
    void watch(double dt);
    void click(const View &v, vec2 m) override;
    bool cancel() override;
    void makeSwarms();
    void makeClouds();

    double light() const { return starLuminosity(sim.starMass); } // Sun = 1

    void sendRings();
    double starHeat() const;
    double starWant() const;
    vec3 sunColour() const;
    double heatOf(const Planet &p) const;
    PlanetLook appearance(const View &v, const Planet &p, const Shown &q) const;
    void draw(const View &v) override;
    void rocks(const View &v);
    void gas(const View &v);
    void drawFlashes(const View &v);
    void lines(const View &v);
    void choose(int i) override;
    double stableTime() const;
    const Phase &phase() const;

    // Three groups with three colours: rock, ice and gas giants. A test for colour blindness selected the
    // colours.
    static int group(const Planet &p) { return p.gas > .5 * p.mass() ? 2 : p.ice > .15 * p.mass() ? 1 : 0; }

    // The colour of a group for texts and diagrams
    static Ink groupInk(int group) {
        static constexpr Ink c[] = {ink(0xc9, 0x85, 0x00), ink(0x39, 0x87, 0xe5), ink(0xd5, 0x51, 0x81)};
        return c[group];
    }

    // The same colour for the orbits. The picture uses linear light, thus the numbers are different.
    static vec3 colour(const Planet &p) {
        const Ink c = groupInk(group(p));
        return glm::pow(vec3(c & 255, c >> 8 & 255, c >> 16 & 255) / 255.f, vec3(2.2f)) * 1.5f;
    }

    std::string summary(const Planet &p) const;
};
} // namespace qc
