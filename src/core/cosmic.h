// Planets, stars and compact objects: hydrostatic structure, nuclear burning, stellar life,
// and the gravity field of the Milky Way.
#pragma once
#include "atom.h"
#include <array>

namespace qc {
struct Profile {
    std::vector<double> r, m, rho, P;
    double radius = 0, mass = 0, centralP = 0, centralRho = 0;
}; // SI units

// Mass fractions of the layers of a planet.
struct Layers {
    double iron = 0.325, rock = 0.675, water = 0, gas = 0;
};

// Integrates hydrostatic equilibrium, dP/dr = -G m rho / r^2, with the equations of state of
// Seager et al. (2007). It finds the central pressure that gives the correct mass.
Profile planetStructure(double mass, Layers layers);
Profile whiteDwarf(double centralRho, double mue = 2.0); // electron degeneracy pressure (Chandrasekhar)
Profile neutronStar(double centralRho);                  // Tolman-Oppenheimer-Volkoff equation, SLy matter
double whiteDwarfRadius(double massKg);
double neutronStarRadius(double massKg); // 0: too heavy, it collapses
constexpr double chandrasekharMass = 1.44,
                 neutronStarLimit = 2.05; // solar masses (results of the two functions)

// Main-sequence stars. Fits of Tout et al. (1996) and Hurley et al. (2000), solar composition.
double starLuminosity(double m);
double starRadius(double m);
double starTemperature(double m);
double starLifetimeMyr(double m);
double schwarzschildRadius(double massKg);
double hawkingTemperature(double massKg);

struct ObjectState {
    std::string kind, phase, detail;
    double mass, radius, temperature, luminosity, rho;
    Layers layers;
}; // SI

// Selects the type of object from its mass (kg), element mass fractions and age, and calculates it.
ObjectState composeObject(double massKg, const std::vector<std::pair<std::string, double>> &mix,
                          double ageMyr);
Layers layersFromElements(const std::vector<std::pair<std::string, double>> &mix);

// Nuclear burning in the core of a star. Rates: Kippenhahn & Weigert, "Stellar Structure".
struct Burn {
    enum { H, He, C, O, Ne, Mg, Si, Fe, Count };

    std::array<double, Count> x{0.70, 0.28, 0.004, 0.010, 0.002, 0.001, 0.001, 0.002}; // mass fractions
    double T = 1.57e7, rho = 1.5e5, time = 0, released = 0;                            // K, kg/m^3, s, J/kg
    std::array<double, 8> power{}; // W/kg: pp, CNO, 3-alpha, C+He, C+C, Ne, O+O, Si
    void rates();
    double advance(double dt); // returns the number of sub-steps
    static const char *speciesName(int i);
    static const char *reactionName(int i);
};

// Gravity field of the Milky Way (kpc, km/s): bulge + Miyamoto-Nagai disc + dark-matter halo.
struct GalaxyModel {
    double bulge = 1, disc = 1, halo = 1;             // scale factors for the user
    double sunR = 8.178, v0 = 229, patternSpeed = 28; // kpc, km/s, km/s/kpc
    double circularVelocity(double R) const;
    double potential(double R, double z) const;
    double omega(double R) const;
    double kappa(double R) const;
    double nu(double R) const;           // orbit, radial and vertical rates, rad/Gyr
    double enclosedMass(double R) const; // solar masses
};

inline constexpr double kmskpc_to_radGyr = 1.0227121650537077;
} // namespace qc
