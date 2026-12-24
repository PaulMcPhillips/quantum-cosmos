// How cells build a tissue: a ball, a hollow ball, a tube, or an embryo with folds.
//
// The model is from Nissen, Ronhild, Trusina and Sneppen (2018, eLife 7, e38407). Each cell is a point with
// two arrows: p shows its outer side ("apical-basal polarity"), and q shows a direction in the sheet of cells
// ("planar cell polarity"). Two cells pull each other if they touch and if their arrows have the correct
// angles. Three numbers give the strength of the three rules. With only these rules, the cells find complex
// shapes by themselves. No cell knows the plan.
#pragma once
#include "../core/util.h"

namespace qc {
class Tissue {
public:
    struct Cell {
        vec3 pos, p, q;
        float size = 1; // 1 = the normal size. A cell of an early embryo is larger
        int kind = 0;   // 0 outer layer, 1 the layer that goes inside, 2 a tumour, 3 a cell that dies
        int family = 0; // number of its ancestor in the embryo with 8 cells
        uint32_t id = 0, mother = 0;
        float next = 1e9f; // time of the next division
        int age = 0;       // number of divisions since the start
    };

    struct State {
        std::vector<Cell> cell;
        double time = 0;
        uint64_t steps = 0;
        uint32_t ids = 1;
        int phase = 0; // a step of the development that is already done. The space uses it
    } s;

    struct Kind { // the rules of one kind of cell
        // Strength of the three rules. Their sum is 1
        float side = 1;     // cells sit next to each other, with their outer sides in the same direction
        float order = 0;    // the arrows q point in the same direction
        float along = 0;    // cells pull more strongly in the direction across q: the sheet becomes longer
        bool plain = false; // no arrows: the cells only stick together
        float stick = 1;    // strength of the glue between two cells of this kind
        float bend = 0; // the outer side is narrow. Each cell leans to its neighbours by this angle (radians)
        double divide = 0;    // time between two divisions. 0 = no divisions
        bool growing = false; // the new cells grow to the size of the old ones
    };

    static constexpr int kinds = 4;
    Kind kind[kinds];
    float unlike = 1;     // strength of the glue between two different kinds
    float noise = .0025f; // random motion because of heat and of the work in the cells
    float pressure = 0;   // the cells pump water into the hollow space
    float skin = 0;       // radius of the elastic layer around a young embryo. 0 = no layer
    float squeeze = 0;    // the tissue on the left and on the right pushes a sheet together
    bool stuck = false;   // the outer sides of the cells hold on to this layer
    int most = 1000;      // the divisions stop at this number of cells
    static constexpr float dt = .12f;
    static constexpr float rest = 2.01f; // distance between two normal cells that touch

    void ball(int n, uint64_t seed);               // random places in a ball, random arrows
    void hollow(int n, uint64_t seed, bool order); // on a sphere, the arrows p point to the outside
    void sheet(int n, uint64_t seed);              // a flat piece
    void egg(int divisions);                       // one cell with the volume of 2^divisions normal cells
    void step(int count);
    void split(size_t i); // cell i divides
    void remove(size_t i);
    void outward();              // the outer sides of all cells point away from the middle of the tissue
    int find(uint32_t id) const; // number of the cell with this id, or -1
    void lower(float part);      // the cells in the lowest part of the embryo get kind 1

    float touching() const { return meanNear; } // mean number of neighbours

    double hollowness() const; // 0: a full ball, 1: all cells are on the surface

    // Calls f(j) for all cells that are near cell i. The list is from the last step.
    template <class F>
    void near(int i, F f) const {
        if (i < 0 || i + 1 >= int(start.size())) return; // the list is older than the cells
        const int n = int(s.cell.size());
        for (int k = start[i]; k < start[i + 1]; ++k)
            if (list[k] < n) f(list[k]);
    }

    void neighbours(); // makes the lists again. step() calls it when necessary

private:
    std::vector<int> start, list;        // candidates of each cell
    std::vector<std::vector<int>> touch; // the cells that really touch (Gabriel rule)
    std::vector<vec3> force, turnP, turnQ;
    float meanNear = 0;
};
} // namespace qc
