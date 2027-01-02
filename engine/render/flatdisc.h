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
    // same. A thread of its own makes the grid, and the picture never waits for it: until the new grid is
    // ready, the old one stays. Only the first grid after forget() comes at once.
    void show(const LiveFall &fall, double time);

    bool late() const { return shown != wanted; } // the grid does not yet show the last time of show()

    void draw(Renderer &r, const Look &l);

    void forget(); // the next show() makes a new picture in every case

    const DiscFrame &now() const { return front.moment.now; }

    double reach() const; // from the middle to the farthest corner of the body, km

private:
    // A small rock of the matter that flies alone, as debris.vert reads it
    struct Rock {
        vec4 pos, look, more; // place and radius; colour and temperature; form
    };

    // One state of the matter and its grid
    struct Grid {
        DiscMoment moment;
        DiscField field;
        std::vector<uint16_t> matter; // DiscField::matter with 16 bits for each number, for the graphics card
        std::vector<Rock> rocks;      // their places are in the axes of the disc, km
    };

    void build(Grid &g) const; // from the moment to the grid
    void upload();             // brings `front` to the graphics card
    void work();               // the thread

    Grid front, back;               // the picture uses the first one, and the thread fills the second one
    double shown = -1, wanted = -1; // times of the fall, s. -1: no picture
    double building = -1;           // the time that the thread works on
    // How fast the body turns in the picture, radians for each second of the fall
    double spin = 0;
    std::vector<vec3> first;    // the first place of each piece
    std::vector<uint8_t> metal; // 1 for a piece of iron
    // The thread sleeps until `job` is true. It sets `done` when the grid is ready.
    std::mutex m;
    std::condition_variable wake;
    bool job = false, done = false, quit = false; // the mutex protects them
    std::thread thread;
    Shader s{"planet.vert", "flat.frag"}, rock{"debris.vert", "debris.frag"};
    Mesh pieces{48, {{4, 0}, {4, 16}, {4, 32}}, 1};
    GLuint way = 0, matter = 0, empty = 0, vao = 0;
    double size = .3;
    std::vector<Rock> near; // the rocks relative to the camera
};
} // namespace qc
