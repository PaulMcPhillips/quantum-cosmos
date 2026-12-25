// Draws living cells that press against each other, for example a tissue or an embryo.
//
// Each cell is a ball. Where two balls overlap, a flat wall cuts both of them. The result looks like a real
// tissue: the free sides are round, and the sides that touch are flat. The graphics card calculates the exact
// surface for each pixel. It also shows the nucleus through the soft body of the cell.
#pragma once
#include "render.h"

namespace qc {
struct CellBody { // must agree with cells.vert and cells.frag
    vec3 pos;     // relative to the origin of the scene
    float radius;
    vec4 colour;           // linear light. a: 0 to 1, how much of the nucleus you can see
    vec4 nucleus;          // colour, and its radius relative to the cell (0 = none)
    uint32_t first, count; // its walls
    float glow;            // 1 = selected
    float flat_;           // 0 round and wet, 1 dry and flat (skin)
};

struct CellsLook {
    dvec3 origin{0};
    vec4 cut{0, 0, 1, 1e9f}; // all cells on the front side of this plane are away. Relative to the origin
    float shade = .8f;       // darkness of the shadows
    dvec3 focus{0};          // middle of the area with shadows
    float reach = 10;        // half size of this area
    float clear = 0;         // 0 to 1: the bodies become transparent, only the nuclei stay
};

class Cells {
public:
    Cells();
    // walls: normal, and the distance from the middle of the cell. See wall().
    void draw(const View &v, const std::vector<CellBody> &cells, const std::vector<vec4> &walls,
              const CellsLook &look, GLuint target, int w, int h);

    // The wall between two cells with the radii a and b. d: from the middle of the first cell to the second
    // one.
    static vec4 wall(vec3 d, float a, float b);

    // ---- The melt
    //
    // One cell of a worm is a thousandth of a millimetre. As soon as the camera pulls back far enough to
    // hold the whole animal, each cell covers less than one pixel, and the picture becomes a cloud of
    // noise. A real body does not look like that: the eye sees sheets of skin, bones and organs, because
    // the cells of a living thing are packed with no space between them.
    //
    // These two functions do the same for the picture. meltAt() measures how small the cells are now, and
    // melt() then grows each cell into its neighbours, gives it the mean colour of its own kind and takes
    // its nucleus away. The change is smooth with the distance, thus nothing jumps while the user zooms.

    // How strongly the cells must melt at this distance, 0 (each cell alone) to 1 (one solid sheet).
    // origin: the point that CellBody::pos counts from, which is CellsLook::origin.
    static float meltAt(const View &v, dvec3 origin, const std::vector<CellBody> &cells);

    // Melts the cells. `kind` holds one group number (0 to 63) for each cell, and the cells of one group
    // melt into one body. An empty `kind` keeps every colour as it is, which suits a picture that already
    // colours the cells by something else, for example by family.
    static void melt(std::vector<CellBody> &cells, const std::vector<uint8_t> &kind, float m);

    // Finds all walls of all cells and sets CellBody::first and count. near_(i, f) must call f(j) for each
    // cell j that can touch cell i.
    template <class F>
    static void makeWalls(std::vector<CellBody> &cells, std::vector<vec4> &walls, F near_);

private:
    GLuint cellB = 0, wallB = 0, vao = 0, shadowT = 0, shadowF = 0;
    size_t cellRoom = 0, wallRoom = 0;
    Shader body{"cells.vert", "cells.frag"}, shadow{"cells.vert", "cells_shadow.frag"};
    static constexpr int shadowSize = 2048;
};

template <class F>
void Cells::makeWalls(std::vector<CellBody> &cells, std::vector<vec4> &walls, F near_) {
    const int n = int(cells.size());
    constexpr int most = 24; // walls for one cell
    static std::vector<vec4> all;
    static std::vector<int> count;
    all.resize(size_t(n) * most);
    count.assign(n, 0);
    parallelFor(
        n,
        [&](int a, int e) {
            for (int i = a; i < e; ++i) {
                vec4 *mine = &all[size_t(i) * most];
                int c = 0;
                near_(i, [&](int j) {
                    if (j == i) return;
                    const vec3 d = cells[j].pos - cells[i].pos;
                    const float R = cells[i].radius, q = cells[j].radius, l2 = glm::dot(d, d);
                    if (l2 >= (R + q) * (R + q) || l2 < 1e-10f) return;
                    const vec4 w = wall(d, R, q);
                    if (w.w >= R) return; // the wall does not reach this cell
                    if (c < most) {
                        mine[c++] = w;
                        return;
                    }
                    int far_ = 0; // the list is full: replace the wall that is farthest away
                    for (int k = 1; k < most; ++k)
                        if (mine[k].w > mine[far_].w) far_ = k;
                    if (w.w < mine[far_].w) mine[far_] = w;
                });
                count[i] = c;
            }
        },
        128);
    walls.clear();
    for (int i = 0; i < n; ++i) {
        cells[i].first = uint32_t(walls.size());
        cells[i].count = uint32_t(count[i]);
        walls.insert(walls.end(), &all[size_t(i) * most], &all[size_t(i) * most] + count[i]);
    }
}
} // namespace qc
