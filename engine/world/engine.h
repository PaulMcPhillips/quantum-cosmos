// The services that all parts of the engine share: the renderer, the data tables, the overlays and the names
// in the picture. A program makes one object of this type and gives it to all spaces.
//
// The engine draws no menus. It also does not know which program uses it: the game in the folder "game" and
// the editor in the folder "editor" both use the same engine.
#pragma once
#include <algorithm>
#include "../core/constants.h"
#include "../physics/atom.h"
#include "../render/render.h"

namespace qc {
// The fields and marks that the user can switch on and off. They are the same for all spaces.
struct Overlays {
    bool radiation = false, gravity = false, magnetic = false, paths = true, labels = true, plates = false;
    bool plateColours = false, seaFloor = false; // two more views for the plate tectonics
};

// The colour of a text: red, green, blue and opacity, with 8 bits for each.
using Ink = uint32_t;

constexpr Ink ink(int r, int g, int b, int a = 255) {
    return Ink(a) << 24 | Ink(b) << 16 | Ink(g) << 8 | Ink(r);
}

inline Ink ink(vec3 c, float opacity = 1) {
    vec3 q = glm::clamp(c, 0.f, 1.f) * 255.f;
    return ink(int(q.x), int(q.y), int(q.z), int(opacity * 255));
}

// A name in the picture. The engine only collects the names. The program draws them, because only the program
// knows its fonts and the place of the picture on the screen. See ui/labels.h.
struct Label {
    vec2 at; // pixels of the picture
    std::string text;
    Ink colour;
    float dy; // more distance downward, in pixels of the screen
};

// ---- How much work the picture is worth -----------------------------------------------------------
//
// The simulations of this program have no upper limit: a finer grid of air, more cells of life, more
// rocks in a cloud of dust all give a truer answer and all cost time. A fast machine should spend
// that time; a slow one must not, or the picture stops moving and the controls stop answering.
//
// So the program keeps a number, `level`, from 0 (least work) to 4 (most), and watches the frame
// rate. Below `floorFps` it takes a level away, above `easeFps` it puts one back, and it waits
// `kSettle` seconds between changes so that the two cannot fight each other. Everything that costs
// real time asks `level` what size to be. A person who would rather choose can turn `automatic` off
// and set the level by hand, or set it above what the machine can hold to see how far it bends.
struct Quality {
    bool automatic = true;  // lower the level when the frames come too slowly
    int level = 3;          // 0 least work, 4 most. 3 is what a machine of 2026 holds
    // The highest level that the automatic part may choose. Not 4: that level stops the picture for about
    // 12 seconds while it starts, and then it is too slow for many machines. The automatic part would go up
    // and down for ever. The user can still choose 4 by hand, or move this limit in the panel.
    int most = 3;
    double floorFps = 20;   // below this the level falls
    double easeFps = 48;    // above this it may rise again
    double seen = 60;       // the frame rate as the test sees it, smoothed
    double changed = 0;     // when the level last moved, in real seconds
    int lowered = 0;        // how many times it has fallen since the program started

    static constexpr double kSettle = 2.5; // seconds to wait between changes

    // Scales a count or a size by the level. `at3` is the value at level 3, the usual one.
    // Each step down takes away about a third, thus level 0 costs about an eighth of level 3.
    double part() const {
        static const double k[5] = {.22, .38, .64, 1., 1.6};
        return k[std::clamp(level, 0, 4)];
    }
    int count(int at3) const { return std::max(1, int(at3 * part() + .5)); }

    // Reads the frame rate and moves the level. Call it once in each frame.
    void watch(double fps, double wall) {
        // A mean over about a second. One slow frame, from a file that loads, must not lower it.
        seen += (std::clamp(fps, 1., 1000.) - seen) * .08;
        if (!automatic || wall - changed < kSettle) return;
        if (seen < floorFps && level > 0) {
            --level;
            ++lowered;
            changed = wall;
        } else if (seen > easeFps && level < std::clamp(most, 0, 4)) {
            ++level;
            changed = wall;
        }
    }
};

struct Engine {
    Renderer &r;
    AtomData &atoms;
    Overlays ov;
    Quality quality;           // how much work the pictures and the models are worth
    double wall = 0;           // real time since the start of the program, s
    std::string focus;         // name of the object in the centre of the first picture. "" = the usual one
    std::vector<Label> labels; // the names of this picture

    Engine(Renderer &r_, AtomData &a) : r(r_), atoms(a) {}

    // Puts a name next to a 3D position.
    void label(const View &v, dvec3 p, const std::string &t, Ink colour, float dy = 0) {
        vec2 s;
        if (ov.labels && v.project(p, s)) labels.push_back({s, t, colour, dy});
    }
};
} // namespace qc
