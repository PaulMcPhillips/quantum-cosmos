// What happens when two objects hit each other. These functions only calculate the result from the masses,
// the sizes, the speed and the angle. The sandbox (sandbox.h) then changes the objects.
//
// The laws are fits to many published computer simulations of collisions:
//   Leinhardt & Stewart (2012): size of the largest pieces for rock and ice, from 1 km to large planets
//   Genda, Kokubo & Ida (2012): largest speed at which two planets become one after a grazing hit
//   Canup (2008):               mass that goes into orbit after a slow giant impact
//   Ida, Canup & Stewart (1997): mass of the moon that grows from a disc
//   Glebbeek and others (2013): mass that two stars lose when they become one
//   Tichy & Marronetti (2008), Gonzalez and others (2007): two black holes
#pragma once

namespace qc {
struct Impact {
    double M, R; // target: the heavier object. Mass in kg, radius in m
    double m, r; // projectile: the lighter object
    double V;    // speed at the contact in m/s
    double b;    // sine of the impact angle. 0 = head-on, 1 = the surfaces only touch
};

enum class Crash {
    Merge,     // one object remains
    HitAndRun, // the two objects continue after a grazing hit
    Accretion, // the target grows, but a part of the projectile escapes
    Erosion,   // the target loses mass
    Shatter    // the largest piece has less than 10 % of the mass
};

struct Aftermath {
    Crash type = Crash::Merge;
    double largest = 1, second = 0; // masses of the two largest pieces as parts of the total mass
    double energy = 0;              // energy of the impact for each kg of the total mass (Q_R), J/kg
    double limit = 0;      // energy at which the largest piece has half of the total mass (Q*_RD), J/kg
    double escape = 0;     // speed that two objects have at least when they fall together, m/s
    double mergeSpeed = 0; // a grazing hit that is slower than this ends as one object, m/s
    double touching = 1;   // part of the projectile that hits the target
};

Aftermath crash(const Impact &i);

// Part of the total mass that goes into orbit after a slow giant impact between two planets.
double discFraction(const Impact &i);
// Mass of the moon as a part of the mass of the disc. `spin` is the angular momentum for each kg in units of
// sqrt(G M a), where a is the Roche limit. `escaped` is the part of the disc that leaves the planet.
double moonFraction(double spin, double escaped);

// Part of the total mass that two stars lose when they become one. q = smaller mass / larger mass.
double starLoss(double q);

// Two black holes become one. Gravitational waves take energy and momentum away.
struct HoleMerger {
    double mass; // mass of the new black hole / total mass before
    double spin; // 0 = no rotation, 1 = the fastest possible rotation
    double kick; // speed of the new black hole in km/s
};

HoleMerger mergeHoles(double q);
} // namespace qc
