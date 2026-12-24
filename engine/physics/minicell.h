// A complete living cell at true scale: the bacterium JCVI-syn3A. It has only 493 genes, and it is the
// simplest cell that grows and divides in a laboratory. Thus scientists know nearly all of its parts.
//
// The model has two parts with two clocks:
//   CellLife    the life of the cell in minutes: food, energy, ribosomes that make proteins, the copy of the
//   DNA,
//               growth and division. It uses balance equations with measured numbers.
//   CellCrowd   the molecules in microseconds: 40 000 to 90 000 bodies and the DNA thread move because of
//   heat
//               (Brownian motion), push each other away, and stay inside of the membrane.
//
// Numbers of the cell: Thornburg et al. 2022 (Cell 185, 345), Gilbert et al. 2021 (Front. Mol. Biosci. 8,
// 644133), Stevens et al. 2023 (Front. Chem. 11, 1106495).
#pragma once
#include "biomolecule.h"
#include <array>
#include <glm/gtc/quaternion.hpp>

namespace qc {
struct CellSettings {
    double food = 10;        // glucose in the water around the cell, mmol per litre
    double temperature = 37; // degrees Celsius
    double antibiotic = 0;   // chloramphenicol, micromol per litre. It stops ribosomes
    double damage = 0;       // breaks in the DNA for each minute, because of radiation
    uint64_t seed = 1;

    bool operator==(const CellSettings &) const = default;
};

struct CellMoment {         // the cell at one moment
    double time = 0;        // minutes
    double born = 0;        // time of its last division
    int divisions = 0;      // since the start
    double protein = 0;     // amino acids in all proteins, million
    double ribosomes = 0;   // number
    double messages = 0;    // number of mRNA chains
    double energy = 0;      // ATP, mmol per litre
    double copied = 0;      // 0 to 1: part of the DNA that exists two times
    bool twoCopies = false; // the copy is complete
    double breaks = 0;      // damages of the DNA
    double area = 0;        // of the membrane, nm^2
    double volume = 0;      // nm^3
    double rate = 0;        // growth rate: ln(2) / doubling time, for one minute
    double made = 0;        // amino acids that the ribosomes join in one second
    double bornArea = 0;    // area of the membrane after the last division, nm^2
    double skin = 0;        // area that the cell adds for each million amino acids, nm^2
};

class CellLife {
public:
    static constexpr double radius0 = 200;      // nm, at birth
    static constexpr double protein0 = 25.4;    // million amino acids: 77 000 proteins with 330 on average
    static constexpr double ribosomes0 = 503;   // counted in electron microscope pictures
    static constexpr double active = .45;       // part of the ribosomes that works at the same time
    static constexpr double speed = 12;         // amino acids that one ribosome joins in one second at 37 C
    static constexpr double perRibosome = 7000; // amino acids in the proteins of one ribosome
    static constexpr double forkSpeed = 100;    // DNA letters that one copy machine reads in one second
    // Calculates the complete history. from > 0: the history before this time stays as it is, and the new
    // settings are valid from then on.
    void solve(const CellSettings &s, double minutes, double from = 0);
    // Samples of the history for each minute. The space makes this number smaller when the clock runs
    // for a long time, thus the memory stays small.
    double per = 6;
    CellMoment at(double minutes) const;
    double doubling() const; // minutes between the last two divisions. 0: the cell did not divide two times

    const std::vector<CellMoment> &history() const { return line; }

    static double heat(double celsius);    // speed of all reactions, 1 at 37 degrees
    static double feed(double millimolar); // speed of the food pumps, 0 to 1

private:
    std::vector<CellMoment> line; // one for each 10 seconds
    std::vector<double> divided;
};

// The outline of the cell: a sphere, or two equal spheres with a neck between them. The axis is y.
struct CellShape {
    double ball = 200, half = 0; // radius of the two spheres, distance of their middles from the origin
    std::vector<vec4> ring;      // 257 points: distance from the axis, y, and the normal (radius, y)
    double surface = 0;          // nm^2

    void make(double volume, double area);
    float outside(vec3 p) const;       // signed distance from the membrane: negative inside
    vec3 normal(vec3 p) const;         // points to the outside
    double fatRadius(double u) const;  // distance from the axis at the table position u (0 to 1)
    static double areaRatio(double c); // area of the shape / area of a sphere with the same volume
};

struct CellPart { // one kind of molecule in the crowd
    const char *molecule, *name, *text;
    int group;    // 0 reads genes, 1 builds proteins, 2 makes energy, 3 helps, 4 membrane, 5 other
    int count;    // at birth
    int proteins; // number of proteins in one of them
    bool membrane;
    float
        inside; // membrane parts: how far the middle of the body is from the membrane, nm (negative: inside)
};

class CellCrowd {
public:
    static const std::vector<CellPart> &parts();

    struct Body {
        vec3 pos;
        float radius;
        glm::quat turn;
        uint16_t kind;
        uint32_t id = 0;                  // does not change while the body exists
        float u = 0, angle = 0, spin = 0; // membrane bodies: place on the surface, turn around the normal
    };

    std::vector<Body> body;
    std::vector<vec3> dna[2]; // one node for 10 letter pairs. The second one is the copy
    std::vector<uint8_t> has; // the nodes of the copy that exist
    CellShape shape;
    double clock = 0;    // microseconds
    double crowding = 0; // part of the volume that the molecules fill
    double speed = 0;    // diffusion of the small proteins in the crowd, square micrometres per second
    double free = 0;     // the same without a crowd (Stokes and Einstein)

    void create(const CellMoment &m, uint64_t seed); // puts all molecules at random places
    void follow(const CellMoment &m); // new shape and new numbers, after the clock of life moved
    void divide(bool keepSecond);     // removes the half of the other daughter
    void step(double nanoseconds, bool heat = true);
    static double diffusion(double radius); // nm^2 per ns in water of a cell at 37 C

    size_t nodes() const { return dna[0].size(); }

private:
    // A grid that finds the neighbours of a point quickly. The points are sorted by grid cell. Thus the
    // points of three cells in a row are next to each other in the memory, and the processor reads them fast.
    struct Grid {
        float side = 10;
        vec3 low{0};
        glm::ivec3 dim{1};
        std::vector<uint32_t> start, cell;
        std::vector<vec4> point; // position, radius
        std::vector<uint32_t> id;
        void build(const std::vector<vec4> &p, float side, vec3 low, vec3 high);
        template <class F>
        void near(vec3 p, F f) const; // calls f(point, number) for all points in 27 cells
    };

    void walls(vec3 &p, float r, int copy) const;
    vec3 centre(const Body &b) const; // middle of the body (not of the membrane)
    void walk(std::vector<vec3> &path, vec3 from, vec3 to, int count, int copy); // a random DNA path
    void surface(Body &b) const;
    void place(Body &b, uint16_t kind); // a random free place for a new body
    void chain(int copy);               // keeps the length and the stiffness of the DNA
    void copyTo(double part);           // makes the copy of the DNA longer or shorter
    void forks();                       // holds the ends of the copy at the copy machines
    Rng rng;
    Grid all, big; // all bodies and DNA nodes; only the ribosomes
    std::vector<vec4> points;
    std::vector<vec3> shift;
    uint64_t steps = 0;
    uint32_t next = 1;           // id of the next new body
    double watch = 0, moved = 0; // for the measurement of the diffusion
    std::vector<vec3> marked;
};
} // namespace qc
