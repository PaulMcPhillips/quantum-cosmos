// Reactive molecular dynamics. Atoms move by Newton's laws and make or break chemical bonds.
// Units: angstrom, femtosecond, electronvolt, atomic mass unit, elementary charge.
//
// Forces:    Morse bonds with measured bond energies, angle terms (VSEPR shapes),
//            Lennard-Jones (UFF parameters) and electrostatics with partial charges.
// Reactions: line-of-centres collision theory. Two atoms react when the collision energy is
//            more than the barrier. The barrier follows from the bond energies.
// Heat bath: Langevin thermostat.
#pragma once
#include "atom.h"
#include <map>
#include <set>

namespace qc {
struct Bond {
    int a, b;
    int order;
};

struct Molecule {
    std::string formula, name;
    int count = 0;
    double mass = 0;
};

struct Graph {
    std::vector<int> z;
    std::vector<int> charge;
    std::vector<Bond> bonds;
}; // a molecule without positions

class Chem {
public:
    struct State { // everything that the time slider must save
        std::vector<int> z, charge;
        std::vector<dvec3> r, v;
        std::vector<Bond> bonds;
        double time = 0;
        uint64_t stepCount = 0;
    };

    State s;
    const AtomData *data = nullptr;
    double box = 36, temperature = 300, friction = 0.01, dt = 0.5; // side of the cube, K, 1/fs, fs
    bool thermostat = true, reactions = true;
    double barrierScale = 1;
    bool uv = false;
    double uvWavelength = 120, uvRate = 0.5; // nm, absorbed photons per ps
    int formed = 0, broken = 0;              // totals
    std::vector<std::string> log;
    std::vector<double> q; // event text; partial charges

    void clear(double boxSize);
    int add(int z, dvec3 r, int charge = 0);                               // one free atom or ion
    bool addMolecule(const Graph &g, Rng &rng, const dvec3 *at = nullptr); // finds an empty place
    bool addSmiles(const std::string &smiles, Rng &rng, int count = 1);
    static bool parseSmiles(const std::string &text, Graph &g, const AtomData &d);
    void step(int count);

    void neighboursForUi() { neighbours(); } // makes the lists valid after a change

    void relax(int count); // steepest descent, removes bad contacts
    double kineticTemperature() const;
    double potentialEnergy();
    std::vector<Molecule> census() const; // all molecules, sorted by count
    std::string moleculeAt(int atom, std::vector<int> *atoms = nullptr) const;
    double heatReleased() const; // eV: growth of the total bond energy since the start
    int freeValence(int i) const;
    void topologyChanged();
    static double bondEnergy(const AtomData &d, int za, int zb, int order); // eV
    static double bondLength(const AtomData &d, int za, int zb, int order); // angstrom
    static int valence(int z);
    static std::string formulaOf(std::vector<int> z);
    static std::string nameOf(const std::string &formula);

    dvec3 wrap(dvec3 d) const { return d - box * glm::round(d / box); } // nearest periodic image

    static const char *presetName(int i);
    static const char *presetInfo(int i);
    static constexpr int presetCount = 9;
    void preset(int i, uint64_t seed = 1);

private:
    struct Term {
        int a, b;
        double D, r0, al;
    };

    struct Angle {
        int a, c, b;
        double c0, k;
    };

    void forces();
    void neighbours();
    void react();
    void event(const std::string &what);
    double localEnergy(const std::vector<int> &atoms) const;
    void kick(int a, int b, double energy);
    double morse(int za, int zb, int order, double r) const;
    double bondBase = 0;
    std::vector<dvec3> f, listPos;
    std::vector<std::vector<int>> nb, adj;
    std::vector<std::vector<int>> near_;
    std::vector<int> free_;
    std::vector<char> polarH;
    std::vector<Term> terms;
    std::vector<Angle> angles;
    double epot = 0;
    bool dirty = true, listDirty = true;
};
} // namespace qc
