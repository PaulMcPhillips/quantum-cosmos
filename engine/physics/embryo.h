// The embryo of the worm Caenorhabditis elegans: the measured place of every cell in each minute.
//
// Researchers followed each cell of a living embryo in a microscope (Moyle et al. 2021). This class reads
// their tracks and the names of the cells, and it gives the state at any time. Thus the simulation here is a
// measurement, not a model: the embryo is the only animal whose complete cell family is known.
#pragma once
#include "../core/util.h"
#include <string>

namespace qc {
class Embryo {
public:
    enum Kind { Divides, Dies, Germ, Gut, Muscle, Nerve, Other, Skin, Support, Throat, KindCount };

    struct Cell {
        std::string tree;        // its place in the family: each letter is one division
        std::string name;        // its name in the anatomy, for example "head muscle"
        std::string text;        // what it does in the worm
        int mother = -1;         // number in this list, or -1
        int first = 0, last = 0; // the minutes with a measurement
        int kind = Divides;
        int family = 0;  // number of its ancestor in the embryo with 8 cells
        uint32_t at = 0; // place of its first point in `track`
        std::vector<int> child;
    };

    bool load(const std::string &folder);

    bool ready() const { return !cell.empty(); }

    std::vector<Cell> cell;
    int minutes = 0; // the last minute with a measurement
    vec3 size{0};    // the egg, micrometres

    // The place of a cell in micrometres. Between two minutes, it moves in a straight line.
    vec3 place(int i, double minute) const;

    bool alive(int i, double minute) const {
        return minute >= cell[i].first - .5 && minute <= cell[i].last + .5;
    }

    // All cells that exist at this minute.
    void living(double minute, std::vector<int> &out) const;

    static const char *kindName(int k);
    static vec3 kindColour(int k);

private:
    std::vector<glm::i16vec3> track; // 0.01 micrometres
};
} // namespace qc
