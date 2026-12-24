// The sky behind the planets: the glow of the Milky Way.
#pragma once
#include "../gfx/render.h"

namespace qc {
// Draws the light of the stars that are too weak to draw one by one, and the dust that hides them. The shader
// adds the light along each view ray through a model of the galaxy. This needs about 12 ms for each picture.
// Near the Sun the sky is always the same. Thus this class calculates it once for all directions, and stores
// it in a cube map (six square pictures). To read the cube map needs only 0.1 ms.
class MilkyWay {
public:
    struct Look {
        vec3 eye{-8.178f, 0, .0208f}; // position in the galaxy in kpc. The start value is the Sun
        mat3 toWorld{1};              // from the axes of the galaxy to the axes of the scene
        float gyr = 0;                // time in thousands of millions of years
        float pattern = 0;            // speed of the spiral arms in radians for each unit of `gyr`
        float arms = 1;               // strength of the spiral arms
    };

    ~MilkyWay();
    // `still`: the camera does not move through the galaxy, thus the stored sky is correct.
    void draw(Renderer &r, const Look &look, float brightness, bool still);

    GLuint cube() const { return now.tex; } // the stored sky, for shaders that bend the light

private:
    struct Cube { // one complete sky
        GLuint tex = 0;
        Look look;
    };

    void set(const Look &l, int face, vec4 tile, float brightness);
    void tile(const Look &l, Cube &c, int number); // prepares the drawing of a small part of a sky
    Shader volume{"full.vert", "galaxyvol.frag"}, box{"full.vert", "skybox.frag"},
        blit{"full.vert", "blit.frag"};
    // The program shows `now` while it slowly fills `later`. Thus the picture never stops.
    Cube now, later;
    int filled = 0; // number of complete parts in `later`
    bool ready = false;
    GLuint fbo = 0, halfTex = 0; // for the direct way: a picture with half the size of the screen
    int w = 0, h = 0;
};
} // namespace qc
