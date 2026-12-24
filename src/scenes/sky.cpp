#include "sky.h"
#include <algorithm>

namespace qc {
static const int side = 1024, across = 4;     // pixels of one cube face, and its parts in one direction
static const int parts = 6 * across * across; // parts of the complete sky

// Is the sky still correct for this view? A movement of 0.5 pc is not visible.
static bool same(const MilkyWay::Look &a, const MilkyWay::Look &b) {
    return glm::distance(a.eye, b.eye) < .0005f && a.gyr == b.gyr && a.pattern == b.pattern &&
           a.arms == b.arms && a.toWorld == b.toWorld;
}

// Gives the textures back to the graphics card.
MilkyWay::~MilkyWay() {
    for (GLuint t : {now.tex, later.tex, halfTex})
        if (t) glDeleteTextures(1, &t);
    if (fbo) glDeleteFramebuffers(1, &fbo);
}

// Sends the position and the time to the shader. `part` is the area of the cube face that the next draw
// fills.
void MilkyWay::set(const Look &l, int face, vec4 part, float brightness) {
    volume.use();
    volume.set("uEye", l.eye);
    volume.set("uToWorld", l.toWorld);
    volume.set("uGyr", l.gyr);
    volume.set("uPattern", l.pattern);
    volume.set("uArm", l.arms);
    volume.set("uFace", face);
    volume.set("uTile", part);
    volume.set("uBright", brightness);
}

// Calculates one part of a sky.
void MilkyWay::tile(const Look &l, Cube &c, int number) {
    int face = number / (across * across), x = number % across, y = number / across % across,
        size = side / across;
    if (!c.tex) {
        glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &c.tex);
        glTextureStorage2D(c.tex, 1, GL_RGBA16F, side, side);
        glTextureParameteri(c.tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTextureParameteri(c.tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        for (GLenum s : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R})
            glTextureParameteri(c.tex, s, GL_CLAMP_TO_EDGE);
        glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS); // no lines at the edges of the cube
    }
    glNamedFramebufferTextureLayer(fbo, GL_COLOR_ATTACHMENT0, c.tex, 0, face);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(x * size, y * size, size, size);
    set(l, face, vec4(x, y, 1, 1) / float(across), 1);
}

// Draws the sky: from the cube map near the Sun, or with the full calculation when the camera flies.
void MilkyWay::draw(Renderer &r, const Look &look, float brightness, bool still) {
    if (!fbo) glCreateFramebuffers(1, &fbo);
    r.blend(0);
    if (still) {
        // The first time, calculate the complete sky. Later, calculate one part in each frame.
        if (!ready)
            for (int i = 0; i < parts; ++i) {
                tile(look, now, i);
                r.fullscreen();
            }
        if (!ready) now.look = look;
        ready = true;
        if (filled || !same(now.look, look)) {
            // Always complete a sky that was started, also when the camera moves. Then the picture follows
            // the camera with a delay of 1.6 seconds.
            if (!filled) later.look = look;
            tile(later.look, later, filled);
            r.fullscreen();
            if (++filled == parts) {
                std::swap(now, later);
                filled = 0;
            }
        }
    } else { // the camera flies through the galaxy: calculate each picture, with half the size
        if (w != r.w / 2 || h != r.h / 2) {
            w = r.w / 2;
            h = r.h / 2;
            if (halfTex) glDeleteTextures(1, &halfTex);
            glCreateTextures(GL_TEXTURE_2D, 1, &halfTex);
            glTextureStorage2D(halfTex, 1, GL_RGBA16F, w, h);
            glTextureParameteri(halfTex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(halfTex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(halfTex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, halfTex, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, w, h);
        set(look, -1, vec4(0, 0, 1, 1), brightness);
        r.fullscreen();
    }
    // Add the light to the picture.
    glBindFramebuffer(GL_FRAMEBUFFER, r.framebuffer());
    glViewport(0, 0, r.w, r.h);
    r.blend(2);
    if (still) {
        box.use();
        box.set("uBright", brightness);
        glBindTextureUnit(0, now.tex);
    } else {
        blit.use();
        glBindTextureUnit(0, halfTex);
    }
    r.fullscreen();
}
} // namespace qc
