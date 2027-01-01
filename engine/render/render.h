// The render toolbox: camera, shaders, textures, simple shapes and the final image steps.
#pragma once
#include "gl.h"
#include "../core/util.h"
#include <map>
#include <memory>
#include <glm/gtc/quaternion.hpp>

namespace qc {
using glm::dvec2;
using glm::mat3;
using glm::mat4;
using glm::vec2;

class Shader { // One GPU program. The files are in the folder "shaders".
public:
    Shader(std::string vert, std::string frag);
    explicit Shader(std::string compute);
    bool reload();

    void use() const { glUseProgram(id); }

    void set(const char *n, int v) { glProgramUniform1i(id, at(n), v); }

    void set(const char *n, float v) { glProgramUniform1f(id, at(n), v); }

    void set(const char *n, vec2 v) { glProgramUniform2f(id, at(n), v.x, v.y); }

    void set(const char *n, glm::ivec2 v) { glProgramUniform2i(id, at(n), v.x, v.y); }

    void set(const char *n, vec3 v) { glProgramUniform3f(id, at(n), v.x, v.y, v.z); }

    void set(const char *n, vec4 v) { glProgramUniform4f(id, at(n), v.x, v.y, v.z, v.w); }

    void set(const char *n, const vec4 *v, int c) { glProgramUniform4fv(id, at(n), c, &v[0].x); }

    void set(const char *n, const mat3 &m) { glProgramUniformMatrix3fv(id, at(n), 1, 0, &m[0].x); }

    static bool reloadAll();
    static int errorCount();

private:
    int at(const char *n);
    GLuint id = 0;
    std::vector<std::pair<GLenum, std::string>> files;
    std::map<std::string, int> loc;
};

// A camera that turns around a target. All positions are doubles in the units of the scene. The GPU
// gets only positions relative to the camera. Floats have 7 digits, which is not sufficient for
// "1 m on Pluto", but it is sufficient for distances from the camera.
struct Camera {
    dvec3 target{0};
    double yaw = .6, pitch = .35, dist = 10, minDist = .1, maxDist = 1e4, wantDist = 10;
    double fov = 45 * 3.14159265358979 / 180;

    dvec3 back() const { return {cos(pitch) * cos(yaw), cos(pitch) * sin(yaw), sin(pitch)}; }

    dvec3 eye() const { return target + back() * dist; }

    void setDist(double d) { dist = wantDist = d; }

    void smooth(double dt);
};

struct View { // The data of one frame
    dvec3 eye;
    vec3 right, up, fwd;
    mat4 viewProj;
    int w, h;
    float tanHalf, near_, time;

    float aspect() const { return float(w) / h; }

    vec3 rel(dvec3 p) const { return vec3(p - eye); }

    bool project(dvec3 p, vec2 &screen) const; // pixels; false when the point is behind the camera

    float pixels(double radius, double distance) const { return float(radius / distance / tanHalf * h * .5); }
};

View makeView(const Camera &c, int w, int h, float nearPlane, float time);

GLuint loadTexture(const std::string &path, bool srgb); // 0 when the file is not available

class TextureCache { // Reads image files on background threads, because an 8K image needs about 0.5 s
public:
    ~TextureCache();
    GLuint get(const std::string &file, bool srgb = true, bool closed = false);
    void pump();
    bool idle() const;
    void waitAll();
    int missing = 0; // number of files that the program asked for, but that do not exist

private:
    struct Item;
    std::map<std::string, std::shared_ptr<Item>> items;
};

struct Attribute {
    int count;
    size_t offset;
}; // a float vector in the vertex data

class Mesh { // A vertex buffer. With divisor 1, each element is one instance (one object).
public:
    Mesh(size_t stride, std::vector<Attribute> attributes, int divisor);
    ~Mesh();
    void upload(const void *data, size_t count, bool dynamic = true);
    void draw(GLenum mode, int vertices = 4) const;
    size_t count = 0;
    GLuint vao = 0, vbo = 0;
    size_t capacity = 0, stride;
    int divisor;
};

struct SphereInstance {
    vec3 pos;
    float radius;
    vec4 colour;
    float glow = 0, metal = 0;
}; // colour.a = opacity

struct CylinderInstance {
    vec3 a;
    float radius;
    vec3 b;
    float glow;
    vec4 colA, colB;
};

struct LineInstance {
    vec3 a;
    float width;
    vec3 b;
    float pad;
    vec4 colA, colB;
};

struct PointInstance {
    vec3 pos;
    float size;
    vec4 colour;
}; // size in pixels, additive light

class Renderer {
public:
    Renderer();
    void begin(const View &v, vec3 clear);
    void uploadFrame(const View &v);
    void finish(int outW, int outH, GLuint target); // SSAO, bloom, tone map, anti-alias
    void fullscreen();
    void resize(int w, int h);

    GLuint framebuffer() const { return fbo; }

    std::vector<SphereInstance> spheres;
    std::vector<CylinderInstance> cylinders;
    std::vector<LineInstance> lines;
    std::vector<PointInstance> points;

    // `width` is in pixels of the window. A less sharp picture has fewer pixels, thus the line gets fewer of
    // them too.
    void line(vec3 a, vec3 b, vec4 ca, vec4 cb, float width = 1.5f) {
        lines.push_back({a, width * renderScale, b, 0, ca, cb});
    }

    void flush();         // draws the four lists above and makes them empty
    void blend(int mode); // 0 off, 1 alpha (premultiplied), 2 additive
    // Copies the picture as it is now. A shader cannot read the picture that it writes. Thus effects that
    // change the picture, for example the bent light near a black hole, read the copy.
    void copyPicture();
    float exposure = 1, bloom = .08f, ao = 0, aoRadius = 1, vignette = .25f;
    // Contrast 1 = the normal film curve. Higher values make dark areas darker and bright areas brighter.
    float contrast = 1, saturation = 1;
    bool fxaa = true;
    TextureCache textures;
    // The pixels of the picture for each pixel of the window. The program sets it before each picture. A low
    // level of the quality draws fewer pixels, see core/quality.h.
    float renderScale = 1;
    int w = 0, h = 0;
    GLuint sceneTex = 0, depthTex = 0;
    GLuint copyTex = 0, copyDepth = 0; // see copyPicture()

private:
    GLuint fbo = 0, ldrFbo = 0, ldrTex = 0, aoFbo = 0, aoTex = 0, ubo = 0, empty = 0;

    struct Mip {
        GLuint fbo, tex;
        int w, h;
    };

    std::vector<Mip> mips;
    View view{};
    Shader sphere{"sphere.vert", "sphere.frag"}, cylinder{"cylinder.vert", "cylinder.frag"},
        lineS{"line.vert", "line.frag"}, point{"point.vert", "point.frag"}, down{"full.vert", "down.frag"},
        upS{"full.vert", "up.frag"}, tone{"full.vert", "tone.frag"}, fx{"full.vert", "fxaa.frag"},
        aoS{"full.vert", "ssao.frag"};
    Mesh sphereM, cylinderM, lineM, pointM;
};

vec3 blackbodyColour(double kelvin); // linear RGB, largest channel = 1
vec3 heat(float t);                  // colour scale blue > cyan > yellow > red for t = 0..1
} // namespace qc
