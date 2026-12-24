// Quantum mechanics of atoms: orbitals, energy levels, transitions and electron structure.
#pragma once
#include "../core/util.h"
#include <complex>
#include <map>

namespace qc {
// Radial wave function R(r) of a one-electron atom with nuclear charge Z. r is in Bohr radii.
double radialWave(int n, int l, double Z, double r);
// Spherical harmonic Y_lm without the factor exp(i m phi). It includes the normalisation.
double harmonicTheta(int l, int m, double cosTheta);
std::complex<double> orbital(int n, int l, int m, double Z, dvec3 p); // psi at p (Bohr radii)
double levelEnergy(double Z, int n);                                  // eV
double meanRadius(int n, int l, double Z);                            // Bohr radii
// Spontaneous emission rate (1/s) from the electric dipole matrix element. 0 = forbidden.
double emissionRate(double Z, int n1, int l1, int n2, int l2);

struct Subshell {
    int n, l, electrons;
    double zEff;
};

struct Element {
    int z = 0;
    std::string symbol, name, config, state, group;
    double weight = 0;
    vec3 colour{1};
    double chi = 0; // Pauling electronegativity
    double radiusPm = 0, ionisation = 0, density = 0, melt = 0, boil = 0;
    std::vector<Subshell> shells;
};

struct Nuclide {
    int z, n;
    std::string symbol;
    double massExcess, bindingPerA;
    bool measured;
}; // keV

class AtomData { // The periodic table and the AME2020 table of nuclei
public:
    bool load(const std::string &folder);
    std::vector<Element> elements; // index 0 is hydrogen
    const Element *bySymbol(const std::string &s) const;
    const Nuclide *nuclide(int z, int n) const;
    double
    binding(int z, int n,
            bool *measured = nullptr) const; // MeV. It uses the Weizsacker formula when no data exists.
    double qValue(std::vector<std::pair<int, int>> in,
                  std::vector<std::pair<int, int>> out) const; // MeV released, (z, n) pairs
    std::string decayMode(int z, int n) const;                 // from the energy balance of each decay
    int stableNeutrons(int z) const; // the neutron number with the most binding energy per nucleon
private:
    std::map<std::pair<int, int>, Nuclide> table;
};

double weizsacker(int z, int n);                    // MeV, liquid-drop model
double electronDensity(const Element &e, double r); // electrons per cubic Bohr radius, spherical mean
} // namespace qc
