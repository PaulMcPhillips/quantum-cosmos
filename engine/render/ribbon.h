// Draws the chain of a protein as a ribbon, in the way of the drawings of Jane Richardson (1981): a helix is a
// wide band that turns, a strand is a flat arrow, and all other parts are a thin tube.
#pragma once
#include "render.h"

namespace qc {
class Ribbon {
public:
    struct Node { // one amino acid
        vec3 pos;    // nm
        vec3 side;   // direction in the plane of the ribbon
        int shape;   // 0 tube, 1 helix, 2 strand
        vec3 colour; // linear light
        float glow = 0;
    };

    // Adds one chain. dt: time since the last picture. The ribbon changes its width slowly when the shape of an
    // amino acid changes.
    void add(const std::vector<Node> &chain, const View &v, double dt);
    void draw(); // draws all chains, then makes the list empty

private:
    struct Vertex {
        vec3 pos, normal;
        vec4 colour;
    };

    std::vector<Vertex> list;
    std::vector<glm::vec2> size; // half width and half thickness of each amino acid now
    Shader shader{"ribbon.vert", "ribbon.frag"};
    Mesh mesh{sizeof(Vertex), {{3, 0}, {3, 12}, {4, 24}}, 0};
};
} // namespace qc
