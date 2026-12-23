// Protons and neutrons as classical particles with the measured nuclear force.
// Force: Reid soft-core potential (R. V. Reid, 1968), a Pauli repulsion and the Coulomb force.
// Units: femtometre, MeV, fm/c (1 fm/c = 3.3e-24 s). The binding energies come from the AME2020 table,
// because a classical model cannot give them.
#pragma once
#include "atom.h"

namespace qc {
class Nucleus {
public:
    enum Tracer { Electron, Positron, Neutrino, Gamma, FreeNeutron, FreeProton, Alpha };

    struct Ray {
        dvec3 r, v;
        int type;
    };

    struct State {
        std::vector<dvec3> r, v;
        std::vector<char> proton;
        std::vector<int> group;
        std::vector<Ray> rays;
        double time = 0;
        uint64_t steps = 0;
        bool flying = false;
        double touch = -1;
    };

    State s;
    const AtomData *data = nullptr;
    double jitter = 0.2, damping = 0.02, dt = 0.12;
    std::vector<std::string> log;
    bool autoDecay = true;
    void set(int z, int n);
    void collide(int z1, int n1, int z2, int n2, double energyMeV);
    void step(int count);
    int protons() const;
    int neutrons() const;
    std::string label() const;
    void decay();
    void add(bool proton);
    void remove(bool proton);
    static double potential(double r);
    static double effective(double r);
    static double coulombBarrier(int z1, int a1, int z2, int a2);                      // MeV
    static double tunnelProbability(int z1, int a1, int z2, int a2, double energyMeV); // Gamow factor
private:
    void forces();
    std::vector<dvec3> f;
    void note(const std::string &t);
};
} // namespace qc
