// The picture of the flat Earth: the disc with its map and its wall of ice, and the fall of the disc.
// The physics is in engine/physics/flatearth.h.
#pragma once
#include "../physics/flatearth.h"
#include "render.h"

namespace qc {
class FlatDisc {
public:
    struct Look {
        vec3 centre{0}; // place relative to the camera, km
        mat3 axes{1};   // from the axes of the disc to the axes of the scene
        vec3 sun{1, 0, 0}, sunColour{1};
        float fill = 0; // light from all directions
        bool clouds = true;
        float seconds = 0; // real time, it moves the lava a little
    };

    FlatDisc();
    ~FlatDisc();
    FlatDisc(const FlatDisc &) = delete;
    FlatDisc &operator=(const FlatDisc &) = delete;

    // Brings the state at this time of the fall to the graphics card. It does nothing when the time is the
    // same.
    void show(const LiveFall &fall, double time);
    void draw(Renderer &r, const Look &l);

    void forget() { shown = -1; } // the next show() makes a new picture in every case

    const DiscFrame &now() const { return moment.now; }

    double reach() const; // from the middle to the farthest corner of the body, km

private:
    DiscMoment moment;
    DiscField field;
    double shown = -1;
    std::vector<uint8_t> metal;
    Shader s{"planet.vert", "flat.frag"}, rock{"debris.vert", "debris.frag"};
    Mesh pieces{48, {{4, 0}, {4, 16}, {4, 32}}, 1};
    GLuint way = 0, matter = 0, vao = 0;
    double size = .3;
};
} // namespace qc
