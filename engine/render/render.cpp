#include "render.h"
#include <atomic>
#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#define STB_IMAGE_IMPLEMENTATION
#include "../../third_party/stb_image.h"
#define X(type, name) type name = nullptr;
QC_GL_FUNCTIONS(X)
#undef X

namespace qc {
// Asks the graphics driver for the address of each OpenGL function.
// Windows supplies only OpenGL 1.1 directly, thus each newer function needs this step.
bool loadGl(void *(*get)(const char *)) {
    bool ok = true;
#define X(type, name)                                                                                        \
    if (!(name = reinterpret_cast<type>(get(#name)))) {                                                      \
        printf("OpenGL function not found: %s\n", #name);                                                    \
        ok = false;                                                                                          \
    }
    QC_GL_FUNCTIONS(X)
#undef X
    return ok;
}

// ---------------------------------------------------------------- shaders
// All programs, so that the key F5 can load them again.
static std::vector<Shader *> &allShaders() {
    static std::vector<Shader *> v;
    return v;
}

static int shaderErrors = 0;

// How many shaders did not compile since the start. The tests need zero.
int Shader::errorCount() { return shaderErrors; }

static std::string
readShader(const std::string &name) { // "#include" is not a GLSL command, thus this function does it
    std::ifstream f(findPath("shaders/" + name));
    std::stringstream out;
    std::string l;
    if (!f) printf("Shader file not found: %s\n", name.c_str());
    while (std::getline(f, l)) {
        if (l.starts_with("#include")) {
            size_t a = l.find('"'), b = l.rfind('"');
            out << readShader(l.substr(a + 1, b - a - 1)) << "\n";
        } else
            out << l << "\n";
    }
    return out.str();
}

// A program with a vertex shader and a fragment shader.
Shader::Shader(std::string v, std::string f) : files{{GL_VERTEX_SHADER, v}, {GL_FRAGMENT_SHADER, f}} {
    reload();
    allShaders().push_back(this);
}

// A compute program.
Shader::Shader(std::string c) : files{{GL_COMPUTE_SHADER, c}} {
    reload();
    allShaders().push_back(this);
}

// Compiles and links the program again. If there is an error, the old program stays in use.
bool Shader::reload() {
    GLuint p = glCreateProgram();
    GLint ok = 1;
    char log[4096];
    std::vector<GLuint> parts;
    for (auto &[type, name] : files) {
        GLuint s = glCreateShader(type);
        std::string t = "#version 450 core\n" + readShader(name);
        const char *c = t.c_str();
        glShaderSource(s, 1, &c, nullptr);
        glCompileShader(s);
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            glGetShaderInfoLog(s, 4096, nullptr, log);
            printf("Shader error in %s:\n%s\n", name.c_str(), log);
            ++shaderErrors;
        }
        glAttachShader(p, s);
        parts.push_back(s);
    }
    glLinkProgram(p);
    for (GLuint s : parts) glDeleteShader(s);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        glGetProgramInfoLog(p, 4096, nullptr, log);
        printf("Link error (%s): %s\n", files.back().second.c_str(), log);
        ++shaderErrors;
        glDeleteProgram(p);
        return false;
    } // keep the old program
    if (id) glDeleteProgram(id);
    id = p;
    loc.clear();
    return true;
}

// Loads all shader files again. This lets you change a shader while the program runs.
bool Shader::reloadAll() {
    bool ok = true;
    for (auto *s : allShaders()) ok &= s->reload();
    return ok;
}

// Finds the address of a uniform. The map prevents a slow question to the driver in each frame.
int Shader::at(const char *n) {
    auto i = loc.find(n);
    if (i != loc.end()) return i->second;
    return loc[n] = glGetUniformLocation(id, n);
}

// ---------------------------------------------------------------- camera
void Camera::smooth(double dt) { // The distance changes on a logarithmic scale, because the scales go over
                                 // many powers of ten.
    wantDist = std::clamp(wantDist, minDist, maxDist);
    double k = 1 - std::exp(-dt * 10);
    dist *= std::exp(std::log(wantDist / dist) * k);
    dist = std::clamp(dist, minDist, maxDist);
}

// Calculates the camera axes and the projection matrix for one frame.
View makeView(const Camera &c, int w, int h, float n, float time) {
    View v{};
    dvec3 b = c.back();
    v.eye = c.eye();
    v.fwd = vec3(-b);
    v.right = glm::normalize(vec3(-sin(c.yaw), cos(c.yaw), 0));
    v.up = glm::cross(v.right, v.fwd);
    v.w = w;
    v.h = h;
    v.tanHalf = float(tan(c.fov / 2));
    v.near_ = n;
    v.time = time;
    mat4 view(1);
    for (int i = 0; i < 3; ++i) {
        view[i][0] = v.right[i];
        view[i][1] = v.up[i];
        view[i][2] = -v.fwd[i];
    }
    // "Reversed Z" projection with no far limit: depth = near / distance. With a float depth buffer this
    // keeps the precision from metres to billions of kilometres.
    mat4 p(0);
    p[0][0] = 1 / (v.tanHalf * v.aspect());
    p[1][1] = 1 / v.tanHalf;
    p[2][3] = -1;
    p[3][2] = n;
    v.viewProj = p * view;
    return v;
}

// 3D position -> pixel. It uses doubles for the difference, thus it is also correct for distant objects.
bool View::project(dvec3 p, vec2 &s) const {
    vec3 d = rel(p);
    float z = glm::dot(d, fwd);
    if (z <= 0) return false;
    s = {(glm::dot(d, right) / (z * tanHalf * aspect()) * .5f + .5f) * w,
         (.5f - glm::dot(d, up) / (z * tanHalf) * .5f) * h};
    return true;
}

// ---------------------------------------------------------------- textures
struct TextureCache::Item {
    std::string file;
    bool srgb, closed;
    void *data = nullptr;
    int w = 0, h = 0;
    bool wide = false; // a grey file with 16 bits for each pixel: a height map
    std::atomic<int> state{0};
    GLuint tex = 0;
    std::thread th;
}; // state: 0 loads, 1 ready for the GPU, 2 complete, 3 failed

// Returns the texture, or 0 while a background thread reads the file.
GLuint TextureCache::get(const std::string &f, bool srgb, bool closed) {
    if (f.empty()) return 0;
    auto i = items.find(f);
    if (i != items.end()) return i->second->tex;
    auto it = std::make_shared<Item>();
    it->file = f;
    it->srgb = srgb;
    it->closed = closed;
    items[f] = it;
    it->th = std::thread([it] {
        int c;
        // The large pictures come with the map pack. The small ones lie beside the other data.
        std::string p = findPath(it->file.starts_with("data/") ? it->file : "assets/textures/" + it->file);
        it->wide = stbi_is_16_bit(p.c_str());
        if (it->wide)
            it->data = stbi_load_16(p.c_str(), &it->w, &it->h, &c, 1);
        else
            it->data = stbi_load(p.c_str(), &it->w, &it->h, &c, 4);
        it->state = it->data ? 1 : 3;
    });
    return 0;
}

void TextureCache::pump() { // The OpenGL calls must be on the main thread. Do one texture in each frame to
                            // prevent a pause.
    for (auto &[n, i] : items) {
        if (i->state == 3 && i->th.joinable()) {
            i->th.join();
            printf("Texture not available: %s (run tools/fetch_data.py)\n", n.c_str());
            ++missing;
        }
        if (i->state != 1) continue;
        i->th.join();
        glCreateTextures(GL_TEXTURE_2D, 1, &i->tex);
        int lv = 1;
        while ((std::max(i->w, i->h) >> lv) > 0) ++lv;
        glTextureStorage2D(i->tex, lv, i->wide ? GL_R16 : i->srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, i->w, i->h);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 2); // the rows of a 16-bit map can have any even length
        glTextureSubImage2D(i->tex, 0, 0, 0, i->w, i->h, i->wide ? GL_RED : GL_RGBA,
                            i->wide ? GL_UNSIGNED_SHORT : GL_UNSIGNED_BYTE, i->data);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glGenerateTextureMipmap(i->tex);
        glTextureParameteri(i->tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTextureParameteri(i->tex, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTextureParameteri(i->tex, GL_TEXTURE_WRAP_T, i->closed ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        glTextureParameterf(i->tex, GL_TEXTURE_MAX_ANISOTROPY, 16);
        stbi_image_free(i->data);
        i->data = nullptr;
        i->state = 2;
        return;
    }
}

// True when no file is in work.
bool TextureCache::idle() const {
    for (auto &[n, i] : items)
        if (i->state < 2) return false;
    return true;
}

// Waits for all files. Only the screenshot mode uses this.
void TextureCache::waitAll() {
    while (!idle()) {
        pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

TextureCache::~TextureCache() {
    for (auto &[n, i] : items)
        if (i->th.joinable()) i->th.join();
}

// ---------------------------------------------------------------- meshes
// Describes the layout of the vertex data. The buffer itself comes later, in upload().
Mesh::Mesh(size_t st, std::vector<Attribute> at, int dv) : stride(st), divisor(dv) {
    glCreateVertexArrays(1, &vao);
    glCreateBuffers(1, &vbo);
    glVertexArrayVertexBuffer(vao, 0, vbo, 0, GLsizei(st));
    glVertexArrayBindingDivisor(vao, 0, dv);
    for (GLuint i = 0; i < at.size(); ++i) {
        glEnableVertexArrayAttrib(vao, i);
        glVertexArrayAttribFormat(vao, i, at[i].count, GL_FLOAT, GL_FALSE, GLuint(at[i].offset));
        glVertexArrayAttribBinding(vao, i, 0);
    }
}

Mesh::~Mesh() { glDeleteBuffers(1, &vbo); }

// Copies the data to the GPU. The buffer only grows, thus most frames need no new memory.
void Mesh::upload(const void *d, size_t n, bool dyn) {
    count = n;
    if (!n) return;
    if (n > capacity) {
        capacity = dyn ? n * 3 / 2 : n;
        glNamedBufferData(vbo, capacity * stride, nullptr, dyn ? GL_STREAM_DRAW : GL_STATIC_DRAW);
    }
    glNamedBufferSubData(vbo, 0, n * stride, d);
}

// With a divisor, the GPU draws one small shape (4 corners) for each element of the buffer.
void Mesh::draw(GLenum mode, int verts) const {
    if (!count) return;
    glBindVertexArray(vao);
    if (divisor)
        glDrawArraysInstanced(mode, 0, verts, GLsizei(count));
    else
        glDrawArrays(mode, 0, GLsizei(count));
}

// ---------------------------------------------------------------- renderer
struct FrameData {
    mat4 viewProj;
    vec4 res, right, up, fwd, extra;
}; // must agree with common.glsl

#define OFF(T, m) offsetof(T, m)

// Sets the reversed depth range: 1 is near and 0 is infinitely far away.
Renderer::Renderer()
    : sphereM(sizeof(SphereInstance),
              {{4, 0}, {4, OFF(SphereInstance, colour)}, {2, OFF(SphereInstance, glow)}}, 1),
      cylinderM(sizeof(CylinderInstance), {{4, 0}, {4, 16}, {4, 32}, {4, 48}}, 1),
      lineM(sizeof(LineInstance), {{4, 0}, {4, 16}, {4, 32}, {4, 48}}, 1),
      pointM(sizeof(PointInstance), {{4, 0}, {4, 16}}, 1) {
    glCreateBuffers(1, &ubo);
    glNamedBufferData(ubo, sizeof(FrameData), nullptr, GL_DYNAMIC_DRAW);
    glCreateVertexArrays(1, &empty);
    glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
    glDepthFunc(GL_GEQUAL);
    glClearDepth(0);
    glEnable(GL_PROGRAM_POINT_SIZE);
}

// Makes one texture and attaches it to a framebuffer.
static GLuint makeTex(int w, int h, GLenum f, GLuint fbo, GLenum at) {
    GLuint t;
    glCreateTextures(GL_TEXTURE_2D, 1, &t);
    glTextureStorage2D(t, 1, f, w, h);
    GLint flt = f == GL_DEPTH_COMPONENT32F ? GL_NEAREST : GL_LINEAR;
    glTextureParameteri(t, GL_TEXTURE_MIN_FILTER, flt);
    glTextureParameteri(t, GL_TEXTURE_MAG_FILTER, flt);
    glTextureParameteri(t, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(t, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glNamedFramebufferTexture(fbo, at, t, 0);
    return t;
}

// Makes all image buffers again when the window size changes.
// The scene uses 16-bit floats, because the Sun is thousands of times brighter than a planet at night.
void Renderer::resize(int nw, int nh) {
    if (nw == w && nh == h) return;
    for (GLuint t : {sceneTex, depthTex, ldrTex, aoTex, copyTex, copyDepth})
        if (t) glDeleteTextures(1, &t);
    copyTex = copyDepth = 0;
    for (GLuint f : {fbo, ldrFbo, aoFbo})
        if (f) glDeleteFramebuffers(1, &f);
    for (auto &m : mips) {
        glDeleteTextures(1, &m.tex);
        glDeleteFramebuffers(1, &m.fbo);
    }
    mips.clear();
    w = nw;
    h = nh;
    glCreateFramebuffers(1, &fbo);
    sceneTex = makeTex(w, h, GL_RGBA16F, fbo, GL_COLOR_ATTACHMENT0);
    depthTex = makeTex(w, h, GL_DEPTH_COMPONENT32F, fbo, GL_DEPTH_ATTACHMENT);
    glCreateFramebuffers(1, &ldrFbo);
    ldrTex = makeTex(w, h, GL_RGBA8, ldrFbo, GL_COLOR_ATTACHMENT0);
    glCreateFramebuffers(1, &aoFbo);
    aoTex = makeTex(w, h, GL_R8, aoFbo, GL_COLOR_ATTACHMENT0);
    for (int i = 0, x = w / 2, y = h / 2; i < 7 && x > 4 && y > 4; ++i, x /= 2, y /= 2) {
        Mip m;
        m.w = x;
        m.h = y;
        glCreateFramebuffers(1, &m.fbo);
        m.tex = makeTex(x, y, GL_R11F_G11F_B10F, m.fbo, GL_COLOR_ATTACHMENT0);
        mips.push_back(m);
    }
}

// Copies the camera data to the buffer that all shaders read.
void Renderer::uploadFrame(const View &v) {
    FrameData f{v.viewProj,       {v.w, v.h, v.tanHalf, v.time},
                vec4(v.right, 0), vec4(v.up, 0),
                vec4(v.fwd, 0),   {v.near_, 0, 0, 0}};
    glNamedBufferSubData(ubo, 0, sizeof f, &f);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, ubo);
}

// Starts a frame: selects the HDR image and deletes the old picture.
void Renderer::begin(const View &v, vec3 c) {
    view = v;
    uploadFrame(v);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, w, h);
    glDepthMask(1);
    glEnable(GL_DEPTH_TEST);
    glClearColor(c.x, c.y, c.z, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

// Selects how a new pixel mixes with the old pixel.
void Renderer::blend(int m) {
    if (!m) {
        glDisable(GL_BLEND);
        return;
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, m == 1 ? GL_ONE_MINUS_SRC_ALPHA : GL_ONE);
}

void Renderer::copyPicture() {
    if (!copyTex) { // only a few scenes need the copy, thus the first call makes the textures
        glCreateTextures(GL_TEXTURE_2D, 1, &copyTex);
        glTextureStorage2D(copyTex, 1, GL_RGBA16F, w, h);
        glCreateTextures(GL_TEXTURE_2D, 1, &copyDepth);
        glTextureStorage2D(copyDepth, 1, GL_DEPTH_COMPONENT32F, w, h);
        for (GLuint t : {copyTex, copyDepth}) {
            GLint f = t == copyTex ? GL_LINEAR : GL_NEAREST; // a mean value of two depths has no meaning
            glTextureParameteri(t, GL_TEXTURE_MIN_FILTER, f);
            glTextureParameteri(t, GL_TEXTURE_MAG_FILTER, f);
            glTextureParameteri(t, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(t, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
    }
    glCopyImageSubData(sceneTex, GL_TEXTURE_2D, 0, 0, 0, 0, copyTex, GL_TEXTURE_2D, 0, 0, 0, 0, w, h, 1);
    glCopyImageSubData(depthTex, GL_TEXTURE_2D, 0, 0, 0, 0, copyDepth, GL_TEXTURE_2D, 0, 0, 0, 0, w, h, 1);
}

// Draws one large triangle that covers the screen. The vertex shader makes its corners.
void Renderer::fullscreen() {
    glBindVertexArray(empty);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

// Draws all collected shapes. Solid shapes write depth. Lines, transparent spheres and light points
// only test depth.
void Renderer::flush() {
    blend(0);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(1);
    // Solid spheres first. Transparent spheres must come later, from far to near, because the order matters
    // for blending.
    auto mid = std::stable_partition(spheres.begin(), spheres.end(),
                                     [](const SphereInstance &s) { return s.colour.a > .999f; });
    std::sort(mid, spheres.end(),
              [](auto &a, auto &b) { return glm::dot(a.pos, a.pos) > glm::dot(b.pos, b.pos); });
    size_t solid = mid - spheres.begin();
    if (solid) {
        sphereM.upload(spheres.data(), solid);
        sphere.use();
        sphere.set("uBlend", 0);
        sphereM.draw(GL_TRIANGLE_STRIP);
    }
    if (!cylinders.empty()) {
        cylinderM.upload(cylinders.data(), cylinders.size());
        cylinder.use();
        cylinderM.draw(GL_TRIANGLE_STRIP);
    }
    glDepthMask(0);
    blend(1);
    if (!lines.empty()) {
        lineM.upload(lines.data(), lines.size());
        lineS.use();
        lineM.draw(GL_TRIANGLE_STRIP);
    }
    if (solid < spheres.size()) {
        blend(1);
        glDepthMask(0);
        sphereM.upload(spheres.data() + solid, spheres.size() - solid);
        sphere.use();
        sphere.set("uBlend", 1);
        sphereM.draw(GL_TRIANGLE_STRIP);
    }
    blend(2);
    if (!points.empty()) {
        pointM.upload(points.data(), points.size());
        point.use();
        pointM.draw(GL_TRIANGLE_STRIP);
    }
    blend(0);
    glDepthMask(1);
    spheres.clear();
    cylinders.clear();
    lines.clear();
    points.clear();
}

// Changes the HDR image into the final picture: ambient occlusion, bloom, tone curve, smooth edges.
void Renderer::finish(int ow, int oh, GLuint target) {
    glDisable(GL_DEPTH_TEST);
    blend(0);
    if (ao > 0) {
        glBindFramebuffer(GL_FRAMEBUFFER, aoFbo);
        glViewport(0, 0, w, h);
        aoS.use();
        aoS.set("uRadius", aoRadius);
        glBindTextureUnit(0, depthTex);
        fullscreen();
    }
    // Bloom: make the image smaller 7 times, then add the levels together. Bright objects get a wide soft
    // glow.
    GLuint src = sceneTex;
    down.use();
    for (size_t i = 0; i < mips.size(); ++i) {
        glBindFramebuffer(GL_FRAMEBUFFER, mips[i].fbo);
        glViewport(0, 0, mips[i].w, mips[i].h);
        down.set("uFirst", i == 0);
        glBindTextureUnit(0, src);
        fullscreen();
        src = mips[i].tex;
    }
    blend(2);
    upS.use();
    for (int i = int(mips.size()) - 2; i >= 0; --i) {
        glBindFramebuffer(GL_FRAMEBUFFER, mips[i].fbo);
        glViewport(0, 0, mips[i].w, mips[i].h);
        glBindTextureUnit(0, mips[i + 1].tex);
        fullscreen();
    }
    blend(0);
    glBindFramebuffer(GL_FRAMEBUFFER, ldrFbo);
    glViewport(0, 0, w, h);
    tone.use();
    tone.set("uExposure", exposure);
    tone.set("uBloom", mips.empty() ? 0.f : bloom);
    tone.set("uAo", ao);
    tone.set("uVignette", vignette);
    tone.set("uContrast", contrast);
    tone.set("uSaturation", saturation);
    glBindTextureUnit(0, sceneTex);
    glBindTextureUnit(1, mips.empty() ? sceneTex : mips[0].tex);
    glBindTextureUnit(2, aoTex);
    fullscreen();
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, ow, oh);
    fx.use();
    fx.set("uOn", int(fxaa));
    glBindTextureUnit(0, ldrTex);
    fullscreen();
}

vec3 blackbodyColour(double T) { // Fit of the Planck spectrum with the CIE colour curves (Tanner Helland),
                                 // changed to linear RGB
    double t = std::clamp(T, 1000., 40000.) / 100, r, g, b;
    r = t <= 66 ? 255 : 329.7 * std::pow(t - 60, -.1332);
    g = t <= 66 ? 99.47 * std::log(t) - 161.12 : 288.12 * std::pow(t - 60, -.0755);
    b = t >= 66 ? 255 : t <= 19 ? 0 : 138.52 * std::log(t - 10) - 305.04;
    dvec3 c = glm::clamp(dvec3(r, g, b) / 255., 0., 1.);
    return vec3(glm::pow(c, dvec3(2.2)));
}

// Linear mix between five colours.
vec3 heat(float t) {
    t = glm::clamp(t, 0.f, 1.f);
    vec3 c[] = {{.05f, .1f, .6f}, {.05f, .6f, .9f}, {.4f, .95f, .4f}, {1, .8f, .15f}, {1, .15f, .08f}};
    float x = t * 3.999f;
    int i = int(x);
    return glm::mix(c[i], c[i + 1], x - i);
}
} // namespace qc
