// The step from chemistry to life: membranes that make themselves, and genomes that evolve.
#pragma once
#include "util.h"

namespace qc {
// Coarse-grained lipid membranes. Model: Cooke, Kremer & Deserno, Phys. Rev. E 72, 011506 (2005).
// Each lipid has one head bead and two tail beads. The tails attract each other, which is the
// effect of the water. Reduced units: sigma (about 0.9 nm), epsilon, tau (about 10 ns).
class Membrane {
public:
    struct State {
        std::vector<vec3> r, v;
        double time = 0;
        uint64_t steps = 0;
    };

    State s;
    float box = 32, kT = 1.08f, wc = 1.6f, dt = 0.01f;
    int preset = 0;
    static const char *presetName(int i);
    static const char *presetInfo(int i);
    static constexpr int presetCount = 4;
    void reset(int preset, int lipids, uint64_t seed = 1);
    void step(int count);
    int clusters(int *largest = nullptr) const; // the number of separate groups of lipids
    float order() const;                        // mean alignment of near lipids, 0..1
    double temperature() const;

    vec3 wrap(vec3 d) const { return d - box * glm::round(d / box); }

private:
    void forces();
    void cells();
    std::vector<vec3> f, at;
    std::vector<std::vector<int>> nb;
    bool dirty = true;
};

// Darwinian evolution of RNA-like sequences, model of Manfred Eigen (1971). Sequences copy
// themselves with errors. The copy rate depends on the similarity to a "master" sequence.
class Evolution {
public:
    static constexpr int L = 32;

    struct State {
        std::vector<uint64_t> genome;
        double generation = 0;
        std::vector<float> meanFit, bestFit, diversity;
        uint64_t rng = 1;
    };

    State s;
    double mutation = 0.01, selection = 1.5;
    uint64_t target = 0;
    void reset(int population, uint64_t seed);
    void step();
    double fitness(uint64_t g) const;
    int matches(uint64_t g) const;
    double errorThreshold() const; // above this mutation rate, the information is lost
    static std::string text(uint64_t g);
};

// Planet formation: thousands of small bodies orbit a star, collide and merge.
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
} // namespace qc
