// The services that all parts of the engine share: the renderer, the data tables, the overlays and the names
// in the picture. A program makes one object of this type and gives it to all spaces.
//
// The engine draws no menus. It also does not know which program uses it: the game in the folder "game" and
// the editor in the folder "editor" both use the same engine.
#pragma once
#include <algorithm>
#include "../core/constants.h"
#include "../core/quality.h"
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

struct Engine {
    Renderer &r;
    AtomData &atoms;
    Overlays ov;
    Quality quality;           // how much work the pictures and the models are worth
    double wall = 0;           // real time since the start of the program, s
    std::string focus;         // name of the object in the centre of the first picture. "" = the usual one
    std::vector<Label> labels; // the names of this picture

    Engine(Renderer &r_, AtomData &a) : r(r_), atoms(a) {}

    // The radius of an object in pixels of the window. View::pixels() counts the pixels of the picture, and
    // a low level of the quality has fewer of them. Use this one for all that a person sees: the size from
    // which something appears, or the place of a name. Then the level changes only the sharpness.
    float onScreen(const View &v, double radius, double distance) const {
        return v.pixels(radius, distance) / r.renderScale;
    }

    // Puts a name next to a 3D position.
    void label(const View &v, dvec3 p, const std::string &t, Ink colour, float dy = 0) {
        vec2 s;
        if (ov.labels && v.project(p, s)) labels.push_back({s, t, colour, dy});
    }
};
} // namespace qc
