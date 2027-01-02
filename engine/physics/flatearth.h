// What happens to a flat Earth? This file holds the physics of a rocky disc with the mass of the Earth.
//
// A planet is round because its gravity is stronger than its rock. Gravity pulls every stone of a disc to the
// middle, and rock can only hold a pressure of about 0.3 GPa before it breaks. The disc needs 100 times more.
// Thus it falls together like a liquid, and this needs some hours.
//
// The method is SPH ("smoothed particle hydrodynamics"). Research uses it for the impact that made the Moon.
// The matter is a cloud of pieces. Each piece carries its mass, its speed and its heat, and it feels:
//   - the gravity of all other pieces,
//   - the pressure of its neighbours. The equation of state of Tillotson (1962) gives the pressure of rock
//     and iron from the density and the heat. It was made for high-speed impacts,
//   - the friction in a shock wave. It turns speed into heat.
// Nothing in this file knows that a planet is round. The ball comes out of these three laws.
//
// Units in this file: 1 length = 1000 km, 1 time = 1000 s, 1 mass = 10^24 kg. Thus a speed is in km/s and the
// energy of one kilogram is in MJ.
#pragma once
#include "../core/util.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace qc {
// The disc before it falls. The map of the flat Earth has the North Pole in the middle and the South Pole as
// a ring at the edge. Distances from the North Pole are correct on it, thus its radius is the distance from
// pole to pole along the ground of the real Earth: 20 015 km.
struct FlatEarth {
    double radius = 20015;   // km
    double mass = 5.9722e24; // kg, as the real Earth. Thus the Moon and the orbit round the Sun do not change
    double ironPart = .325;  // part of the mass that is iron, as in the real Earth
    double dayHours = 23.934;                 // one turn. 0 = it does not turn
    double wallHeight = 300, wallWidth = 700; // of the ring of ice at the edge, km

    double thickness() const;     // km. It follows from the mass and from the density of rock and iron
    double ironThickness() const; // of the iron sheet in the middle of the disc, km
    double perArea() const;       // kg on each square metre

    // The gravity at a point of the top face, `r` km from the middle: how strong it pulls down into the disc,
    // and how strong it pulls sideways to the middle, m/s^2. It is the sum over all blocks of the disc. `r`
    // must be on the disc.
    struct Pull {
        double down, inward;
    };

    Pull pull(double r) const;

    // The pressure that the disc needs in its middle plane to hold its shape, Pa. Rock breaks at about 3e8
    // Pa.
    double stress() const;
    // The time in which a disc without strength falls together, s
    double fallTime() const;

    // The seas. Water runs to the lowest place, and on a disc this is the middle. There it makes a round
    // hill.
    struct Sea {
        double radius, height; // km
    };

    Sea sea() const;
};

// The strongest pressure that a mass of cold rock can hold for long, Pa
inline constexpr double kRockStrength = 3e8;

// One moment of the simulation, small enough to keep hundreds of them
struct DiscFrame {
    struct Piece {
        int16_t x, y, z;    // place / `scale`
        int16_t vx, vy, vz; // speed / `speed`
        uint16_t heat;      // temperature in units of 0.25 K
        uint16_t loose;     // how much space its matter needs: 1000 = as solid rock without pressure
    };

    double time = 0; // s
    float scale = 1, speed = 1;
    std::vector<Piece> pieces; // always in the same order

    // What the menu shows
    double width = 0, height = 0;  // size of the body through its middle and along its axis, km
    double warm = 0, hottest = 0;  // mean and highest temperature, K
    double molten = 0, vapour = 0; // parts of the mass
    double pressure = 0;           // the highest, Pa
    double fastest = 0;            // the mean speed of the fastest 1 %, km/s
    double lost = 0;               // part of the mass that flies away for ever
    double dayHours = 0;           // one turn of the inner part of the body, h. 0 = it does not turn
    double turned = 0;             // the angle that the inner part has turned since the start, radians
    double heatMade = 0;           // heat from the fall, J
    double energyError = 0;        // error of the calculation as a part of the released energy
};

// The simulation itself. It is a plain calculation: one call of step() moves it on.
class DiscFall {
public:
    // detail 1 = about 36 000 pieces
    void reset(const FlatEarth &disc, double detail = 1);
    void step();

    double time() const { return t * 1000; } // s

    double stepSize() const { return dt * 1000; } // s

    int count() const { return int(x.size()); }

    DiscFrame frame() const;

    // Where each piece was at the start, in the order of DiscFrame::pieces, in units of 1000 km
    const std::vector<vec3> &start() const { return home; }

    const std::vector<uint8_t> &iron() const { return ironFirst; } // 1 = this piece is iron

    double spacing() const { return size_; } // mean distance of two pieces at the start, 1000 km

    // The sums that no law may change. The tests read them.
    double energy() const;
    dvec3 momentum() const;
    double spin() const; // round the axis of the disc

private:
    void sort();    // puts neighbours next to each other in the memory
    void gravity(); // the pull of all pieces on all pieces
    void forces();  // pressure, friction and heat
    void state();   // pressure and speed of sound of each piece
    FlatEarth disc;
    double t = 0, dt = 0, startEnergy = 0, size_ = .3;
    float h = .4f; // the reach of a piece is 2h
    int round = 0;
    bool fresh = false;
    // All lists have the same order. sort() changes it, and `name` remembers the first place of each piece.
    std::vector<float> x, y, z, vx, vy, vz, m, rho, u, p, c, calm, gx, gy, gz, pot, ax, ay, az, dRho, dU,
        work;
    std::vector<float> full; // the part of the space round a piece that holds matter: 1 = inside of a body
    std::vector<int> name, cell;
    std::vector<uint8_t> metal, ironFirst;
    std::vector<vec3> home;
    vec3 low{0};
    glm::ivec3 cells{1};
};

// The state between two frames, for the picture
struct DiscMoment {
    std::vector<vec3> place;  // 1000 km, in the axes that the disc had at the start
    std::vector<float> heat;  // K
    std::vector<float> loose; // 1 = solid rock, 10 = the matter fills ten times the space
    DiscFrame now;            // the numbers for the menu. Its list of pieces is empty
};

// Runs the fall on threads of its own and keeps its frames. The calculation runs ahead of the screen, and the
// player can go back to each time that is ready.
class LiveFall {
public:
    static constexpr double kEnd = 10 * 3600; // s. Then the ball has almost no more changes

    explicit LiveFall(const FlatEarth &disc, double detail = 1);
    ~LiveFall(); // stops the calculation and waits for it, some milliseconds
    LiveFall(const LiveFall &) = delete;
    LiveFall &operator=(const LiveFall &) = delete;

    double ready() const { return till; } // the calculation has come to this time, s

    // The state at this time, or at the last time that is ready
    void at(double time, DiscMoment &out) const;

    const std::vector<vec3> &start() const { return fall.start(); } // see DiscFall

    const std::vector<uint8_t> &iron() const { return fall.iron(); }

    double spacing() const { return fall.spacing(); }

private:
    void work();
    DiscFall fall; // only the thread uses it, but the lists start() and iron() never change
    mutable std::mutex m;
    std::vector<std::shared_ptr<const DiscFrame>> frames; // the mutex protects it
    std::atomic<double> till{0};
    std::atomic<bool> quit{false};
    std::thread thread; // the last member: it starts when all others exist
};

// The matter as a picture with three dimensions: a box of cells. The graphics card follows a ray through the
// box and finds the surface. Each cell knows how full it is, how hot it is, and from which place of the disc
// its matter came. With the last number the shader finds the right place on the map of the Earth, although
// the ground has moved and bent.
struct DiscField {
    static constexpr int kWide = 160, kHigh = 160; // the largest box, in cells
    static constexpr float kCell = .3f;            // size of a cell, 1000 km

    vec3 low{0};     // corner of the box, 1000 km
    glm::ivec3 n{0}; // its size in cells
    // How far the matter moved from its first place, 1000 km; w: how full the cell is
    std::vector<vec4> way;
    std::vector<vec4>
        matter; // temperature in K, part of iron, how much the matter is mixed (1000 km), and 1 when the
                // way of this cell is known
    std::vector<int> single; // pieces that are alone or outside of the box

    // The empty space round the matter, in blocks of 4 x 4 x 4 cells. Each block knows how many blocks away
    // the nearest matter is, at most 255. 0: this block holds matter. 1: a neighbour does. The shader jumps
    // over the empty space with these numbers, thus it needs far fewer steps.
    static constexpr int kBlock = 4;
    glm::ivec3 blocks{0};
    std::vector<uint8_t> empty;

    // `threads`: how many threads do the work together. The function does not use the workers of the picture,
    // thus a thread beside the picture can call it.
    void build(const DiscMoment &s, const std::vector<vec3> &start, const std::vector<uint8_t> &iron,
               double spacing, int threads = 4);

private:
    void findEmpty(bool mist);
    std::vector<float> weight;
};

// Pressure of rock or iron, for the tests and for DiscFall. density in kg/m^3, heat in J/kg, result in Pa.
double tillotson(bool iron, double density, double heat, double *sound = nullptr);
// Temperature that belongs to this heat, K. Melting needs extra heat without a higher temperature.
double discTemperature(bool iron, double density, double heat);
} // namespace qc
