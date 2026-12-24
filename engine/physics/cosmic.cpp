#include "cosmic.h"
#include "../core/constants.h"
#include <cmath>
#include <mutex>

namespace qc {
using std::exp;
using std::log;
using std::pow;

// Density from pressure (SI): rho = rho0 + c P^n. Seager et al. 2007, table 3.
// Two corrections for real planets: the light elements and the heat of a metal core make it 8 % less
// dense than pure cold iron, and rock below 23 GPa is olivine and not the dense perovskite form.
static double materialDensity(int layer, double P) {
    P = std::max(P, 0.0);
    switch (layer) {
    case 0:
        return 0.92 * (8300 + 0.00349 * pow(P, 0.528)); // iron
    case 1:
        return P < 23e9 ? 3220 * pow(1 + 4.2 * P / 125e9, 1 / 4.2)
                        : 4100 + 0.00161 * pow(P, 0.541); // olivine, perovskite
    case 2:
        return 1460 + 0.00311 * pow(P, 0.513); // water ice
    default:
        return std::max(0.2, std::sqrt(P / 2.0e5)); // cool H/He, polytrope with n = 1
    }
}

// Integrates one planet from the centre outwards with the 4th-order Runge-Kutta method (RK4).
// The variable is the enclosed mass m: dr/dm = 1/(4 pi r^2 rho), dP/dm = -G m/(4 pi r^4). SI units.
// M: total mass, f: layer mass fractions, Pc: central pressure. keep = true stores the profile.
static Profile integratePlanet(double M, const double f[4], double Pc, bool keep) {
    Profile p;
    // edge[i] is the enclosed mass at the outer limit of layer i. Iron is at the centre, gas is outside.
    double edge[4], s = 0;
    for (int i = 0; i < 4; ++i) {
        s += f[i];
        edge[i] = s * M;
    }
    // Returns the layer number at enclosed mass m.
    auto layer = [&](double m) {
        for (int i = 0; i < 3; ++i)
            if (m < edge[i]) return i;
        return 3;
    };
    // Start at a small central sphere, because the equations divide by r.
    double m = M * 1e-9, P = Pc, r = std::cbrt(3 * m / (4 * k::pi * materialDensity(layer(m), Pc)));
    p.centralP = Pc;
    p.centralRho = materialDensity(layer(0), Pc);
    // Mass conservation: change of radius for each unit of mass.
    auto dr = [&](double m, double r, double P) {
        return 1 / (4 * k::pi * r * r * materialDensity(layer(m), P));
    };
    // Hydrostatic equilibrium: change of pressure for each unit of mass.
    auto dP = [&](double m, double r) { return -k::G * m / (4 * k::pi * r * r * r * r); };
    while (m < M && P > 0) {
        // Small mass steps near the centre and near the surface, where the values change quickly.
        double dm = std::min({m * 0.05, M * 0.004, M - m});
        if (M - m < 0.02 * M) dm = std::min(dm, std::max((M - m) * 0.2, M * 1e-7));
        // The four RK4 slopes: k is for the radius, q is for the pressure.
        double k1 = dr(m, r, P), q1 = dP(m, r), k2 = dr(m + dm / 2, r + dm / 2 * k1, P + dm / 2 * q1),
               q2 = dP(m + dm / 2, r + dm / 2 * k1);
        double k3 = dr(m + dm / 2, r + dm / 2 * k2, P + dm / 2 * q2), q3 = dP(m + dm / 2, r + dm / 2 * k2),
               k4 = dr(m + dm, r + dm * k3, P + dm * q3), q4 = dP(m + dm, r + dm * k3);
        if (keep) {
            p.r.push_back(r);
            p.m.push_back(m);
            p.P.push_back(P);
            p.rho.push_back(materialDensity(layer(m), P));
        }
        r += dm / 6 * (k1 + 2 * k2 + 2 * k3 + k4);
        P += dm / 6 * (q1 + 2 * q2 + 2 * q3 + q4);
        m += dm;
        if (dm < M * 2e-7 && M - m < M * 1e-7) break;
    }
    p.radius = r;
    p.mass = m;
    // The returned mass is a signal for the search. Below M: Pc is too low. Above M: Pc is too high.
    if (P <= 0)
        p.mass = std::min(m, M * 0.999999);
    else
        p.mass = M * 1.000001;
    return p;
}

// Shooting method: bisection on the central pressure until the surface is at mass M (kg).
Profile planetStructure(double M, Layers l) {
    double f[4] = {l.iron, l.rock, l.water, l.gas}, s = f[0] + f[1] + f[2] + f[3];
    // Make the sum of the fractions equal to 1.
    for (auto &x : f) x /= s;
    // Search in log(Pc), from 1e3 to 1e18 Pa, because the pressure range is very large.
    double lo = log(1e3), hi = log(1e18);
    for (int i = 0; i < 60; ++i) {
        double c = (lo + hi) / 2;
        (integratePlanet(M, f, exp(c), false).mass < M ? lo : hi) = c;
    }
    auto p = integratePlanet(M, f, exp(hi), true);
    p.mass = M;
    return p;
}

// Common integrator for compact stars. eos: pressure -> density (total energy density / c^2).
// Integrates outwards from the centre with the midpoint method, until the pressure is almost 0.
// relativity = true uses the Tolman-Oppenheimer-Volkoff equation. Else it uses Newtonian gravity.
template <class Eos>
static Profile compact(double Pc, Eos rhoOf, bool relativity) {
    Profile p;
    double rc = rhoOf(Pc), r = 1, P = Pc, m = 4 / 3. * k::pi * rc;
    p.centralP = Pc;
    p.centralRho = rc;
    double c2 = k::c * k::c;
    // Pressure gradient dP/dr. TOV adds the gravity of pressure and the curvature of space.
    auto dP = [&](double r, double m, double P) {
        double rho = rhoOf(P);
        if (!relativity) return -k::G * m * rho / (r * r);
        return -k::G * (rho + P / c2) * (m + 4 * k::pi * r * r * r * P / c2) /
               (r * r * (1 - 2 * k::G * m / (r * c2)));
    };
    while (P > Pc * 1e-12) {
        // The step follows the pressure scale height P / |dP/dr|, thus the thin surface gets small steps.
        double scale = P / std::abs(dP(r, m, P)), h = std::min(0.05 * scale, 0.02 * r + 10);
        // Mass of a thin shell for each unit of radius.
        auto dm = [&](double r, double P) { return 4 * k::pi * r * r * rhoOf(P); };
        double a1 = dP(r, m, P), b1 = dm(r, P), a2 = dP(r + h / 2, m + h / 2 * b1, P + h / 2 * a1),
               b2 = dm(r + h / 2, P + h / 2 * a1);
        p.r.push_back(r);
        p.m.push_back(m);
        p.P.push_back(P);
        p.rho.push_back(rhoOf(P));
        r += h;
        m += h * b2;
        P += h * a2;
        if (p.r.size() > 20000) break;
    }
    p.radius = r;
    p.mass = m;
    return p;
}

// Chandrasekhar equation of state: pressure (Pa) of a cold, degenerate electron gas.
static double wdPressure(double x) { // degenerate electrons, x = Fermi momentum / (m_e c)
    double A = pow(k::me, 4) * pow(k::c, 5) / (24 * k::pi * k::pi * pow(k::hbar, 3));
    // Small x: use the first term of the series. The full formula loses accuracy here.
    if (x < 0.02) return A * 8 / 5. * pow(x, 5);
    return A * (x * (2 * x * x - 3) * std::sqrt(1 + x * x) + 3 * std::asinh(x));
}

// Structure of a white dwarf with central density rhoc (kg/m^3).
// mue is the number of nucleons for each electron (2 for carbon and oxygen).
Profile whiteDwarf(double rhoc, double mue) {
    double B = mue * k::mp * pow(k::me * k::c / k::hbar, 3) / (3 * k::pi * k::pi); // rho = B x^3
    // Inverts wdPressure to get the density (kg/m^3) at pressure P.
    auto rhoOf = [&](double P) { // Newton iteration for x(P)
        if (P <= 0) return 1e-10;
        // Get the constant A of wdPressure back from its value at x = 1.
        double A = wdPressure(1) / (std::sqrt(2) * -1 + 3 * std::asinh(1.0));
        // Start value: the smaller of the non-relativistic and the relativistic approximation.
        double x = std::min(pow(P * 5 / (8 * A), 0.2), pow(P / (2 * A), 0.25) + 1);
        for (int i = 0; i < 12; ++i) {
            // Newton step. The divisor is dP/dx. The limit keeps x positive.
            double d = (wdPressure(x) - P) / (A * 8 * pow(x, 4) / std::sqrt(1 + x * x));
            x = std::max(x - d, x * 0.2);
            if (std::abs(d) < 1e-10 * x) break;
        }
        return B * x * x * x;
    };
    return compact(wdPressure(std::cbrt(rhoc / B)), rhoOf, false);
}

// SLy equation of state as a piecewise polytrope: Read et al. (2009). CGS units inside.
struct NsEos {
    // c^2 in cm^2/s^2.
    static constexpr double c2 = k::c * k::c * 1e4;
    // Piece i: P = K[i] rho^G[i]. rho[i] is the lower density limit, P[i] the pressure there.
    // a[i] makes the energy density continuous between the pieces.
    double K[7], G[7] = {1.58425, 1.28733, 0.62223, 1.35692, 3.005, 2.988, 2.851}, rho[8], a[7], P[8];

    // Calculates the constants of all pieces, such that the pressure is continuous at each limit.
    NsEos() {
        double lim[] = {0, 2.44034e7, 3.78358e11, 2.62780e12, 0, pow(10, 14.7), 1e15, 1e18};
        // The first 4 pieces are the crust.
        K[3] = 3.99874e-8 * c2;
        // p1: pressure at 10^14.7 g/cm^3. It sets the first piece of the core.
        double p1 = pow(10, 34.384);
        K[4] = p1 / pow(lim[5], G[4]);
        // The crust ends where the pressure of the crust and of the core are equal.
        lim[4] = pow(K[3] / K[4], 1 / (G[4] - G[3]));
        for (int i = 0; i < 8; ++i) rho[i] = lim[i];
        for (int i = 5; i < 7; ++i) K[i] = K[i - 1] * pow(rho[i], G[i - 1] - G[i]);
        for (int i = 2; i >= 0; --i) K[i] = K[i + 1] * pow(rho[i + 1], G[i + 1] - G[i]);
        a[0] = 0;
        for (int i = 1; i < 7; ++i)
            a[i] = a[i - 1] + K[i - 1] / c2 * pow(rho[i], G[i - 1] - 1) / (G[i - 1] - 1) -
                   K[i] / c2 * pow(rho[i], G[i] - 1) / (G[i] - 1);
        for (int i = 0; i < 8; ++i) P[i] = i ? K[i - 1] * pow(rho[i], G[i - 1]) : 0;
    }

    // Total energy density / c^2 (g/cm^3) at pressure p (dyn/cm^2). It includes the internal energy.
    double energyDensity(double p) const {
        if (p <= 0) return 1e-9;
        int i = 0;
        while (i < 6 && p > P[i + 1]) ++i;
        double r = pow(p / K[i], 1 / G[i]);
        return (1 + a[i]) * r + p / (c2 * (G[i] - 1));
    }

    // Pressure (dyn/cm^2) at rest-mass density r (g/cm^3).
    double pressure(double r) const {
        int i = 0;
        while (i < 6 && r > rho[i + 1]) ++i;
        return K[i] * pow(r, G[i]);
    }
};

// Structure of a neutron star. rhoc (kg/m^3) sets the central pressure through pressure().
Profile neutronStar(double rhoc) {
    // The code changes units: kg/m^3 to g/cm^3 (1e-3), dyn/cm^2 to Pa (0.1), and back.
    static const NsEos eos;
    return compact(
        eos.pressure(rhoc * 1e-3) * 0.1, [&](double P) { return eos.energyDensity(P * 10) * 1000; }, true);
}

// Returns the radius (m) for mass M (kg) from a mass-radius table, with linear interpolation.
// The first call builds the table from models with central density lo to hi. Returns 0 if M is too large.
static double radiusFromTable(double M, Profile (*make)(double), double lo, double hi,
                              std::vector<std::pair<double, double>> &tab, std::once_flag &once) {
    // call_once builds the table only one time, also when many threads call at the same time.
    std::call_once(once, [&] {
        double best = 0;
        for (int i = 0; i <= 60; ++i) {
            auto p = make(lo * pow(hi / lo, i / 60.0));
            // Stop at the maximum mass. Stars beyond this point are not stable.
            if (p.mass <= best) break;
            best = p.mass;
            tab.push_back({p.mass, p.radius});
        }
    });
    if (M > tab.back().first) return 0;
    if (M <= tab[0].first) return tab[0].second;
    for (size_t i = 1; i < tab.size(); ++i)
        if (M <= tab[i].first) {
            double f = (M - tab[i - 1].first) / (tab[i].first - tab[i - 1].first);
            return tab[i - 1].second + f * (tab[i].second - tab[i - 1].second);
        }
    return 0;
}

// Radius (m) of a white dwarf of mass M (kg). 0: too heavy.
double whiteDwarfRadius(double M) {
    static std::vector<std::pair<double, double>> t;
    static std::once_flag f;
    return radiusFromTable(M, [](double r) { return whiteDwarf(r); }, 1e8, 1e14, t, f);
}

// Radius (m) of a neutron star of mass M (kg). 0: too heavy.
double neutronStarRadius(double M) {
    static std::vector<std::pair<double, double>> t;
    static std::once_flag f;
    return radiusFromTable(M, neutronStar, 5e17, 4e18, t, f);
}

// Luminosity of a new main-sequence star, in solar units. m in solar masses. Fit of Tout et al.
double starLuminosity(double m) {
    return (0.39704170 * pow(m, 5.5) + 8.52762600 * pow(m, 11)) /
           (0.00025546 + pow(m, 3) + 5.43288900 * pow(m, 5) + 5.56357900 * pow(m, 7) +
            0.78866060 * pow(m, 8) + 0.00586685 * pow(m, 9.5));
}

// Radius of a new main-sequence star, in solar radii. Fit of Tout et al.
double starRadius(double m) {
    return (1.71535900 * pow(m, 2.5) + 6.59778800 * pow(m, 6.5) + 10.08855000 * pow(m, 11) +
            1.01249500 * pow(m, 19) + 0.07490166 * pow(m, 19.5)) /
           (0.01077422 + 3.08223400 * m * m + 17.84778000 * pow(m, 8.5) + pow(m, 18.5) +
            0.00022582 * pow(m, 19.5));
}

// Surface temperature (K) from the Stefan-Boltzmann law: L = 4 pi R^2 sigma T^4.
double starTemperature(double m) {
    double R = starRadius(m) * k::Rsun;
    return pow(starLuminosity(m) * k::Lsun / (4 * k::pi * R * R * k::sigmaSB), 0.25);
}

// Main-sequence lifetime in million years. Fit of Hurley et al.
double starLifetimeMyr(double m) {
    return (1593.890 + 2706.708 * pow(m, 4) + 146.6143 * pow(m, 5.5) + pow(m, 7)) /
           (0.04141960 * m * m + 0.3426349 * pow(m, 7));
}

// Radius of the event horizon, 2 G M / c^2 (m).
double schwarzschildRadius(double M) { return 2 * k::G * M / (k::c * k::c); }

// Temperature of the Hawking radiation, hbar c^3 / (8 pi G M kB), in K.
double hawkingTemperature(double M) { return k::hbar * pow(k::c, 3) / (8 * k::pi * k::G * M * k::kB); }

// Changes element mass fractions into the layer fractions of a planet: iron, rock, water and gas.
Layers layersFromElements(const std::vector<std::pair<std::string, double>> &mix) {
    // Sort the elements into the minerals that they make: metal, MgO/SiO2 rock, H2O, and H/He gas.
    double m[8] = {}; // H He C O Mg Si Fe other
    // Put each element into its group.
    for (auto &[s, f] : mix) {
        int i = s == "H"                               ? 0
                : s == "He"                            ? 1
                : s == "C"                             ? 2
                : s == "O"                             ? 3
                : s == "Mg"                            ? 4
                : s == "Si"                            ? 5
                : (s == "Fe" || s == "Ni" || s == "S") ? 6
                                                       : 7;
        m[i] += f;
    }
    Layers l;
    l.iron = m[6];
    // The factors are mass of O for each mass of Mg (in MgO) and of Si (in SiO2).
    double oxy = m[3], use = std::min(oxy, m[4] * 0.6583 + m[5] * 1.1392); // oxygen in MgO and SiO2
    l.rock = m[4] + m[5] + m[2] + m[7] + use;
    oxy -= use;
    // Water has 7.936 g of O and 8.936 g in total for each 1 g of H.
    double hyd = std::min(m[0], oxy / 7.936); // hydrogen in H2O
    l.water = hyd * 8.936;
    oxy -= hyd * 7.936;
    l.iron += oxy;
    l.gas = m[0] - hyd + m[1]; // the remaining oxygen makes iron oxide
    double s = l.iron + l.rock + l.water + l.gas;
    if (s <= 0) return {};
    l.iron /= s;
    l.rock /= s;
    l.water /= s;
    l.gas /= s;
    return l;
}

// M in kg, mix = element mass fractions, age in million years.
ObjectState composeObject(double M, const std::vector<std::pair<std::string, double>> &mix, double age) {
    ObjectState o{};
    o.mass = M;
    o.layers = layersFromElements(mix);
    double m = M / k::Msun, gas = o.layers.gas;
    // Adds the mean density and the thermal luminosity, then returns the object.
    auto finish = [&] {
        o.rho = o.mass / (4 / 3. * k::pi * pow(o.radius, 3));
        o.luminosity = 4 * k::pi * o.radius * o.radius * k::sigmaSB * pow(o.temperature, 4);
        return o;
    };
    // Makes the object a black hole with the detail text d.
    auto hole = [&](const char *d) {
        o.kind = "Black hole";
        o.phase = "No force can stop the collapse";
        o.detail = d;
        o.radius = schwarzschildRadius(o.mass);
        o.temperature = hawkingTemperature(o.mass);
        return finish();
    };
    if (m < 0.0124) { // below 13 Jupiter masses: no fusion
        auto p = planetStructure(M, o.layers);
        o.radius = p.radius;
        o.temperature = 255;
        double e = M / k::Mearth;
        if (o.radius < 2.0e5) {
            o.kind = "Asteroid";
            o.phase = "Gravity is too weak to make it round";
        } else if (gas > 0.5) {
            o.kind = "Gas giant";
            o.phase = "Hydrogen becomes a metal near the centre";
        } else if (gas > 0.02) {
            o.kind = "Ice giant / mini-Neptune";
            o.phase = "Rock and ice below a gas envelope";
        } else if (o.layers.water > 0.1) {
            o.kind = "Ocean planet";
            o.phase = "High-pressure ice below a deep ocean";
        } else {
            o.kind = e > 1.8 ? "Super-Earth" : e < 0.05 ? "Dwarf planet / moon" : "Rocky planet";
            o.phase = "Metal core and rock mantle";
        }
        o.detail = "Hydrostatic equilibrium, Seager et al. 2007";
        return finish();
    }
    if (gas < 0.3) { // no hydrogen fuel: only degeneracy pressure can hold the object
        // Try white dwarf, then neutron star, then black hole.
        double w = whiteDwarfRadius(M);
        if (w > 0) {
            o.kind = "White dwarf";
            o.phase = "Electron degeneracy pressure";
            o.radius = w;
            // Simple cooling approximation: the temperature falls slowly with age.
            o.temperature = 2.5e4 / pow(1 + age / 100, 0.35);
            o.detail = "Chandrasekhar equation of state";
            return finish();
        }
        double n = neutronStarRadius(M);
        if (n > 0) {
            o.kind = "Neutron star";
            o.phase = "Above the Chandrasekhar limit";
            o.radius = n;
            o.temperature = 1e6;
            o.detail = "TOV equation, SLy matter";
            return finish();
        }
        return hole("Above the TOV limit of 2.05 solar masses");
    }
    if (m < 0.075) {
        o.kind = "Brown dwarf";
        o.phase = "It fuses deuterium only";
        o.radius = k::Rjup;
        o.temperature = std::max(300.0, 2800 * pow(m / 0.075, 0.83) * pow(std::max(age, 1.0) / 100, -0.32));
        o.temperature = std::min(o.temperature, 2900.0);
        o.detail = "Cooling law, Burrows et al. 2001";
        return finish();
    }
    if (m > 300) return hole("Direct collapse. No stable star has this mass");
    double life = starLifetimeMyr(m);
    if (age < life) { // the star brightens while helium collects in its core
        // x is the used part of the lifetime. L and R grow with x.
        double x = age / life, L = starLuminosity(m) * (1 + 0.8 * x + 0.5 * x * x * x),
               R = starRadius(m) * (1 + 0.25 * x + 0.2 * pow(x, 4));
        o.kind = m < 0.45  ? "Red dwarf star"
                 : m < 0.8 ? "Orange dwarf star"
                 : m < 1.2 ? "Yellow dwarf star"
                 : m < 8   ? "Bright main-sequence star"
                           : "Blue giant star";
        o.phase = "It fuses hydrogen to helium";
        o.radius = R * k::Rsun;
        o.temperature = pow(L * k::Lsun / (4 * k::pi * o.radius * o.radius * k::sigmaSB), 0.25);
        o.detail = "ZAMS fit, Tout et al. 1996";
        return finish();
    }
    if (age < life * 1.12) {
        // x goes from 0 to 1 during the giant phase (12 % of the main-sequence lifetime).
        double x = (age / life - 1) / 0.12;
        o.kind = m < 8 ? "Red giant star" : "Red supergiant star";
        o.phase = "It fuses helium to carbon and oxygen";
        double L = starLuminosity(m) * (m < 8 ? pow(10, 1 + 2.2 * x) : 3);
        o.temperature = 4800 - 1500 * x;
        // Stefan-Boltzmann law, solved for the radius.
        o.radius = std::sqrt(L * k::Lsun / (4 * k::pi * k::sigmaSB)) / (o.temperature * o.temperature);
        o.detail = "Approximate giant phase";
        return finish();
    }
    double rem; // mass that stays after the end of fusion
    if (m < 8) {
        // Linear relation between the start mass and the white dwarf mass (solar masses).
        rem = 0.109 * m + 0.394;
        o.mass = std::min(rem, 1.35) * k::Msun;
        o.kind = "White dwarf";
        o.phase = "Remnant. The outer gas made a planetary nebula";
        o.radius = whiteDwarfRadius(o.mass);
        o.temperature = std::max(4000.0, 1e5 * pow(1 + (age - life * 1.12) / 1.0, -0.35));
        o.detail = "Initial-final mass relation, Kalirai et al. 2008";
        return finish();
    }
    if (m < 22) {
        // Neutron star mass grows linearly with the start mass.
        rem = 1.2 + 0.04 * (m - 8);
        o.mass = rem * k::Msun;
        o.kind = "Neutron star";
        o.phase = "Remnant of a core-collapse supernova";
        o.radius = neutronStarRadius(o.mass);
        o.temperature = 1e6;
        o.detail = "TOV equation, SLy matter";
        return finish();
    }
    o.mass = 0.35 * m * k::Msun;
    return hole("Remnant of a very heavy star");
}

// Name of species i in the composition array x.
const char *Burn::speciesName(int i) {
    static const char *n[] = {"H", "He", "C", "O", "Ne", "Mg", "Si", "Fe/Ni"};
    return n[i];
}

// Name of reaction i in the array power.
const char *Burn::reactionName(int i) {
    static const char *n[] = {"pp chain",       "CNO cycle",    "Triple alpha",   "C + He > O",
                              "Carbon burning", "Neon burning", "Oxygen burning", "Silicon burning"};
    return n[i];
}

// Energy release in J/kg when a mass of 1 kg burns. The values are from the AME2020 nuclear masses.
static const double burnEnergy[8] = {6.4e14, 6.0e14, 5.85e13, 4.32e13, 5.6e13, 1.1e13, 5.0e13, 1.9e13};

// Fills power[] with the energy production of each reaction at the present T, rho and composition.
void Burn::rates() { // the formulas use g, cm, erg: rho in g/cm^3. 1 erg/g/s = 1e-4 W/kg
    // t9 and t8 are T in units of 10^9 K and 10^8 K. d is the density in g/cm^3.
    double t9 = T / 1e9, t8 = T / 1e8, d = rho / 1000, t13 = std::cbrt(t9), t23 = t13 * t13;
    auto &p = power;
    double screen = std::min(3.0, exp(0.188 * std::sqrt(d) * pow(T / 1e6, -1.5))); // weak electron screening
    double psi = 1 + 0.5 * exp(-pow((T / 1e7 - 1.9) / 0.6, 2)); // extra energy of the ppII chain
    // pp chain. The exp term is the probability that the nuclei go through the Coulomb barrier.
    p[0] = 2.57e4 * psi * screen * d * x[H] * x[H] / t23 * exp(-3.381 / t13) *
           (1 + 3.82 * t9 + 1.51 * t9 * t9 + 0.144 * pow(t9, 3));
    // CNO cycle: the carbon and oxygen nuclei are catalysts.
    double cno = std::max(0.0, x[C] + 0.7 * x[O]);
    p[1] = 8.24e25 * std::max(0.05, 1 - 2.0 * t9 + 3.41 * t9 * t9 - 2.43 * pow(t9, 3)) * cno * x[H] * d /
           t23 * exp(-15.231 / t13 - pow(t9 / 0.8, 2));
    // Triple alpha: 3 He make C. The rate changes very quickly with T.
    p[2] = 5.09e11 * d * d * pow(x[He], 3) * pow(t8, -3) * exp(-44.027 / t8);
    // C + He makes O. g is a correction factor of this rate.
    double g = (1 + 0.134 * pow(t8, 2 / 3.)) / (1 + 0.017 * pow(t8, 2 / 3.));
    p[3] = 1.3e27 * x[C] * x[He] * d / (t8 * t8) * g * g * exp(-69.20 / std::cbrt(t8));
    // C + C burning. ta is a corrected temperature.
    double ta = t9 / (1 + 0.0396 * t9);
    p[4] = 1.86e43 * d * x[C] * x[C] * pow(t9, -1.5) * pow(ta, 5 / 6.) *
           exp(-84.165 / std::cbrt(ta) - 2.12e-3 * pow(t9, 3));
    // O + O burning.
    p[6] = 2.14e53 * d * x[O] * x[O] / t23 *
           exp(-135.93 / t13 - 0.629 * t23 - 0.445 * t23 * t23 + 0.0103 * t9 * t9);
    // Change erg/g/s into W/kg.
    for (auto &v : p) v *= 1e-4;
    // Neon and silicon burn when hot photons break nuclei. These two rates are approximate: the
    // exponent is the photon energy threshold, and the factor gives the known burn time (1 year, 1 day).
    p[5] = burnEnergy[5] * x[Ne] * 2.5e8 * exp(-54.89 / t9);
    p[7] = burnEnergy[7] * x[Si] * 5e12 * exp(-142.07 / t9);
}

// Moves the composition forward by dt seconds with explicit Euler sub-steps.
// The step size adapts to the fastest reaction. At most 4000 sub-steps.
double Burn::advance(double dt) {
    // fuel -> product for each reaction. CNO elements are catalysts, thus only H becomes He.
    static const int from[8] = {H, H, He, He, C, Ne, O, Si}, to[8] = {He, He, C, O, Ne, Mg, Si, Fe};
    int n = 0;
    for (; n < 4000 && dt > 0; ++n) {
        rates();
        double h = dt;
        // Limit the step: each fuel loses 5 % or less of its mass fraction.
        for (int i = 0; i < 8; ++i) {
            double loss = power[i] / burnEnergy[i];
            if (loss > 0 && x[from[i]] > 1e-12) h = std::min(h, 0.05 * std::max(x[from[i]], 1e-4) / loss);
        }
        // dm is the mass fraction that reaction i moves from fuel to product.
        for (int i = 0; i < 8; ++i) {
            double dm = std::min(power[i] / burnEnergy[i] * h, x[from[i]] * 0.5);
            if (i == 3) { // one He (4) joins one C (12) and makes O (16): 1/4 of the fuel is He, 3/4 is C
                dm = std::min(dm, x[C] * 0.5);
                x[He] -= dm / 4;
                x[C] -= dm * 3 / 4;
            } else
                x[from[i]] -= dm;
            x[to[i]] += dm;
            released += dm * burnEnergy[i];
        }
        dt -= h;
        time += h;
    }
    // Make power[] agree with the final composition.
    rates();
    return n;
}

// --- Milky Way. At the Sun: bulge 5 %, disc 60 % and halo 35 % of v^2 (Bovy 2015, MWPotential2014).
// Shape of v^2(R) of a Hernquist bulge with scale length a = 0.5 kpc (without the constant G M).
static double vb(double R) {
    double a = 0.5;
    return R / ((R + a) * (R + a));
} // Hernquist bulge

// Shape of v^2(R) in the plane of a Miyamoto-Nagai disc. s = a + b = 3.0 + 0.28 kpc.
static double vd(double R) {
    double s = 3.0 + 0.28;
    return R * R / pow(R * R + s * s, 1.5);
} // Miyamoto-Nagai disc

// Shape of v^2(R) of a Navarro-Frenk-White (NFW) halo with scale radius 16 kpc.
static double vh(double R) {
    double x = R / 16;
    return (log(1 + x) - x / (1 + x)) / x;
} // NFW dark-matter halo

// Speed of a circular orbit at radius R (kpc), in km/s. The speeds add as squares.
// Each part is scaled so that it gives its share of v0^2 at the Sun.
double GalaxyModel::circularVelocity(double R) const {
    R = std::max(R, 1e-4);
    return v0 * std::sqrt(0.05 * bulge * vb(R) / vb(sunR) + 0.60 * disc * vd(R) / vd(sunR) +
                          0.35 * halo * vh(R) / vh(sunR));
}

// Gravitational potential at radius R and height z (kpc), in (km/s)^2. Sum of the three parts.
double GalaxyModel::potential(double R, double z) const {
    double r = std::max(1e-4, std::sqrt(R * R + z * z)), s = 3.0 + std::sqrt(z * z + 0.28 * 0.28),
           q = v0 * v0;
    return -q * (0.05 * bulge / vb(sunR) / (r + 0.5) + 0.60 * disc / vd(sunR) / std::sqrt(R * R + s * s) +
                 0.35 * halo / vh(sunR) * log(1 + r / 16) / (r / 16));
}

// Angular speed of a circular orbit, in rad/Gyr.
double GalaxyModel::omega(double R) const {
    return circularVelocity(R) / std::max(R, 1e-4) * kmskpc_to_radGyr;
}

// A central difference gives the derivative. Result in rad/Gyr.
double GalaxyModel::kappa(double R) const { // epicycle frequency: kappa^2 = R d(omega^2)/dR + 4 omega^2
    double h = R * 1e-3, a = omega(R + h), b = omega(R - h), w = omega(R);
    return std::sqrt(std::max(0.0, R * (a * a - b * b) / (2 * h) + 4 * w * w));
}

// Vertical frequency: nu^2 = d^2(potential)/dz^2 at z = 0. A central difference gives the derivative.
double GalaxyModel::nu(double R) const {
    double h = 0.01;
    return std::sqrt(std::max(0.0, (potential(R, h) - 2 * potential(R, 0) + potential(R, -h)) / (h * h))) *
           kmskpc_to_radGyr;
}

// Mass inside radius R from v^2 = G M / R (correct for a sphere). G = 4.30091e-6 kpc (km/s)^2 / Msun.
double GalaxyModel::enclosedMass(double R) const {
    double v = circularVelocity(R);
    return v * v * R / 4.30091e-6;
}
} // namespace qc
