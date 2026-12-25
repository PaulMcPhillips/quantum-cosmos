// The life of the worm after it leaves the egg, and the body that its cells can build.
//
// Two parts live in this file:
//   1. WormLife: the stages, the length, the eggs and the death of C. elegans. The numbers are measured
//      values at 20 degrees Celsius (Byerly, Cassada and Russell 1976; Sulston and Horvitz 1977).
//   2. HumanBody: a body made of bones, organs, muscle, skin and clothes, with a walk. The cells of the
//      worm fly into this body in the scene "Worm".
//
// This file holds no graphics. The scene reads the places and draws them.
#pragma once
#include "../core/util.h"
#include <string>
#include <vector>

namespace qc {

// ---- The life of the worm ------------------------------------------------------------------------

// The stages of the life. A worm moults four times, then it is an adult.
enum class WormStage { Egg, L1, L2, L3, L4, Adult, Laying, Old, Dead };

struct WormLife {
    // All times are minutes after the first division of the egg. The worm hatches at minute 740.
    static constexpr double hatch = 740;
    static constexpr double moult[4] = {740 + 12 * 60, 740 + 19.5 * 60, 740 + 27 * 60, 740 + 40 * 60};
    static constexpr double adult = 740 + 48 * 60;   // the body is ready, 48 hours after hatching
    static constexpr double laying = 740 + 57 * 60;  // the first egg
    static constexpr double lastEgg = 740 + 5 * 1440; // the sperm of the worm is used up
    static constexpr double old_ = 740 + 10 * 1440;  // it moves more slowly and eats less
    static constexpr double death = 740 + 19 * 1440; // the middle of the measured length of life
    static constexpr double eggs = 300;              // eggs of one worm that fertilises itself

    static WormStage stageAt(double minute);
    static const char *stageName(WormStage s);

    // Length of the body in micrometres: 250 at hatching, about 1300 as an old adult.
    static double lengthAt(double minute);

    // How many eggs the worm has laid by this minute. The rate is largest on the second day.
    static double eggsBy(double minute);

    // How fast the body waves, as a part of the speed of a young adult. An old worm becomes slow.
    static double vigourAt(double minute);

    // One line that says what happens now.
    static std::string tellAt(double minute);
};

// ---- Where each part of the worm sits --------------------------------------------------------------
//
// Three groups of cells have no place of their own in a simple tube of skin, muscle and gut: the
// pharynx, the sheath and socket cells of the sense organs, and the blast cells along the belly. Left
// alone they stay loose balls inside a body whose other cells have already melted into one surface.
//
// The functions below give each of them the place the real animal has. The name of the cell is the
// key: the researchers who followed the embryo named every cell after the part it builds (Sulston and
// Horvitz 1977), thus the name alone says where the cell belongs.
//
// Each one writes a place in the tube of the body: `along` from the nose (0) to the tail (1), `ring`
// from the middle line (0) to the skin (1), and `angle` round the body, where 0 is the back and pi is
// the belly. `had` is the angle the cell already has, and `r01` is one random number from 0 to 1.
struct WormParts {
    static bool starts(const std::string &name, const char *pre);
    static float sideOf(const std::string &name, float had);
    static void pharynx(const std::string &name, float had, double r01, float &along, float &ring,
                        float &angle);
    static void glia(const std::string &name, float had, double r01, float &along, float &ring,
                     float &angle);
    static void other(const std::string &name, float had, double r01, float &along, float &ring,
                      float &angle);
};

// ---- The human body ------------------------------------------------------------------------------

// The kinds of cell that build the body. The worm has no bone and no heart; the scene maps each kind of
// worm cell to the kind here that does the same work, and the cluster of worm cells then grows into it.
enum class Flesh { Bone, Brain, Heart, Lung, Liver, Gut, Kidney, Muscle, Skin, Cloth, Count };

const char *tissueName(Flesh t);
vec3 tissueColour(Flesh t);

// The order in which the parts come together: first the skeleton, then the organs, then the muscle, the
// skin and the clothes. `step` is the number of the step in which a kind of cell flies in.
int tissueStep(Flesh t);

// One bone of the skeleton. The body is a tree of these: each one turns with its parent. A walk turns
// the thighs, the shins and the arms, thus every cell that belongs to a bone walks with it.
struct BodyBone {
    const char *name;
    int parent;    // number in the list, or -1 for the hips
    vec3 from, to; // the two ends in the rest position, metres, the feet at y = 0
    float thick;   // half width of the bone, metres
};

// One cell of the body. The scene moves it from the worm, through its cluster, to `local`.
struct BodyCell {
    Flesh tissue;
    int bone;    // the bone that carries it
    vec3 local;  // its place in the axes of that bone
    float size;  // radius in metres
    uint8_t part; // number of the organ or the group, for the labels and the cutaway
};

class HumanBody {
public:
    // Builds a body of `cells` cells. The same seed always gives the same body.
    void make(int cells, uint64_t seed);

    bool ready() const { return !cell.empty(); }

    static constexpr float height = 1.75f; // metres, from the feet to the top of the head

    const std::vector<BodyBone> &bones() const;

    // The place of one cell at this moment of the walk. `phase` goes from 0 to 1 in one step of the
    // left foot and the right foot; `walk` mixes the standing body (0) with the walking body (1).
    vec3 place(const BodyCell &c, double phase, float walk) const;

    // The turn and the shift of one bone at this moment, in the axes of the body.
    void boneAt(int b, double phase, float walk, vec3 &from, vec3 &to) const;

    std::vector<BodyCell> cell;

    // The names of the parts, for the labels and for the panel in the corner.
    static const char *partName(Flesh t, int part);

    // How many cells of each kind the body holds. The scene needs this to share out the cells of the
    // worm: a kind with many cells takes many worm cells with it.
    int countOf(Flesh t) const;

private:
    // The start of a bone and the angle that it has turned, found from its parent.
    void chain(int b, double phase, float walk, vec3 &out, float &turn) const;
    std::vector<int> count_;
};

// ---- The rebuild -----------------------------------------------------------------------------------
//
// The worm comes apart into one cluster of cells for each kind of tissue. The clusters then build a
// person: first the skeleton, then the organs, then the muscle, the skin and the clothes. The class
// below holds only the arithmetic of the animation. It makes no pictures and needs no graphics.
class Rebuild {
public:
    // The steps, in seconds after the button. Each cell moves between two of these times.
    static constexpr double apart = 3.5;                  // the cells have left the worm
    static constexpr double hold = 6.5;                   // the clusters stand and show their names
    static constexpr double perStep = 2.8;                // one step of the building
    static constexpr double built = hold + 5 * perStep;   // the person is ready, 20.5 s
    static constexpr double walks = built + 1.2;          // the person starts to walk

    // One cell on its way. The caller turns this into whatever it draws.
    struct Speck {
        vec3 pos;
        vec3 colour;
        float size = 1;
        Flesh tissue = Flesh::Bone;
        float lit = 0; // 1 while the cell flies to its place, thus the eye can follow it
    };

    // `from` holds the cells of the worm, `scale` how many units of the scene one metre is.
    void begin(const std::vector<vec3> &from, uint64_t seed, float scale);

    void at(double t, std::vector<Speck> &out) const; // the cells at this moment
    vec3 clusterAt(Flesh f, double t) const;          // the middle of one cluster
    static int stepOf(double t);                      // which step of the building runs now, or -1
    double walkPhase(double t) const;                 // 0 to 1 in the walk cycle
    float forward(double t) const;                    // how far the person has walked, in units

    const HumanBody &figure() const { return body; }

    float unit() const { return scale_; }

    bool ready() const { return !cell.empty(); }

private:
    struct Move {
        vec3 start;   // where the cell sat in the worm
        vec3 cluster; // where it waits with its own kind
        vec3 target;  // its place in the body, in metres
        float delay;  // how much later than its step it starts, seconds
        int index;    // its cell in the body
    };

    HumanBody body;
    std::vector<Move> cell;
    float scale_ = 1;
};
} // namespace qc
