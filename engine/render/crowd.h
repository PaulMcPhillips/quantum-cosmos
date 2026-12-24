// Draws a crowd of molecules, for example a complete cell with all its atoms.
//
// How it works: the graphics card has a list of all molecules. In each frame, a compute shader examines each
// molecule, removes it if the camera does not see it, and selects a level of detail from its size in the
// picture. Then the card draws only the balls that are necessary. The main processor (CPU) only moves the
// molecules.
#pragma once
#include "render.h"
#include "../physics/biomolecule.h"

namespace qc {
struct CrowdBody { // one molecule. The layout must agree with crowd_body.comp
    vec3 pos;      // nm
    uint32_t kind; // number from Crowd::add(), and the flags below
    vec4 turn;     // quaternion x y z w
    static constexpr uint32_t selected = 0x10000, uncut = 0x20000;
};

struct CrowdNode { // one node of the DNA path, for 10 letter pairs
    vec3 pos;
    float letter; // number of the first letter; -1: the strand ends here
    vec4 turn;    // its axis z follows the path
};

struct CrowdMembrane {
    std::vector<vec4> ring;      // 257 points of the outline: radius, y, and the normal (radius, y). The axis is y
    double outer = 0, inner = 0; // number of fat molecules in the two layers of the closed surface
    dvec3 shift{0};
};

struct CrowdLook {
    dvec3 origin{0};         // place of the crowd in the scene
    vec4 cut{0, 0, 1, 1e9f}; // plane that cuts the crowd open: normal and distance. It removes complete molecules
    vec4 slice{0, 0, 1, 1e9f}; // plane that cuts through the molecules: it removes single balls
    float detail = 1.6f;     // radius of a ball in the picture, pixels. A smaller value gives more detail
    float elements = 0;      // 1: the atoms have the colours of the chemical elements
    float build = 2;         // 0 to 1: the molecules arrive one after the other. 2: all are at their place
    float closed = 1;        // 0 to 1: part of the membrane that exists
    float shade = .85f;      // darkness of the shadows
    vec4 fog{0, 0, 0, 0};    // colour, density for 1 nm
    float fogStart = 0;
    dvec3 focus{0};                    // middle of the area with exact shadows
    float reach = 1;                   // half size of this area, nm
    int markFirst = -1, markLast = -2; // letters of the selected gene
    float moment = 0;                  // seconds, for the heat movement of the fats
};

class Crowd {
public:
    Crowd();
    // Adds one kind of molecule. start: when it arrives in the build-up. from: how far it comes from.
    // room: the largest number of these molecules in one picture.
    int add(const Biomolecule &m, vec3 colour, vec3 nucleic, float start, float from, int room);
    void clear(); // removes all kinds, for a new scene
    void ready(); // sends all kinds to the graphics card. Call it one time, after the last add()

    void bodies(const std::vector<CrowdBody> &b);
    void dna(const std::vector<CrowdNode> &n, int firstPair, int piece); // see ready()
    void membrane(const std::vector<CrowdMembrane> &m, int firstFat);
    // Marks the places of the membrane that have a protein. The picture has the angle in x and the table
    // position in y (see crowd_fat.comp). One byte for each place, 255 = protein.
    void full(int layer, const std::vector<uint8_t> &places);
    static constexpr int fullW = 2048, fullH = 1024;

    void draw(const View &v, const CrowdLook &look, GLuint target, int w, int h);

    size_t drawn() const { return balls; } // number of balls in the last picture (for tests)

private:
    struct KindInfo { // must agree with crowd.glsl
        vec4 shape, a, b;
        uint32_t level[5][4];
    };

    void collect(const CrowdLook &look, vec3 x, vec3 y, vec3 z, vec2 tan, vec2 mid, bool lamp, float pixels,
                 float detail, vec3 origin);
    void pass(Shader &s, const CrowdLook &look);
    std::vector<KindInfo> kinds;
    std::vector<vec4> ball;
    std::vector<uint32_t> look_;
    std::vector<int> firstBall; // for each kind and level
    Shader bodyC{"crowd_body.comp"}, dnaC{"crowd_dna.comp"}, fatC{"crowd_fat.comp"};
    Shader drawS{"crowd.vert", "crowd.frag"}, shadowS{"crowd.vert", "crowd_shadow.frag"};
    GLuint ballB = 0, lookB = 0, recordB = 0, commandB = 0, kindB = 0, bodyB = 0, nodeB = 0, letterB = 0;
    GLuint ringB[2]{}, fullT[2]{}, shadowT = 0, shadowF = 0, vao = 0;
    size_t bodyRoom = 0, nodeRoom = 0, bodyCount = 0, nodeCount = 0, balls = 0;
    std::vector<CrowdMembrane> skins;
    int pairKind = 0, pieceKind = 0, fatKind = 0, letterCount = 0;
    static constexpr int shadowSize = 2048;
};
} // namespace qc
