// The sandbox of the mini-game. The player puts objects into space and gives them a speed. Gravity, tides and
// collisions then decide what happens.
//
// Two types of objects:
//   Thing: planet, star, black hole... It attracts everything. The accurate integrator in gbs.h moves it.
//   Piece: a small piece of debris. There can be thousands. Each piece feels all things, and it pulls back.
// Units: km, s, kg, K. Energy is in kg km^2/s^2 (= 1 million joules).
#pragma once
#include "collision.h"
#include "cosmic.h"
#include "gbs.h"
#include "orbit.h"
#include <array>

namespace qc {
enum class Kind { Planet, BrownDwarf, Star, WhiteDwarf, NeutronStar, BlackHole };

struct Scar {            // a place on a planet where something hit it
    vec3 at{0};          // direction from the centre, in axes that turn with the planet
    float size = 0;      // radius of the place as a part of the planet radius. 0 = this entry is free
    double time = -1e30; // time of the hit in s
};

struct Thing {
    uint32_t id = 0; // number of this object. It never changes, thus it stays correct when other objects go.
    std::string name;
    Kind kind = Kind::Planet;
    Kind origin = Kind::Planet;        // its type at the start. A brown dwarf can become a star later
    double mass = 0, radius = 0;       // kg, km
    dvec3 r{0}, v{0};                  // position in km, velocity in km/s
    dvec3 spin{0};                     // angular momentum of its rotation, kg km^2/s
    double turn = 0;                   // angle of its rotation in radians
    Layers mix;                        // parts of iron, rock, water and gas
    double light = 0, temperature = 0; // stars: light power (Sun = 1) and surface temperature in K
    double heat = 0;    // temperature after an impact in K. It falls because the surface radiates
    double strain = 0;  // damage from tides, see Sandbox::tides()
    double sized = 0;   // mass for which `radius` was calculated
    int hits = 0;       // number of impacts
    bool minor = false; // a moonlet or a fragment that the program made, not the player
    std::array<Scar, 6> scars;
    float seed = 0; // selects the random shapes of its surface

    // The way around the centre of its orbit, see Sandbox::home(). The menu and the missions use these
    // values.
    uint32_t host = 0; // number of the thing that it orbits. 0 = none
    double turned = 0; // angle that it moved around this thing, in radians
    dvec3 way{0};      // direction from the centre of the orbit at the end of the last step
    // The start of its journey, if the player launched it
    bool player = false;
    double born = 0;       // time of the launch in s
    double bornGap = 0;    // free distance to the nearest object at the launch, km
    double bornEnergy = 0; // see Sandbox::bond()
    double feed = 0;       // black hole: mass that falls into it now, kg/s
};

// The centre of an orbit: one thing, or a group. A planet can orbit two stars that are near to each other.
struct Home {
    int index = -1;   // the heaviest thing of the group. -1 = nothing holds the object
    int members = 0;  // number of things in the group
    double mass = 0;  // of the complete group, kg
    dvec3 r{0}, v{0}; // centre of mass
};

struct Piece {
    dvec3 r{0}, v{0};
    double mass = 0;  // kg. 0 = only for the picture
    float radius = 0; // km
    float heat = 0;   // K
    double born = 0;  // time in s

    enum : uint8_t { Rock, Ice, Iron, Gas };

    uint8_t stuff = Rock;
    uint32_t id = 0;
    // Number of the thing that this piece orbits on a fixed ellipse, or 0. No other object disturbs such a
    // piece. Thus the program can calculate its place for any time with one formula, without small steps.
    uint32_t calm = 0;
};

// Two things that are in contact now. A collision of planets needs some minutes. During this time the lighter
// object sinks into the heavier one, or it goes through the outer layers and leaves again.
struct Touch {
    uint32_t a = 0, b = 0; // numbers of the heavier and the lighter object
    bool through = false;  // true: the lighter object leaves again (hit and run)
    bool done = false;     // true: it left
    double start = 0;      // time of the first contact in s
    double drag = 0;       // friction in 1/s
    Impact hit{};          // the data of the hit in SI units
    Aftermath result;      // and its result
    dvec3 side{0}, way{0}; // directions at the contact: from a to b, and of the motion of b relative to a
    dvec3 orbit{0};        // angular momentum of the motion around the centre of mass at the contact
    double energy = 0;     // energy of the motion at the contact
};

struct Blast { // the gas of an exploded star: a sphere that grows with constant speed
    double time = 0, mass = 0, speed = 0, size = 0; // start time, kg, km/s, radius at the start in km
    dvec3 r{0}, v{0};

    double radius(double t) const { return size + speed * std::max(0., t - time); }
};

struct Cloud { // the debris of one object that the tides broke apart. It keeps the number of the old object.
    uint32_t id = 0;
    uint32_t host = 0;            // the object with the strong tides
    uint32_t first = 0, last = 0; // numbers of the pieces
    std::string name;             // name of the old object
};

// An object of the player hit a different thing. The mission "Bullseye" needs this, also if the target does
// not exist any more. For each target there is only the best hit.
struct Strike {
    std::string target; // its name
    double gap = 0;     // the largest `bornGap` of all objects that hit it, km
};

struct Event { // one line for the log, and the data for a flash in the picture

    enum Type { Info, Launch, Hit, Merge, Shatter, Tides, Swallow, Nova, Waves, Moon };

    Type type = Info;
    double time = 0;
    std::string text;
    uint32_t id = 0;             // the thing that the event belongs to
    dvec3 at{0};                 // position relative to this thing, or absolute if id = 0
    double energy = 0, size = 0; // J, km
    double span = 0; // s. The event is interesting for at least this time. 0 = it is not important
};

class Sandbox {
public:
    struct State {           // everything that changes. A copy of it is a saved game.
        double t = 0, h = 1; // time in s, proposal for the next step
        // After millions of years, a short step is smaller than the last digit of `t`. `rest` collects such
        // steps until they are large enough (Kahan summation). Without it, the clock would stop.
        double rest = 0;
        std::vector<Thing> things;
        std::vector<Piece> pieces;
        std::vector<Touch> touches;
        std::vector<Blast> blasts;
        std::vector<Cloud> clouds;
        std::vector<Event> events;
        std::vector<Strike> strikes;
        uint32_t next = 1; // number for the next new object
        uint64_t dice = 1; // state of the random numbers
        // Heat, and the values that left the system with gravitational waves or with removed debris.
        double heat = 0, lostMass = 0;
        dvec3 lostMomentum{0};
        dvec3 pieceSpin{0}; // rotation of all pieces together
    };

    struct Options {
        double gravity = 1;     // factor for the gravitational constant
        bool relativity = true; // turns orbits near heavy objects, and gravitational waves
        bool tides = true;      // objects can break apart near a heavy object
        bool discs = true;      // debris attracts debris, thus moons can grow
        int maxPieces = 2400;
    };

    State s;      // the state at the end of the last step
    State before; // the state at the start of the last step
    Options opt;

    uint32_t add(Thing t);    // puts an object into space and returns its number
    uint32_t launch(Thing t); // the same for an object of the player
    // Puts a belt of small bodies around a thing or around a group, for example two stars. The distances are
    // in km, `mass` is the mass of all bodies.
    void belt(const Home &centre, double inner, double outer, double mass, int count, Layers mix);
    void belt(uint32_t host, double inner, double outer, double mass, int count, Layers mix);
    bool remove(uint32_t id);
    void changeMass(uint32_t id, double factor);
    void explode(uint32_t id);     // the core of the star collapses, or the white dwarf burns in one second
    void addBlast(const Blast &b); // puts the gas of an exploded star into space, for example from a file
    // Replaces each heavy disc of debris by its final state. Use this if the calculation is too slow.
    void finishDiscs();

    bool hasDiscs() const { return !discs.empty(); }

    void step(double until); // calculates one step. The step does not go beyond the time `until`.
    void clear();
    void load(const State &x); // continues from a saved state

    // The position and the velocity at a time between `before.t` and `s.t`, for a smooth picture. The numbers
    // belong to the lists in `before`.
    void between(size_t thing, double t, dvec3 &r, dvec3 &v) const;
    dvec3 pieceBetween(size_t piece, double t) const;
    bool pieceGone(size_t piece, double t) const; // it hit a thing before this time

    Thing *find(uint32_t id);
    const Thing *find(uint32_t id) const;
    // The thing and the heavy things that are near to it, seen from a place. See the function.
    Home group(size_t thing, dvec3 place, size_t except) const;
    Home home(size_t thing) const;  // the centre of its orbit
    Home around(dvec3 place) const; // the centre for an object that starts at this place

    int parent(size_t thing) const { return home(thing).index; } // the thing that it orbits, or -1

    // Energy of the motion and of gravity for 1 kg at this place. Negative: it can never leave the system.
    double bond(dvec3 r, dvec3 v, uint32_t except = 0) const;
    // The highest speed of the clock at which a person can still see what happens. See the function.
    double watchRate(double time) const;
    // Temperature of a dark ground at this place in the light of all stars, K
    double warmth(dvec3 place) const;
    double energy() const; // energy of motion + energy of gravity
    dvec3 momentum() const, angularMomentum() const;
    double totalMass() const;

private:
    struct Curve { // the path of one thing during a step: a polynomial of degree 5. x = 0..1
        dvec3 c[6];

        dvec3 at(double x) const {
            return c[0] + x * (c[1] + x * (c[2] + x * (c[3] + x * (c[4] + x * c[5]))));
        }

        dvec3 slope(double x) const {
            return c[1] + x * (2. * c[2] + x * (3. * c[3] + x * (4. * c[4] + x * 5. * c[5])));
        }
    };

    struct Disc { // the debris near one thing
        int host;
        double mass;
        std::vector<int> pieces;
    };

    void forces(const std::vector<dvec3> &r, const std::vector<dvec3> &v, std::vector<dvec3> &a) const;
    void weigh();
    double longestStep() const;
    std::vector<Curve> curves(double length, const std::vector<dvec3> &r, const std::vector<dvec3> &v) const;
    bool nextContact(double length, double &when, int &i, int &j) const;
    void changed();
    void findDiscs();
    void discGravity();
    void drift(double length);
    void driftCalm(double length);
    void discCollisions(double length);
    void swallowPieces();
    void beginTouch(int i, int j);
    void endTouches();
    void settle(const Touch &c);
    void leave(const Touch &c);
    void mergeCompact(const Touch &c);
    void spray(const Thing &from, double start, double mass, int count, double largest, dvec3 way, dvec3 side,
               double b, double speed, dvec3 drift, Layers stuff, float heat);
    void makeDisc(const Thing &planet, double mass, int count, dvec3 spin, dvec3 side, float heat);
    void tides(double length);
    void breakApart(int i, int host);
    void collapse(uint32_t id);
    void burst(const Thing &t, double mass, double energy);
    void showGas(const Blast &b);
    void erase(uint32_t id);
    void limitSpin(Thing &t);
    void limitSpeeds();
    bool roomForMinor() const;
    void promote(size_t piece, const char *name);
    void nameMoons();
    void countTurns();
    void sweep();
    Event *tell(Event::Type type, uint32_t id, dvec3 at, double energy, double size, const char *text, ...);
    double random();
    dvec3 randomDirection();

    GbsStep integrator;
    std::vector<double> gm; // G * mass of each thing
    // For each pair of things: the number of their contact + 1, or 0, or -1 if they overlap without a contact
    std::vector<int> pairTouch;
    std::vector<Curve> path; // the paths during the last step

    struct Knot { // state of a piece of debris during the last step
        double t; // time after the start of the step in s
        dvec3 r, v;
    };

    std::vector<Knot> knots;      // for all pieces that needed more than one small step in drift()
    std::vector<uint32_t> knotAt; // the first knot of each piece. The next number is the end of its list
    std::vector<dvec3> pieceR, pieceV, pull;
    std::vector<int> hitBy; // thing that each piece hit in this step, or -1
    std::vector<Disc> discs;
    double pieceStep = 1e300; // longest step for the debris in s
    bool discsReady = false;
    int quiet = 0; // more than 0: tell() writes nothing
};

// Makes an object. The function calculates radius, light and temperature from the mass.
Thing makeThing(Kind kind, double mass, Layers mix, const std::string &name);
void measure(Thing &t); // calculates radius, light and temperature again after a change of the mass
const char *typeName(const Thing &t);          // "Rocky planet", "Gas giant", "Star"...
double inertia(const Thing &t);                // moment of inertia, kg km^2
double fastestSpin(const Thing &t);            // largest possible angular momentum, kg km^2/s
double cooled(const Thing &t, double seconds); // value of `heat` after this time, K
double feedTime(const Thing &t);               // time in which the hot disc of a black hole becomes empty, s
float pieceRadius(double mass, uint8_t stuff); // radius (km) of a piece of debris with this mass (kg)
dmat3 orientation(const Thing &t);             // from the axes of the turning object to the axes of space
double rocheLimit(const Thing &t, double hostMass); // km. Nearer to the host, tides break the thing apart.
double contactDistance(const Thing &a, const Thing &b); // km between the centres when two things touch
// Inner and outer edge of the habitable zone in km. Kopparapu and others (2014).
void habitableZone(const Thing &star, double &inner, double &outer);
std::string distanceText(double km);       // with a unit that makes the number easy to read
inline constexpr double kmG = 6.67430e-20; // gravitational constant in km^3 / (kg s^2)
} // namespace qc
