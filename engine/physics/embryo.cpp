#include "embryo.h"
#include <algorithm>
#include <fstream>

namespace qc {
const char *Embryo::kindName(int k) {
    static const char *n[] = {"divides", "dies",  "germ cell", "gut",     "muscle",
                              "nerve",   "other", "skin",      "support", "throat"};
    return n[std::clamp(k, 0, int(KindCount) - 1)];
}

// Colours in linear light. The kinds of tissue use the colours of a textbook of anatomy.
vec3 Embryo::kindColour(int k) {
    static const vec3 c[] = {{.16f, .26f, .42f}, {.10f, .10f, .11f}, {.42f, .30f, .54f}, {.52f, .36f, .05f},
                             {.56f, .10f, .08f}, {.80f, .70f, .16f}, {.24f, .26f, .30f}, {.10f, .32f, .44f},
                             {.30f, .42f, .14f}, {.52f, .20f, .34f}};
    return c[std::clamp(k, 0, int(KindCount) - 1)];
}

static int kindNumber(const std::string &s) {
    for (int i = 0; i < Embryo::KindCount; ++i)
        if (s == Embryo::kindName(i)) return i;
    if (s == "germ") return Embryo::Germ;
    return Embryo::Divides;
}

bool Embryo::load(const std::string &folder) {
    cell.clear();
    track.clear();
    auto rows = readCsv(folder + "/worm_cells.csv"); // this function removes the headline itself
    if (rows.size() < 2) return false;
    uint32_t at = 0;
    for (size_t i = 0; i < rows.size(); ++i) {
        auto &r = rows[i];
        if (r.size() < 7) continue;
        Cell c;
        c.tree = r[0];
        c.mother = int(toNumber(r[1]));
        c.first = int(toNumber(r[2]));
        c.last = int(toNumber(r[3]));
        c.kind = kindNumber(r[4]);
        c.name = r[5];
        c.text = r[6];
        c.at = at;
        at += uint32_t(c.last - c.first + 1);
        minutes = std::max(minutes, c.last);
        cell.push_back(std::move(c));
    }
    // The children of each cell, and the eight families of the embryo
    for (size_t i = 0; i < cell.size(); ++i) {
        const int m = cell[i].mother;
        if (m >= 0 && m < int(i)) cell[m].child.push_back(int(i));
        cell[i].family = m < 0 ? int(i) : cell[i].tree.size() <= 3 ? int(i) : cell[m].family;
    }
    // The places: three whole numbers of 16 bits for each cell and minute, in hundredths of a micrometre.
    std::ifstream f(folder + "/worm_tracks.bin", std::ios::binary);
    if (!f) {
        cell.clear();
        return false;
    }
    track.resize(at);
    f.read(reinterpret_cast<char *>(track.data()), std::streamsize(at * sizeof(glm::i16vec3)));
    if (!f) {
        cell.clear();
        return false;
    }
    vec3 lo(1e9f), hi(-1e9f);
    for (auto &p : track) {
        const vec3 q = vec3(p) * .01f;
        lo = glm::min(lo, q);
        hi = glm::max(hi, q);
    }
    size = hi - lo;
    // The middle of the egg becomes the origin, and the embryo lies along x.
    const vec3 mid = (lo + hi) * .5f;
    for (auto &p : track) p = glm::i16vec3(glm::round((vec3(p) * .01f - mid) * 100.f));
    return true;
}

vec3 Embryo::place(int i, double minute) const {
    const Cell &c = cell[i];
    const double t = std::clamp(minute, double(c.first), double(c.last)) - c.first;
    const int a = int(t), b = std::min(a + 1, c.last - c.first);
    const float f = float(t - a);
    return glm::mix(vec3(track[c.at + a]), vec3(track[c.at + b]), f) * .01f;
}

void Embryo::living(double minute, std::vector<int> &out) const {
    out.clear();
    for (size_t i = 0; i < cell.size(); ++i)
        if (alive(int(i), minute)) out.push_back(int(i));
}
} // namespace qc
