#include "lifecycle.h"
#include "../core/constants.h"
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace qc {

// ---- The life of the worm ------------------------------------------------------------------------

WormStage WormLife::stageAt(double m) {
    if (m < hatch) return WormStage::Egg;
    if (m < moult[0]) return WormStage::L1;
    if (m < moult[1]) return WormStage::L2;
    if (m < moult[2]) return WormStage::L3;
    if (m < moult[3]) return WormStage::L4;
    if (m < laying) return WormStage::Adult;
    if (m < lastEgg) return WormStage::Laying;
    if (m < death) return WormStage::Old;
    return WormStage::Dead;
}

const char *WormLife::stageName(WormStage s) {
    switch (s) {
    case WormStage::Egg: return "Egg";
    case WormStage::L1: return "First larva (L1)";
    case WormStage::L2: return "Second larva (L2)";
    case WormStage::L3: return "Third larva (L3)";
    case WormStage::L4: return "Fourth larva (L4)";
    case WormStage::Adult: return "Young adult";
    case WormStage::Laying: return "Adult, laying eggs";
    case WormStage::Old: return "Old worm";
    default: return "Dead";
    }
}

// Measured lengths at the end of each stage, in micrometres. The worm grows in steps: it stops while
// it makes a new skin and then grows again.
double WormLife::lengthAt(double m) {
    if (m < hatch) return 250;
    static const double at[] = {hatch, moult[0], moult[1], moult[2], moult[3], adult, lastEgg, death};
    static const double len[] = {250, 360, 490, 620, 850, 1150, 1350, 1400};
    for (int i = 0; i < 7; ++i)
        if (m < at[i + 1]) {
            const double u = (m - at[i]) / (at[i + 1] - at[i]);
            // A moult stops the growth for a short time: the worm first makes the new skin.
            const double s = i < 4 ? std::clamp(u * 1.25, 0., 1.) : u;
            return len[i] + (len[i + 1] - len[i]) * s * s * (3 - 2 * s);
        }
    return len[7];
}

// A worm that fertilises itself lays about 300 eggs. Most of them come in the first two days, because
// the number of sperm cells, not the number of egg cells, sets the limit.
double WormLife::eggsBy(double m) {
    if (m <= laying) return 0;
    const double u = std::clamp((m - laying) / (lastEgg - laying), 0., 1.);
    // The rate rises fast, holds, and then falls: the integral of that is this curve.
    return eggs * (1 - std::exp(-3.2 * u)) / (1 - std::exp(-3.2));
}

// The body waves more slowly with age. Measurements show about half the speed after ten days.
double WormLife::vigourAt(double m) {
    if (m < hatch) return 0;
    const double grown = std::clamp((m - hatch) / (adult - hatch), 0., 1.);
    const double age = std::clamp((m - old_) / (death - old_), 0., 1.);
    return (.45 + .55 * grown) * (1 - .85 * age * age);
}

std::string WormLife::tellAt(double m) {
    switch (stageAt(m)) {
    case WormStage::Egg: return "The embryo fills the egg";
    case WormStage::L1: return "The first larva eats and grows. It has 558 cells";
    case WormStage::L2: return "It has moulted once: a new skin for a larger body";
    case WormStage::L3: return "The germ cells divide: the worm makes its sperm";
    case WormStage::L4: return "The last larva: the egg laying organ grows";
    case WormStage::Adult: return "An adult with 959 body cells. It waits for its first egg";
    case WormStage::Laying: {
        char b[80];
        snprintf(b, 80, "It lays eggs: %d of about 300", int(eggsBy(m)));
        return b;
    }
    case WormStage::Old: return "The sperm is used up. The worm moves more slowly";
    default: return "The worm has died, after about 19 days";
    }
}

// ---- The human body ------------------------------------------------------------------------------

const char *tissueName(Flesh t) {
    switch (t) {
    case Flesh::Bone: return "bone";
    case Flesh::Brain: return "brain and nerves";
    case Flesh::Heart: return "heart";
    case Flesh::Lung: return "lungs";
    case Flesh::Liver: return "liver";
    case Flesh::Gut: return "gut";
    case Flesh::Kidney: return "kidneys";
    case Flesh::Muscle: return "muscle";
    case Flesh::Skin: return "skin";
    default: return "clothes";
    }
}

vec3 tissueColour(Flesh t) {
    switch (t) {
    case Flesh::Bone: return {.86f, .84f, .76f};
    case Flesh::Brain: return {.82f, .66f, .70f};
    case Flesh::Heart: return {.62f, .10f, .12f};
    case Flesh::Lung: return {.72f, .40f, .42f};
    case Flesh::Liver: return {.42f, .16f, .14f};
    case Flesh::Gut: return {.70f, .50f, .34f};
    case Flesh::Kidney: return {.48f, .18f, .20f};
    case Flesh::Muscle: return {.56f, .16f, .18f};
    case Flesh::Skin: return {.74f, .56f, .45f};
    default: return {.22f, .30f, .44f};
    }
}

// The order of the steps: the skeleton first, then the organs, then muscle, skin and clothes. A body
// that built the skin first would hide everything that comes after it.
int tissueStep(Flesh t) {
    switch (t) {
    case Flesh::Bone: return 0;
    case Flesh::Brain:
    case Flesh::Heart:
    case Flesh::Lung:
    case Flesh::Liver:
    case Flesh::Gut:
    case Flesh::Kidney: return 1;
    case Flesh::Muscle: return 2;
    case Flesh::Skin: return 3;
    default: return 4;
    }
}

// The skeleton. The numbers are parts of the height of a person: the head is about one eighth of the
// height, the legs about one half. The feet stand at y = 0 and the body looks along +x.
static const std::vector<BodyBone> &boneList() {
    static const std::vector<BodyBone> b = {
        //  name          parent  from                     to                       thick
        {"hips", -1, {0, .92f, 0}, {0, 1.03f, 0}, .085f},     // 0
        {"spine", 0, {0, 1.03f, 0}, {0, 1.33f, 0}, .070f},    // 1
        {"chest", 1, {0, 1.33f, 0}, {0, 1.47f, 0}, .080f},    // 2
        {"neck", 2, {0, 1.47f, 0}, {0, 1.56f, 0}, .035f},     // 3
        {"head", 3, {0, 1.56f, 0}, {0, 1.75f, 0}, .085f},     // 4
        {"left arm", 2, {0, 1.44f, .18f}, {0, 1.16f, .20f}, .040f},   // 5
        {"left forearm", 5, {0, 1.16f, .20f}, {0, .92f, .20f}, .032f}, // 6
        {"left hand", 6, {0, .92f, .20f}, {0, .78f, .20f}, .028f},     // 7
        {"right arm", 2, {0, 1.44f, -.18f}, {0, 1.16f, -.20f}, .040f}, // 8
        {"right forearm", 8, {0, 1.16f, -.20f}, {0, .92f, -.20f}, .032f}, // 9
        {"right hand", 9, {0, .92f, -.20f}, {0, .78f, -.20f}, .028f},     // 10
        {"left thigh", 0, {0, .92f, .09f}, {0, .50f, .10f}, .055f},       // 11
        {"left shin", 11, {0, .50f, .10f}, {0, .08f, .10f}, .042f},       // 12
        {"left foot", 12, {0, .08f, .10f}, {.16f, .02f, .10f}, .035f},    // 13
        {"right thigh", 0, {0, .92f, -.09f}, {0, .50f, -.10f}, .055f},    // 14
        {"right shin", 14, {0, .50f, -.10f}, {0, .08f, -.10f}, .042f},    // 15
        {"right foot", 15, {0, .08f, -.10f}, {.16f, .02f, -.10f}, .035f}, // 16
    };
    return b;
}

const std::vector<BodyBone> &HumanBody::bones() const { return boneList(); }

// One organ: where it sits, how large it is, and which bone carries it.
struct Organ {
    Flesh tissue;
    const char *name;
    int bone;
    vec3 at;   // middle, metres, in the rest position
    vec3 size; // half axes of the ellipsoid
};

static const Organ organs[] = {
    {Flesh::Brain, "brain", 4, {.005f, 1.655f, 0}, {.072f, .062f, .060f}},
    {Flesh::Heart, "heart", 2, {.01f, 1.38f, -.02f}, {.055f, .062f, .048f}},
    {Flesh::Lung, "left lung", 2, {0, 1.38f, .075f}, {.062f, .092f, .048f}},
    {Flesh::Lung, "right lung", 2, {0, 1.38f, -.075f}, {.062f, .092f, .048f}},
    {Flesh::Liver, "liver", 1, {.015f, 1.23f, -.045f}, {.062f, .048f, .085f}},
    {Flesh::Gut, "gut", 1, {.01f, 1.11f, 0}, {.065f, .075f, .085f}},
    {Flesh::Kidney, "left kidney", 1, {-.045f, 1.19f, .055f}, {.028f, .040f, .022f}},
    {Flesh::Kidney, "right kidney", 1, {-.045f, 1.19f, -.055f}, {.028f, .040f, .022f}},
};
static constexpr int organCount = int(sizeof(organs) / sizeof(organs[0]));

const char *HumanBody::partName(Flesh t, int part) {
    if (t == Flesh::Bone) return boneList()[std::clamp(part, 0, int(boneList().size()) - 1)].name;
    for (auto &o : organs)
        if (o.tissue == t && &o - organs == part) return o.name;
    return tissueName(t);
}

// How thick the body is around a bone: the arms and the legs are round, the chest is wide and flat.
static float fleshAt(int bone, float along) {
    const float t = boneList()[bone].thick;
    switch (bone) {
    case 0: return t * 1.55f;                    // hips
    case 1: return t * 1.5f - along * t * .25f;  // waist
    case 2: return t * 1.6f;                     // chest
    case 3: return t * 1.35f;                    // neck
    case 4: return t * 1.05f;                    // head
    case 11:
    case 14: return t * 1.6f - along * t * .5f; // thigh
    case 12:
    case 15: return t * 1.45f - along * t * .6f; // shin
    default: return t * 1.3f;
    }
}

void HumanBody::make(int cells, uint64_t seed) {
    cell.clear();
    count_.assign(int(Flesh::Count), 0);
    Rng rng{seed ? seed : 12345};
    const auto &bone = boneList();
    // The number of cells of each kind. The skin and the muscle need most, because they cover the
    // whole body; the organs need enough to be seen from outside.
    const int nBone = int(cells * .16), nOrgan = int(cells * .17), nMuscle = int(cells * .22);
    const int nSkin = int(cells * .18), nCloth = cells - nBone - nOrgan - nMuscle - nSkin;

    // A body with few cells needs larger cells, or it would look like a cloud of dust. The volume of
    // one cell goes with 1/cells, thus its radius goes with the cube root of that.
    const float grain = float(std::cbrt(6000. / std::max(200, cells)));
    // The clothes sit this far outside the skin. One cell is about a centimetre wide, thus a smaller
    // gap would let the two sheets mix into a speckled surface.
    const float cloth = .030f;
    auto add = [&](Flesh t, int b, vec3 world, float size, int part) {
        BodyCell c;
        c.tissue = t;
        c.bone = b;
        c.local = world - bone[b].from; // the place in the axes of the bone, see place()
        c.size = size * grain;
        c.part = uint8_t(part);
        cell.push_back(c);
        ++count_[int(t)];
    };

    // 1. The bones. The cells sit in a tube around the line of each bone, and the length of the bone
    //    decides how many it gets.
    double total = 0;
    for (auto &b : bone) total += glm::length(b.to - b.from);
    for (size_t i = 0; i < bone.size(); ++i) {
        const vec3 d = bone[i].to - bone[i].from;
        const int n = std::max(8, int(nBone * glm::length(d) / total));
        for (int k = 0; k < n; ++k) {
            const float u = float(rng.uniform());
            const float a = float(rng.range(0, 2 * k::pi)), r = bone[i].thick * float(std::sqrt(rng.uniform()));
            // A frame across the bone. The bones stand almost upright, thus x and z are across them.
            const vec3 dir = glm::normalize(d);
            const vec3 s1 = glm::normalize(glm::cross(dir, std::fabs(dir.y) > .9f ? vec3(1, 0, 0) : vec3(0, 1, 0)));
            const vec3 s2 = glm::cross(dir, s1);
            add(Flesh::Bone, int(i), bone[i].from + d * u + (s1 * std::cos(a) + s2 * std::sin(a)) * r,
                .011f, int(i));
        }
    }

    // 2. The organs. Each one is an ellipsoid that the cells fill.
    for (int o = 0; o < organCount; ++o) {
        const int n = std::max(10, nOrgan / organCount);
        for (int k = 0; k < n; ++k) {
            vec3 p;
            do { // a point in the unit ball, then stretched to the shape of the organ
                p = vec3(float(rng.range(-1, 1)), float(rng.range(-1, 1)), float(rng.range(-1, 1)));
            } while (glm::dot(p, p) > 1);
            add(organs[o].tissue, organs[o].bone, organs[o].at + p * organs[o].size, .010f, o);
        }
    }

    // 3. Muscle: a layer between the bone and the skin.
    for (int k = 0; k < nMuscle; ++k) {
        const int i = int(rng.range(0, double(bone.size()) - 1e-6));
        if (i == 4) continue; // no muscle around the head
        const vec3 d = bone[i].to - bone[i].from;
        const float u = float(rng.uniform());
        const float a = float(rng.range(0, 2 * k::pi));
        const float r = glm::mix(bone[i].thick * 1.05f, fleshAt(i, u) * .92f, float(rng.uniform()));
        const vec3 dir = glm::normalize(d);
        const vec3 s1 = glm::normalize(glm::cross(dir, std::fabs(dir.y) > .9f ? vec3(1, 0, 0) : vec3(0, 1, 0)));
        const vec3 s2 = glm::cross(dir, s1);
        const float flat = i == 2 || i == 1 || i == 0 ? 1.35f : 1.f; // the body is wider than it is deep
        add(Flesh::Muscle, i, bone[i].from + d * u + (s1 * std::cos(a) + s2 * std::sin(a) * flat) * r, .010f, i);
    }

    // 4. Skin, and 5. clothes. Both are sheets, not clouds, thus their cells lie in an even pattern on
    //    the surface. A random scatter would leave holes, and a skin with holes shows the muscle under
    //    it. Each bone carries rings of cells around its tube, and the number of rings follows the area
    //    of that tube, thus a thick chest gets more cells than a thin forearm. The clothes cover the
    //    body but not the head, the hands and the feet.
    for (int pass = 0; pass < 2; ++pass) {
        const int n = pass ? nCloth : nSkin;
        static const int wear[] = {0, 1, 2, 5, 6, 8, 9, 11, 12, 14, 15}; // bones under the clothes
        constexpr int head = 4;
        std::vector<int> use;
        if (pass)
            use.assign(std::begin(wear), std::end(wear));
        else
            for (int i = 0; i < int(bone.size()); ++i) use.push_back(i);
        // The area of each tube, 2 pi r l, decides how many cells it takes.
        std::vector<float> area(use.size(), 0.f);
        float total = 0;
        for (size_t q = 0; q < use.size(); ++q) {
            const int i = use[q];
            const float l = std::max(glm::length(bone[i].to - bone[i].from), .02f);
            area[q] = 2 * float(k::pi) * (fleshAt(i, .5f) + (pass ? cloth : 0.f)) * l;
            total += area[q];
        }
        for (size_t q = 0; q < use.size(); ++q) {
            const int i = use[q];
            const float l = std::max(glm::length(bone[i].to - bone[i].from), .02f);
            const vec3 d = bone[i].to - bone[i].from;
            const float flat = i == 2 || i == 1 || i == 0 ? 1.35f : 1.f;
            const int mine = std::max(8, int(n * area[q] / std::max(total, 1e-6f)));
            // A square patch for each cell: the rings along the bone and the cells in each ring come
            // from the shape of the tube, thus the patches stay nearly square.
            const float ring = 2 * float(k::pi) * (fleshAt(i, .5f) + (pass ? cloth : 0.f));
            const int rows = std::clamp(int(std::lround(std::sqrt(mine * l / std::max(ring, 1e-4f)))), 2, 64);
            const int cols = std::max(3, mine / rows);
            // The radius that covers the patch. Circles leave corners open, thus they are a little
            // larger than the exact figure.
            const float patch = std::sqrt(area[q] / float(rows * cols) / float(k::pi)) * 1.18f;
            // The head is a ball, not a tube. Its cells go on lines of latitude, and each line holds
            // fewer cells near the top and the bottom, exactly as a globe does.
            const bool ball = i == head;
            for (int row = 0; row < rows; ++row) {
                const float u = (row + .5f) / rows;
                // On a ball the circle at the latitude u is narrower than the middle by sin(pi u).
                const float band = ball ? std::sin(float(k::pi) * u) : 1.f;
                const int here = ball ? std::max(3, int(std::lround(cols * band))) : cols;
                for (int col = 0; col < here; ++col) {
                    // Each second ring is turned by half a step, which packs the cells as a honeycomb.
                    const float a = float(2 * k::pi * ((col + .5f * (row & 1)) / here + rng.uniform() * .06));
                    const float r = (ball ? fleshAt(i, .5f) : fleshAt(i, u)) + (pass ? cloth : 0.f);
                    const float wide = ball ? band : 1.f;   // the ring shrinks towards the poles
                    // On a ball the ring also moves along the bone, from one pole to the other.
                    const float along = ball ? .5f - .5f * std::cos(float(k::pi) * u) : u;
                    add(pass ? Flesh::Cloth : Flesh::Skin, i,
                        bone[i].from + d * (along + float(rng.uniform() - .5) * (ball ? .0f : .04f)) +
                            vec3(std::cos(a), 0, std::sin(a) * flat) * (r * wide),
                        patch, i);
                }
            }
        }
    }
}

int HumanBody::countOf(Flesh t) const {
    const int i = int(t);
    return i >= 0 && i < int(count_.size()) ? count_[i] : 0;
}

// ---- The walk ------------------------------------------------------------------------------------
//
// The legs do not swing like pendulums. A foot stands still on the ground while the body goes over it,
// and then it lifts and goes forward. The code therefore sets the path of the foot and finds the
// angles of the hip and the knee from it. That is inverse kinematics: with two bones of equal length
// the law of cosines gives the answer in closed form, with no search.

static constexpr double kStride = .52; // metres that one foot travels in one step
static constexpr double kLift = .11;   // how high a foot lifts while it goes forward
static constexpr double kAnkle = .08;  // height of the ankle above the ground

// How high the hips stand at this moment. A person who walks keeps the knees a little bent, thus the
// hips stand lower than in the rest position; they also rise and fall twice in each step.
static double hipHeight(double phase, float walk) {
    return .92 - walk * .055 + walk * .012 * std::cos(4 * k::pi * phase);
}

// The place of one foot, in the plane of the walk. `t` is the phase of that leg: 0 to 0.5 it stands on
// the ground, 0.5 to 1 it goes forward through the air.
static void footAt(double t, float walk, double &x, double &y) {
    t = t - std::floor(t);
    if (t < .5) {
        const double u = t / .5;
        x = kStride * walk * (.5 - u); // the ground does not move, thus the foot goes backwards
        y = kAnkle;
        return;
    }
    const double u = (t - .5) / .5;
    x = kStride * walk * (u - .5);
    y = kAnkle + kLift * walk * std::sin(k::pi * u);
}

// The angles of the thigh and the knee that put the foot at its place. `leg` is 0 for the left leg and
// 1 for the right leg; the two legs are half a step apart.
static void legAngles(int leg, double phase, float walk, float &thigh, float &shin, float &foot) {
    thigh = shin = foot = 0;
    if (walk <= 0) return; // the body stands: the bones keep their rest position exactly
    const double t = phase + (leg ? .5 : 0);
    double fx, fy;
    footAt(t, walk, fx, fy);
    const double a = .42, b = .42;    // thigh and shin, metres
    const double most = (a + b) * .9995; // a leg that is straight still has a knee
    const double hy = hipHeight(phase, walk);
    // A leg cannot stretch. If the step is too long for it, the step becomes shorter: a foot that
    // floats above the ground would show at once, a shorter step would not.
    const double drop = hy - fy;
    const double canX = std::sqrt(std::max(0., most * most - drop * drop));
    fx = std::clamp(fx, -canX, canX);
    const double dx = fx, dy = fy - hy;
    const double len = std::clamp(std::sqrt(dx * dx + dy * dy), .05, most);
    const double phi = std::atan2(dx, -dy);                                 // the line from hip to foot
    // The law of cosines gives the angle between that line and the thigh.
    const double alpha = std::acos(std::clamp((len * len + a * a - b * b) / (2 * a * len), -1., 1.));
    thigh = float(phi + alpha);
    shin = float(-2 * alpha); // the knee of a person bends backwards only
    // The foot stays flat on the ground while it carries the body, and points down a little in the air.
    const double air = t - std::floor(t) < .5 ? 0. : .35;
    foot = float(-(phi - alpha) + air);
}

// The turn of one bone, as an angle around the z axis. A bone that the walk does not move gives 0.
static float swingOf(int bone, double phase, double walk_) {
    const float walk = float(walk_);
    const double w = 2 * k::pi * phase;
    float thigh, shin, foot;
    switch (bone) {
    case 11: legAngles(0, phase, walk, thigh, shin, foot); return thigh;
    case 12: legAngles(0, phase, walk, thigh, shin, foot); return shin;
    case 13: legAngles(0, phase, walk, thigh, shin, foot); return foot;
    case 14: legAngles(1, phase, walk, thigh, shin, foot); return thigh;
    case 15: legAngles(1, phase, walk, thigh, shin, foot); return shin;
    case 16: legAngles(1, phase, walk, thigh, shin, foot); return foot;
    // The arms swing against the legs. This holds the body straight: without it a walking person
    // would turn a little with every step.
    case 5: return float(walk * -.38 * std::sin(w));
    case 8: return float(walk * .38 * std::sin(w));
    case 6: return float(-walk * (.22 + .18 * std::max(0., std::sin(w))));  // the elbow stays bent
    case 9: return float(-walk * (.22 + .18 * std::max(0., -std::sin(w)))); //
    case 1: return float(walk * .035 * std::sin(2 * w)); // the body leans a little with each step
    default: return 0;
    }
}

// Turns a vector around the z axis. The body stands along y and walks along x, thus one angle is
// enough for every joint: a knee, a hip and a shoulder all swing in the same plane.
static vec3 turnZ(vec3 v, float a) {
    const float c = std::cos(a), s = std::sin(a);
    return {v.x * c - v.y * s, v.x * s + v.y * c, v.z};
}

// Follows the chain of bones from the hips to this bone. It gives the start of the bone and the angle
// that the bone has turned. A bone turns with every bone above it, thus the angles add up.
void HumanBody::chain(int b, double phase, float walk, vec3 &out, float &turn) const {
    const auto &bone = boneList();
    const int up = bone[b].parent;
    if (up < 0) {
        out = bone[b].from;
        // The same height that the legs solve for. One function for both keeps the feet on the
        // ground: if the chain put the hips higher than the legs expect, every foot would float.
        out.y = float(hipHeight(phase, walk));
        out.z += float(walk * .010 * std::sin(2 * k::pi * phase)); // the body leans from side to side
        turn = swingOf(b, phase, walk);
        return;
    }
    vec3 pFrom;
    float pTurn;
    chain(up, phase, walk, pFrom, pTurn);
    // The bone hangs on its parent. The step from the start of the parent to the start of this bone
    // turns with the parent, thus the whole limb follows.
    out = pFrom + turnZ(bone[b].from - bone[up].from, pTurn);
    turn = pTurn + swingOf(b, phase, walk);
}

void HumanBody::boneAt(int b, double phase, float walk, vec3 &from, vec3 &to) const {
    float turn;
    chain(b, phase, walk, from, turn);
    to = from + turnZ(boneList()[b].to - boneList()[b].from, turn);
}

vec3 HumanBody::place(const BodyCell &c, double phase, float walk) const {
    vec3 from;
    float turn;
    chain(c.bone, phase, walk, from, turn);
    // c.local is the place of the cell measured from the start of its bone, in the rest position. It
    // turns with the bone and keeps its distance, thus the flesh follows the bone exactly.
    return from + turnZ(c.local, turn);
}


// ---- The rebuild -----------------------------------------------------------------------------------

namespace {
// A smooth step from 0 to 1 with no jump in the speed at either end.
double ease(double u) {
    u = std::clamp(u, 0., 1.);
    return u * u * (3 - 2 * u);
}
// The body is built with y upwards, which is the usual way to measure a person. The scenes of this
// program use z upwards. This turns one into the other: the body still looks along +x.
vec3 toScene(vec3 p) { return {p.x, -p.z, p.y}; }
} // namespace

// Where the cluster of one kind of cell waits. The clusters stand in a ring, so that each one is
// clear of the others and all of them fit in one view.
vec3 Rebuild::clusterAt(Flesh f, double t) const {
    const int i = int(f);
    const double a = i * 2 * k::pi / int(Flesh::Count) + .3;
    const double r = 1.15 * scale_;
    // The ring turns slowly while it waits, which shows that the clusters are solid groups.
    const double turn = .10 * std::max(0., std::min(t, hold) - apart);
    return {float(std::cos(a + turn) * r), float(std::sin(a + turn) * r),
            float(.95 * scale_ + std::sin(i * 2.1) * .30 * scale_)};
}

int Rebuild::stepOf(double t) {
    if (t < hold) return -1;
    return std::min(4, int((t - hold) / perStep));
}

double Rebuild::walkPhase(double t) const { return t < walks ? 0 : std::fmod((t - walks) * .85, 1.); }

// How far the person has walked. The step of the walk is 0.52 m, and the walk takes 0.85 steps a
// second, thus the speed is about 0.44 metres a second: a slow walk in a park.
float Rebuild::forward(double t) const {
    return t < walks ? 0 : float((t - walks) * .85 * .52 * scale_);
}

void Rebuild::begin(const std::vector<vec3> &from, uint64_t seed, float scale) {
    scale_ = scale;
    // A real person holds about thirty million million cells and a worm about a thousand, thus no
    // true number can be drawn. Six thousand is the number that makes a solid figure on the screen.
    const int n = 6000;
    body.make(n, seed);
    cell.clear();
    cell.reserve(body.cell.size());
    uint64_t rng = seed * 2654435761ull + 12345;
    const auto rand01 = [&rng] {
        rng = rng * 6364136223846793005ull + 1442695040888963407ull;
        return double(rng >> 11) / double(1ull << 53);
    };
    for (size_t i = 0; i < body.cell.size(); ++i) {
        Move m;
        m.index = int(i);
        // Each cell of the person comes from one cell of the worm. The worm has about as many cells
        // as the figure, thus the two lists can be matched one to one.
        m.start = from.empty() ? vec3(0) : from[i % from.size()];
        const Flesh f = body.cell[i].tissue;
        // Inside its cluster a cell sits at a random place in a small ball. The radius follows from
        // the number of cells of that kind, so that a large group makes a larger ball.
        const double rad = .21 * scale_ * std::cbrt(double(std::max(1, body.countOf(f))) / 600);
        const double u = rand01() * 2 - 1, a = rand01() * 2 * k::pi, s = std::cbrt(rand01());
        const double w = std::sqrt(std::max(0., 1 - u * u));
        m.cluster = vec3(float(s * w * std::cos(a) * rad), float(s * w * std::sin(a) * rad), float(s * u * rad));
        m.target = toScene(body.place(body.cell[i], 0, 0)) * scale_;
        m.delay = float(rand01() * (perStep * .72));
        cell.push_back(m);
    }
}

void Rebuild::at(double t, std::vector<Speck> &out) const {
    out.clear();
    out.reserve(cell.size());
    const double walk = t < walks ? 0 : std::min(1., (t - walks) / 1.2);
    const double phase = walkPhase(t);
    const float ahead = forward(t);
    for (const Move &m : cell) {
        const BodyCell &bc = body.cell[size_t(m.index)];
        const Flesh f = bc.tissue;
        const vec3 ring = clusterAt(f, t) + m.cluster;
        Speck s;
        s.tissue = f;
        s.size = bc.size * scale_;
        s.colour = tissueColour(f);
        // The time when this cell flies into the body: its step, and its own small delay.
        const double go = hold + tissueStep(f) * perStep + m.delay;
        if (t < apart) {
            // 1. The worm comes apart. Each cell leaves on a curve, thus the body opens out instead
            //    of bursting: the curve is the straight line plus a lift that peaks in the middle.
            const double u = ease(t / apart);
            s.pos = glm::mix(m.start, ring, float(u));
            s.pos.z += float(std::sin(u * k::pi) * .25 * scale_);
            s.lit = float(1 - u);
        } else if (t < go) {
            s.pos = ring; // 2. it waits with its own kind
            s.lit = 0;
        } else if (t < go + perStep) {
            // 3. it falls into its place in the body. The curve rises first and falls at the end,
            //    thus the cells drop into the body instead of sliding into it.
            const double u = ease((t - go) / perStep);
            const vec3 end = walk > 0 ? toScene(body.place(bc, phase, float(walk))) * scale_ : m.target;
            s.pos = glm::mix(ring, end, float(u));
            s.pos.z += float(std::sin(u * k::pi) * .45 * scale_ * (1 - u * .4));
            s.lit = float(std::sin(u * k::pi));
        } else {
            s.pos = toScene(body.place(bc, phase, float(walk))) * scale_; // 4. part of the body
            s.lit = 0;
        }
        s.pos.x += ahead;
        out.push_back(s);
    }
}
// ---- Where each kind of cell sits in the body ------------------------------------------------------
//
// Three groups of cells had no place of their own before: the pharynx, the sheath and socket cells, and
// the ventral blast cells. They kept the place the embryo gave them, thus they stayed loose balls inside
// a body whose other cells had already melted into skin, muscle and gut. The three functions below give
// each of them the place that the real animal has. The name of the cell is the key: the researchers who
// followed the embryo named every cell after the part it builds (Sulston and Horvitz 1977), thus the
// name alone says where the cell belongs.
//
// All three take `had`, the angle the cell already has in the ball of cells, and return a place in the
// tube of the body: `along` from the nose (0) to the tail (1), `ring` from the middle line (0) to the
// skin (1), and `angle` round the body, where 0 is the back and pi is the belly.

// True when `name` starts with `pre`.
bool WormParts::starts(const std::string &name, const char *pre) {
    return name.compare(0, strlen(pre), pre) == 0;
}

// The side that the letters of a name give: D is the back, V is the belly, L and R are the two sides.
// A name such as "pm3VL" means the belly on the left. Cells with no letter keep the angle they had.
float WormParts::sideOf(const std::string &name, float had) {
    const bool d = name.find('D') != std::string::npos, v = name.find('V') != std::string::npos;
    const bool l = name.find('L') != std::string::npos, r = name.find('R') != std::string::npos;
    if (d && !l && !r) return 0;                    // the back
    if (v && !l && !r) return float(k::pi);         // the belly
    if (d && l) return -float(k::pi) * .25f;        // back left
    if (d && r) return float(k::pi) * .25f;         // back right
    if (v && l) return -float(k::pi) * .75f;        // belly left
    if (v && r) return float(k::pi) * .75f;         // belly right
    if (l) return -float(k::pi) * .5f;              // the left side
    if (r) return float(k::pi) * .5f;               // the right side
    return had;
}

// The pharynx: the throat of the worm, a muscular pump of 80 cells in the first sixth of the body.
// It is a tube with two swellings. From the mouth: a narrow procorpus, the metacorpus which is the
// first bulb, a narrow isthmus, and the terminal bulb which holds a grinder that breaks the bacteria.
// The muscles are named pm1 to pm8 from the mouth backwards, the marginal cells mc1 to mc3, and the
// gland cells g1 and g2 sit in the last bulb. That order is what places each cell here.
void WormParts::pharynx(const std::string &name, float had, double r01, float &along, float &ring,
                         float &angle) {
    int part = 2; // 0 mouth, 1 procorpus, 2 metacorpus, 3 isthmus, 4 terminal bulb
    if (starts(name, "pm1") || starts(name, "pm2") || starts(name, "e1") || starts(name, "e2") ||
        starts(name, "e3"))
        part = 0;
    else if (starts(name, "pm3") || starts(name, "mc1"))
        part = 1;
    else if (starts(name, "pm4") || starts(name, "mc2") || starts(name, "MC"))
        part = 2;
    else if (starts(name, "pm5") || starts(name, "I") || starts(name, "NSM") || starts(name, "M1") ||
             starts(name, "M2") || starts(name, "M3") || starts(name, "M4") || starts(name, "M5"))
        part = 3;
    else if (starts(name, "pm6") || starts(name, "pm7") || starts(name, "pm8") || starts(name, "mc3") ||
             starts(name, "g1") || starts(name, "g2"))
        part = 4;
    // The length of each part and how wide the tube is there. The two bulbs are the wide places.
    static const float at[5] = {.004f, .035f, .082f, .116f, .146f};
    static const float len[5] = {.028f, .045f, .032f, .028f, .034f};
    static const float wide[5] = {.17f, .25f, .44f, .19f, .46f};
    along = at[part] + float(r01) * len[part];
    ring = wide[part] * (.55f + .45f * float(r01));
    angle = sideOf(name, had);
}

// The sheath and socket cells: the glia of the worm. Each sense organ of the head is a bundle of nerve
// endings held in a sheath cell and let out through the skin by a socket cell. Nearly all of them sit
// at the nose, round the four kinds of sense organ: amphid (AM), inner labial (IL), outer labial (OL)
// and cephalic (CEP). The phasmid pair (PH) is the matching organ in the tail, and the two deirids
// (ADE, PDE) sit at the sides. The rest are the seam cells, a row down each side that lays the ridges
// of the skin, and the excretory cell, whose two canals run the whole length of the body.
void WormParts::glia(const std::string &name, float had, double r01, float &along, float &ring,
                      float &angle) {
    if (starts(name, "AM") || starts(name, "IL") || starts(name, "OL") || starts(name, "CEP") ||
        starts(name, "URA") || starts(name, "URB") || starts(name, "URX")) {
        along = .004f + float(r01) * .022f; // a close ring of cells at the nose
        ring = .58f + .26f * float(r01);
        angle = sideOf(name, had);
    } else if (starts(name, "PH")) {
        along = .955f + float(r01) * .02f; // the phasmid, in the tail
        ring = .72f;
        angle = had < 0 ? -float(k::pi) * .5f : float(k::pi) * .5f;
    } else if (starts(name, "ADE")) {
        along = .21f; // the anterior deirid, at the side just behind the pharynx
        ring = .86f;
        angle = had < 0 ? -float(k::pi) * .5f : float(k::pi) * .5f;
    } else if (starts(name, "PDE")) {
        along = .62f; // the posterior deirid
        ring = .86f;
        angle = had < 0 ? -float(k::pi) * .5f : float(k::pi) * .5f;
    } else if (starts(name, "exc") || starts(name, "G1") || starts(name, "G2")) {
        along = .13f + float(r01) * .06f; // the excretory cell, behind the pharynx on the belly side
        ring = .62f;
        angle = float(k::pi) * (.82f + .36f * float(r01));
    } else {
        along = .06f + float(r01) * .88f; // the seam: one row down each side, under the skin
        ring = .95f;
        angle = had < 0 ? -float(k::pi) * .5f : float(k::pi) * .5f;
    }
}

// The cells that build the rest: the twelve ventral blast cells P1 to P12 and the W cell, which lie in
// a single row down the belly and later make the ventral nerve cord and the vulva; the coelomocytes,
// six round cells that float in the body cavity and clean it; and the cells of the rectum at the tail.
void WormParts::other(const std::string &name, float had, double r01, float &along, float &ring,
                       float &angle) {
    if (name.size() > 1 && name[0] == 'P' && (isdigit(name[1]) != 0)) {
        // P1 at the head, P12 at the tail: the number in the name gives the place in the row.
        const int n = atoi(name.c_str() + 1);
        along = .20f + std::clamp(n, 1, 12) / 12.f * .68f;
        ring = .90f;
        angle = float(k::pi) + float(r01 - .5) * .12f;
    } else if (name == "W cell") {
        along = .88f;
        ring = .90f;
        angle = float(k::pi);
    } else if (name.find("nucleus") != std::string::npos) {
        along = .26f + float(r01) * .36f; // the coelomocytes, loose in the body cavity
        ring = .50f;
        angle = had < 0 ? -float(k::pi) * .5f : float(k::pi) * .5f;
    } else if (starts(name, "B") || starts(name, "Y") || starts(name, "U") || starts(name, "F") ||
               starts(name, "K")) {
        along = .90f + float(r01) * .05f; // the rectum and the cells round it
        ring = .55f;
        angle = float(k::pi) * (.8f + .4f * float(r01));
    } else {
        along = .02f + float(r01) * .05f; // the last few: mesoderm of the head, inside the nerve ring
        ring = .52f;
        angle = sideOf(name, had);
    }
}

} // namespace qc
