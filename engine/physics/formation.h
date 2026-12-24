// The formation of planets from a disc of rocks, ice and gas. There are two methods:
//   Accretion: the gravity between single rocks. It is exact, but it is slow: 50 years per second.
//   PlanetaryDisc: the average growth. It is fast: millions of years per second.
#pragma once
#include "../core/util.h"

namespace qc {
// Method 1: thousands of small bodies orbit a star, collide and merge.
// Units: au, solar mass, year (G = 4 pi^2).
class Accretion {
public:
    struct P {
        dvec3 r, v;
        double m;
        float ice, radius;
        int count;
    }; // ice fraction, au, merged bodies

    struct State {
        std::vector<P> p;
        double time = 0;
    };

    State s;
    double starMass = 1, discMass = 6, inner = 0.4, outer = 6, dt = 0.004, sizeFactor = 200,
           gasDrag = 0.0; // disc mass in Earth masses
    void reset(int count, uint64_t seed);
    void step(int count);
    double energy() const;
    dvec3 momentum() const;
    int planets() const; // bodies above 0.05 Earth masses that grew from three or more bodies
private:
    void accel(std::vector<dvec3> &a, std::vector<std::pair<int, int>> *hit) const;
    std::vector<dvec3> acc;
};

// Method 2: millions of years in some seconds.
//
// In one million years, the Earth goes around the Sun one million times. No computer can show this and also
// calculate each orbit of each rock. Thus this class uses the method that research uses to calculate
// thousands of planetary systems ("population synthesis"):
//   - The rocks are in 480 rings. Each ring knows the mass of its rocks, the part of ice, and how much their
//     orbits differ from a circle. Formulas give the average number of collisions.
//   - Each growing planet is one object. It eats the rocks near its orbit, and later the gas.
//   - Random numbers decide when two planets come too near to each other, and what happens then.
//
// The formulas come from these papers:
//   Hayashi (1981)                      mass, temperature and thickness of the disc ("minimum-mass nebula")
//   Inaba and others (2001)             how many rocks hit a planet
//   Ohtsuki, Stewart & Ida (2002)       how planets and rocks disturb the orbits of the rocks
//   Adachi and others (1976)            how the gas makes the orbits of the rocks circular again
//   Kobayashi (2015)                    how the gas moves the rocks to the star
//   Benz & Asphaug (1999)               the speed at which rocks break
//   Fortier and others (2013)           the three laws above in one model. This class uses their equations
//   Kokubo & Ida (1998, 2002)           distance between growing planets: about 10 Hill radii
//   Ida & Lin (2004)                    first bodies, gas giants, and planets that throw rocks away
//   Ida and others (2018)               how fast a giant gets gas, gaps in the gas, migration
//   Kanagawa and others (2016)          width of these gaps
//   Tanaka, Takeuchi & Ward (2002)      how the gas moves small planets to the star
//   Tanaka & Ward (2004)                how the gas makes the orbits of planets circular
//   Lopez & Fortney (2014)              radius of a planet with thick air
//   Zhou, Lin & Sun (2007)              time until two orbits cross
//   Ida & Lin (2010)                    giant impacts after the gas is gone
//   Morrison & Malhotra (2015)          the empty zone around the orbit of a large planet
//
// Units: au, years, Earth masses. Surface densities are in g/cm^2, because all papers use this unit.
class PlanetaryDisc {
public:
    static constexpr int ringCount = 480;

    // A growing planet. Its place on the orbit is only for the picture.
    struct Planet {
        uint32_t id = 0;
        int parts = 1;                     // number of first bodies that are now one planet
        double a = 1, e = 0, i = 0;        // orbit: mean distance (au), eccentricity, inclination (radians)
        double peri = 0, node = 0;         // directions of the orbit (radians)
        double phase = 0;                  // place on the orbit at the start (radians)
        double rock = 0, ice = 0, gas = 0; // Earth masses
        double born = 0, hit = -1e12;      // time of its start and of its last large impact, years
        double feeding = 0;                // rocks that fall on it now, Earth masses for each year

        double mass() const { return rock + ice + gas; }
    };

    // What happened when two planets met
    enum class Fate { Merge, Graze, Thrown };

    struct Event {
        double time = 0, a = 0;      // years, au
        double large = 0, small = 0; // masses of the two bodies, Earth masses
        double moon = 0;             // mass of the moon that can grow from the debris, Earth masses
        Fate fate = Fate::Merge;     // Thrown: the small body leaves the system
        uint32_t id = 0;             // the planet that remains
        uint32_t other = 0;          // the small body. Merge and Thrown: it does not exist any more
    };

    // Everything that changes with time. A copy of this data is a point to which the time slider can return.
    struct State {
        double time = 0, next = 100; // years: the age of the disc and the length of the next step
        uint64_t random = 1;         // the next random number
        uint32_t names = 0;          // the last number that a planet got
        size_t sown = 0;             // how many of the first bodies exist already

        // The rocks. One number for each ring: Earth masses of all rocks and of the ice in them, and the mean
        // squares of eccentricity and inclination
        std::vector<double> mass, water, e2, i2;
        std::vector<Planet> planets; // sorted by distance
        std::vector<Event> events;   // the last large events
        // For each planet number - 1: the planet that ate this one. 0: it still exists, or it left the system
        std::vector<uint32_t> eater;
        double toStar = 0, thrown = 0, dust = 0, vapour = 0; // rock and ice that left the disc, Earth masses
    };

    State s;

    // The start of the disc. Call reset() after a change.
    double starMass = 1;           // solar masses
    double solids = 1.5;           // rock and ice. 1 = 7.1 g/cm^2 at 1 au, the minimum for our solar system
    double gas = 1;                // 1 = 1700 g/cm^2 at 1 au
    double slope = 1;              // the density falls with distance^-slope. Measured discs have about 1
    double inner = .3, outer = 35; // edges in au
    double lifetime = 4;           // time until the star blows the gas away, million years
    double rockSize = 2;           // diameter of the rocks, km
    double migration = 0; // speed at which the gas moves planets to the star. 1 = full speed of the theory
    bool grazing = true; // false: two planets that hit each other always become one (as in older simulations)

    void reset(uint64_t seed);
    void step(); // one step of s.next years

    // The rings
    double place(int ring) const { return at[ring]; } // distance from the star, au

    int ringAt(double a) const;      // the ring at this distance. The result is always a valid number
    double left(int ring) const;     // rocks now / rocks at the start
    double solidNow(double a) const; // rocks at this distance now, g/cm^2
    double solidStart(double a) const;
    double gasNow(double a) const;    // gas at this distance now, g/cm^2
    double gasLeft() const;           // gas now / gas at the start, for the complete disc
    double thickness(double a) const; // height of the gas / distance from the star
    double snowLine() const;          // outside of this distance (au) water is ice
    double rockMass() const;          // mass of one rock, kg
    double breakSpeed() const;        // two rocks break when they hit each other with this speed, m/s
    // The gas moves the rocks of a ring to the star with this speed, au/year. sigma: gas there, g/cm^2
    double driftSpeed(int ring, double sigma) const;

    // The planets
    static double radius(const Planet &p); // Earth radii
    // A rock that comes so near to the planet falls down (Earth radii). e = its eccentricity / Hill radius
    double catchRadius(const Planet &p, double e) const;
    double hill(double mass) const; // Hill radius / distance: inside, the planet pulls more than the star
    double isolationMass(double a) const; // mass of a planet that ate all rocks of its zone
    // Years until the orbits of two planets cross
    double crossingTime(const Planet &p, const Planet &q) const;
    double gapDepth(const Planet &p) const; // gas at the orbit of the planet / gas without the planet
    double gapWidth(const Planet &p) const; // width of the gap that the planet makes in the gas / distance
    int count(double minMass) const;        // number of planets with at least this mass (Earth masses)
    // Time that the first bodies need to get the given mass, years (Ida & Lin 2004, equation 7)
    double growthTime(double a, double mass) const;
    double totalSolids() const; // all rock and ice, also the parts that left the disc. It must stay constant

    static constexpr double firstMass = 1e-4; // mass of the first bodies: a dwarf planet such as Ceres

private:
    struct Seed {
        double a, time;
    };

    struct Bite { // one planet eats from one ring
        int planet, ring;
        double rate;  // part of the ring for each year
        double eaten; // part of the bite that reaches the planet. The rest flies out of the system
    };

    double uniform(); // random number, 0 <= x < 1
    double keplerSpeed(double a) const;
    double period(double a) const;             // years
    double damping(const Planet &p) const;     // time in which gas and rocks make its orbit circular, years
    double drag(int ring, double sigma) const; // of the gas on the rocks, 1/year
    double capture(const Planet &p) const; // hits / (hits + rocks that the planet throws out of the system)

    void sow();
    void stir(double dt);
    double feed(double dt);
    double drink(double dt);
    void drift(double dt);
    void melt(double dt);
    void grind(double dt);
    void settle(double dt);
    void meet(double dt);
    void encounter(size_t k, bool calmDisc);
    double meetingSpeed(const Planet &p, const Planet &q, double angle) const;
    bool collide(size_t large, size_t small, double speed);
    void throwOut(size_t large, size_t small);
    void remove(size_t k);
    void order();
    void note(const Event &e);

    std::vector<double> at, width, area, first; // of each ring: middle, width (au), area (au^2), first mass
    std::vector<double> air;                    // gas at each ring in the present step, g/cm^2
    std::vector<Seed> seeds;
    std::vector<Bite> bites;
};
} // namespace qc
