// How a chain of amino acids folds into a protein, and how large molecules build themselves from their parts.
//
// Folding uses the "Go model" of Clementi, Nymeyer and Onuchic (2000, J. Mol. Biol. 298, 937). Each amino
// acid is one ball. Two amino acids attract each other only if they touch in the measured structure. This is
// a strong simplification, but it gives the correct order of the steps for many small proteins: the shape of
// the end controls the way to it.
//
// Assembly uses rigid parts that move because of heat. Two parts bind when they have nearly the same position
// to each other as in the measured structure.
#pragma once
#include "biomolecule.h"
#include <glm/gtc/quaternion.hpp>

namespace qc {
struct FoldProtein { // a protein that the folding model knows
    const char *molecule, *name, *text;
    double melt;  // measured melting temperature, degrees Celsius
    double model; // temperature of the model at which half of the chains are folded, in units of its energy
};

const std::vector<FoldProtein> &foldProteins();

class Folding {
public:
    struct State {
        std::vector<vec3> x, v; // places of the amino acids (nm) and their speeds
        double time = 0;        // units of the model, see unitTime
        int grown = 0;          // number of amino acids that exist
        uint64_t steps = 0;
    } s;

    struct Contact { // two amino acids that touch in the measured structure
        int i, j;
        float length2; // square of their distance there, nm^2
    };

    enum Shape : uint8_t { Coil, Helix, Strand };

    double celsius = 37;
    bool chainGrows = false; // the ribosome adds one amino acid after the other
    double pace = 1.2;       // time between two new amino acids
    static constexpr double dt = .004;
    static constexpr double unitTime = 6.4e-12; // s: sqrt(mass of an amino acid * nm^2 / energy unit)
    static constexpr double energyUnit = 2.7;   // kJ/mol

    void make(int protein);     // index in foldProteins()
    void unfold(uint64_t seed); // a random chain without contacts
    void native();              // the measured structure
    void grow(uint64_t seed);   // starts with one amino acid at the ribosome
    void step(int count);

    const Biomolecule &molecule() const { return *mol; }

    int size() const { return int(home.size()); }

    double formed() const;   // part of the contacts that exist now, 0 to 1
    double distance() const; // mean distance from the measured structure after the best turn, nm (RMSD)

    double energy() const { return potential; }

    double spread() const;             // radius of the chain (radius of gyration), nm
    std::vector<Shape> shapes() const; // of each amino acid now
    // The place of each atom of the molecule. The atoms of an amino acid move with its ball and with the
    // direction of the chain there.
    void atoms(std::vector<vec3> &out) const;
    // For ribbons: the direction in the plane of the chain at each amino acid
    void sides(std::vector<vec3> &out) const;

    std::vector<Contact> contacts;
    std::vector<vec3> home;   // the measured structure: places of the balls
    std::vector<int> residue; // number of each ball in Biomolecule::residues

private:
    void forces();
    void neighbours();
    glm::mat3 frame(const std::vector<vec3> &x, int i, int n) const;
    double heat() const; // temperature in units of the model

    const Biomolecule *mol = nullptr;
    const FoldProtein *info = nullptr;

    struct Bend {
        float angle;
    };

    std::vector<float> bond;       // length of each link of the chain
    std::vector<float> bend;       // angle between two links
    std::vector<glm::vec2> twist;  // cosine and sine of the angle between two planes
    std::vector<uint8_t> touch;    // n x n: 1 = these two are a contact or near neighbours
    std::vector<glm::ivec2> pairs; // pairs that can push each other away soon
    std::vector<vec3> force, listed;
    std::vector<vec3> atomIn;  // place of each atom in the frame of its amino acid
    std::vector<int> atomBall; // the ball that each atom follows
    std::vector<vec3> sideIn;
    double potential = 0;
};

// ---------------------------------------------------------------- self-assembly
struct KitInfo { // a machine that the assembly model knows
    const char *molecule, *name, *text;
    int copies; // 60 = the shell of a virus: 60 equal parts
};

const std::vector<KitInfo> &kits();

class Assembly {
public:
    struct Part {
        vec3 pos{0};
        glm::quat turn{1, 0, 0, 0};
    };

    struct State {
        std::vector<Part> part;
        std::vector<vec3> rna; // the genome of the virus: one point for 4 letters
        double time = 0;       // ns
        uint64_t steps = 0;
    } s;

    struct Bond { // how part b sits on part a
        int a, b;
        vec3 place;     // of b, in the frame of a
        glm::quat turn; // of b, relative to a
        float strength; // kT at 37 degrees
        float now = 0;  // 0 to 1: how well it fits
    };

    double celsius = 37;
    double glue = 1;                  // strength of all bonds. 0: the machine falls apart
    vec3 room{20};                    // half size of the drop of water, nm
    static constexpr double dt = .04; // ns. The bonds are stiff, thus a longer step would shake the machine

    void make(int kit);
    void scatter(uint64_t seed); // puts all parts at random places
    void complete();             // puts all parts at their places
    void step(int count);

    double built() const; // part of the bonds that exist, 0 to 1
    int largest() const;  // number of parts in the largest group

    std::vector<Biomolecule> kinds; // the different parts. Their middle is at the origin
    std::vector<int> kindOf;        // for each part
    std::vector<Part> home;         // the places in the complete machine
    std::vector<Bond> bonds;        // between certain parts (a machine), or between equal parts (a virus)
    bool equal = false;             // all parts are equal: each one can use each place
    int kit = 0;

private:
    void coil(uint64_t seed);
    std::vector<float> size;        // radius of each part, nm
    float longest = 0, nearest = 0; // the largest and the smallest distance between two parts that touch
    float shell = 0;                // radius of the shell of the virus, nm
    std::vector<int> back;          // virus: number of each bond, seen from the other partner
    vec3 outward{0, 0, 1};          // the outer side of a protein of the virus, in its own frame
    std::vector<vec3> push, spin;
    std::vector<std::vector<int>> group() const;
    float fit(const Part &a, const Part &b, const Bond &k, vec3 &d, vec3 &w) const;
};
} // namespace qc
