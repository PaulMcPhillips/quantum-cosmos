// Physical constants. The values are from CODATA 2018 and the IAU, in SI units
// unless the name gives another unit.
#pragma once

namespace qc::k {
inline constexpr double pi = 3.14159265358979323846;
inline constexpr double c = 299792458.0;          // speed of light, m/s
inline constexpr double c_km = 299792.458;        // speed of light, km/s
inline constexpr double G = 6.67430e-11;          // gravitational constant
inline constexpr double h = 6.62607015e-34;       // Planck constant
inline constexpr double hbar = 1.054571817e-34;   // reduced Planck constant
inline constexpr double kB = 1.380649e-23;        // Boltzmann constant
inline constexpr double kB_eV = 8.617333262e-5;   // Boltzmann constant, eV/K
inline constexpr double sigmaSB = 5.670374419e-8; // Stefan-Boltzmann constant
inline constexpr double me = 9.1093837015e-31;    // electron mass
inline constexpr double mp = 1.67262192369e-27;   // proton mass
inline constexpr double amu = 1.66053906660e-27;  // atomic mass unit
inline constexpr double a0 = 5.29177210903e-11;   // Bohr radius, m
inline constexpr double alpha = 7.2973525693e-3;  // fine-structure constant
inline constexpr double rydberg_eV = 13.605693122994;
inline constexpr double hc_eVnm = 1239.841984; // photon energy (eV) = this / wavelength (nm)
inline constexpr double au_km = 149597870.7;   // astronomical unit, km
inline constexpr double pc_km = 3.0856775814913673e13;
inline constexpr double Msun = 1.98847e30, Rsun = 6.957e8, Lsun = 3.828e26;
inline constexpr double Mearth = 5.9722e24, Rearth = 6.371e6;
inline constexpr double Mjup = 1.89813e27, Rjup = 6.9911e7;
inline constexpr double gmSun_km = 132712440041.93938; // GM of the Sun, km^3/s^2
inline constexpr double day = 86400.0, year = 365.25 * 86400.0;
inline constexpr double J2000 = 2451545.0;                   // Julian date of 2000-01-01 12:00
inline constexpr double epoch = 2460676.5;                   // Julian date of the start states (2025-01-01)
inline constexpr double obliquity = 23.4392911 * pi / 180.0; // tilt of the ecliptic to the equator
} // namespace qc::k
