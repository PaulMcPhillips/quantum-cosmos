// A large, old oak: branches that divide again and again, and thousands of leaves at their ends.
// The unit is the width of the landscape. (0, 0) is the foot of the tree, and y goes up.
#pragma once
#include "render.h"

namespace qc {
// One soft curve, see shaders/evo_curve.vert
struct Curve {
    vec2 a, b, c, d;        // start, two points that pull the curve, end
    float from, to;         // half of the width at the start and at the end
    float kind, number;     // 0 a line, 1 bark, 2 a line with moving light
    vec4 colour, colourEnd; // linear colour and opacity
};

struct OakLeaf {
    vec4 place; // x, y, depth (-1 far, 1 near), size
    vec4 look;  // direction of its light side, angle, number
};

struct Oak {
    std::vector<Curve> wood;     // the thick branches come last
    std::vector<OakLeaf> leaves; // from far to near
    size_t behind = 0;           // so many leaves stand behind the wood

    explicit Oak(uint64_t seed);

private:
    Rng rng;
    std::vector<vec4> ends; // where a cluster of leaves grows: x, y, depth, size
    void grow(vec2 at, vec2 dir, float length, float wide, float depth, int level);
};
} // namespace qc
