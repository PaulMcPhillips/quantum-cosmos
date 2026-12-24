// Large molecules of life with the measured place of each atom: proteins, RNA, DNA and fats.
// The data come from the Protein Data Bank. tools/fetch_data.py makes the file data/molecules.bin from them.
//
// A complete cell has some thousand million atoms. No computer can draw all of them in each picture. Thus
// each molecule also has simpler versions ("levels of detail"): level 0 is all atoms, and each higher level
// joins the atoms of a small cube to one ball. Far away, a simple version looks the same as the exact one.
#pragma once
#include "../core/util.h"
#include <string>
#include <vector>

namespace qc {
struct BioAtom {
    vec3 pos; // nm
    uint8_t element;
    uint8_t role; // 1: marks the path of the chain (CA or P), 2: other atoms of the spine, 0: all others
};

struct BioResidue { // one link of a chain: an amino acid or a letter of RNA or DNA
    uint32_t first; // its first atom
    uint16_t chain;
    uint8_t count;
    char letter; // capital: amino acid, small: a c g u t, x: something different, for example a metal ion
};

enum BioKind { BioProtein, BioRna, BioDna, BioSmall };

struct BioChain {
    std::string name;
    int kind;
    uint32_t first, count; // its residues
};

struct Bead { // one ball of a picture
    vec3 pos;
    float radius;
    uint8_t element; // 0: more than one element
    uint8_t chain, kind;
    uint8_t shade; // a random number: neighbour beads get slightly different brightness
};

struct Biomolecule {
    static constexpr int levels = 5;
    std::string name;
    std::vector<BioAtom> atoms;
    std::vector<BioResidue> residues;
    std::vector<BioChain> chains;
    std::vector<Bead> beads[levels];
    float radius = 0; // distance of the farthest atom from the origin, nm
    float solid = 0;  // radius of a ball with the same volume, nm
    double mass = 0;  // kDa (1000 times the mass of a hydrogen atom)

    void prepare(); // calculates the radius, the mass and the levels of detail from the atoms
};

// The size of the small cubes of each level, nm. Level 0 is not used: it has the atoms themselves.
constexpr float bioCube[Biomolecule::levels] = {0, .55f, 1.1f, 2.2f, 4.4f};

float vdwRadius(int element);       // the radius of an atom that touches other atoms, nm
double atomMass(int element);       // with its hydrogen atoms, atomic mass units
const char *aminoName(char letter); // for example "Glycine" for G

// Returns a molecule from data/molecules.bin. The first call reads the file. An unknown name is an error.
const Biomolecule &biomolecule(const std::string &name);

// A straight piece of DNA. letters: 0 1 2 3 = a c g t. The axis is z, and the first pair is at z = 0.
Biomolecule dnaPiece(const std::vector<int> &letters);
constexpr float dnaRise = .334f;    // distance between two letter pairs, nm
constexpr float dnaTwist = .59850f; // 34.29 degrees: 10.5 pairs make one turn

struct Gene {
    int first, last;
    bool forward;
    std::string kind, name, product;
};

struct Genome {                  // of the bacterium JCVI-syn3A
    std::vector<uint8_t> letter; // 0 1 2 3 = a c g t
    std::vector<Gene> genes;
    const Gene *at(int place) const;
};

const Genome &smallestGenome();
} // namespace qc
