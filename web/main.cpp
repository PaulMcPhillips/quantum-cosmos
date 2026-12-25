// Quantum Cosmos in a browser: the real solar system, with the same physics as the Windows program.
//
// STOPPED, December 2026. The browser version is no longer published: it showed the solar system only,
// it ran slowly, and a browser cannot show the other eight scenes, because it has no compute shaders.
// This file is kept so that the work is not lost. Nothing else in the project includes it, and no test
// builds it. It is at the state of December 2026: it has the weather of the planets, but not the life
// of the worm or the rebuild as a person.
//
// What is the same: the data files (JPL states for 1 January 2025), the N-body integrator with the
// correction of general relativity, and the analytic orbits of the moons. The library qc_physics compiles
// to WebAssembly without a change.
//
// What is new: the pictures. A browser gives WebGL2, which is OpenGL ES 3.0. It has no compute shaders,
// no direct state access and no 64-bit numbers on the GPU. Thus this file holds a small renderer of its
// own: spheres, lines and points, with the positions of the camera in double precision on the CPU.
//
// Two tricks keep the picture correct over 10 orders of magnitude:
//   1. Every position goes to the GPU relative to the camera and divided by the camera distance. Floats
//      then hold 7 digits where the eye needs them.
//   2. The depth test is off. The bodies are convex and never cut each other, thus back-face culling and
//      a sort from far to near give the right picture without a depth buffer.
#include "engine/core/constants.h"
#include "engine/core/util.h"
#include "engine/physics/orbit.h"
#include "engine/physics/solar.h"
#include "engine/physics/weather.h"

#include <GLES3/gl3.h>
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp> // lookAt and perspective
#include <emscripten.h>
#include <emscripten/html5.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace qc;
using glm::dvec3;
using glm::mat4;
using glm::vec3;

// ---------------------------------------------------------------------------------------------------
// Small OpenGL ES helpers
// ---------------------------------------------------------------------------------------------------

// Translates one shader and reports the first error to the console of the browser.
static GLuint compile(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        printf("shader error: %s\n", log);
    }
    return s;
}

// One GPU program, with the places of its uniforms.
struct Program {
    GLuint id = 0;

    void make(const char *vert, const char *frag) {
        GLuint v = compile(GL_VERTEX_SHADER, vert), f = compile(GL_FRAGMENT_SHADER, frag);
        id = glCreateProgram();
        glAttachShader(id, v);
        glAttachShader(id, f);
        glLinkProgram(id);
        glDeleteShader(v);
        glDeleteShader(f);
    }

    void use() const { glUseProgram(id); }

    GLint at(const char *n) const { return glGetUniformLocation(id, n); }

    void set(const char *n, float x) const { glUniform1f(at(n), x); }

    void set(const char *n, const vec3 &v) const { glUniform3f(at(n), v.x, v.y, v.z); }

    void set(const char *n, const mat4 &m) const { glUniformMatrix4fv(at(n), 1, GL_FALSE, &m[0][0]); }
};

// The shaders. GLSL ES needs the version line and a precision for each float type.
static const char *sphereVert = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;          // a point of the unit sphere
uniform mat4 uViewProj;
uniform vec3 uCentre;                       // the body, relative to the camera, in camera distances
uniform float uRadius;                      // its radius in the same units
uniform mat3 uSpin;                         // how the body stands at this date
out vec3 vNormal;
out vec3 vWorld;
out vec3 vBody;                             // the same point in the axes of the body, for the maps
void main() {
    vec3 n = uSpin * aPos;
    vWorld = uCentre + n * uRadius;
    vNormal = n;
    vBody = aPos;
    gl_Position = uViewProj * vec4(vWorld, 1.0);
})";

static const char *sphereFrag = R"(#version 300 es
precision highp float;
in vec3 vNormal;
in vec3 vWorld;
in vec3 vBody;
uniform vec3 uSun;                          // the Sun, relative to the camera
uniform vec3 uColour;
uniform float uGlow;                        // 1 for the Sun: it makes its own light
uniform float uAir;                         // strength of an atmosphere at the edge
// The map that the weather model made (engine/physics/weather.h). uSim: 0 = none, 1 = cloud on a
// planet, 2 = the vortices of a planet with bands, 3 = the plasma of a star. uMix grows from 0 to 1
// while the camera comes near, thus the surface does not change suddenly.
uniform sampler2D uMap;
uniform float uSim, uMix;
out vec4 frag;
void main() {
    vec3 n = normalize(vNormal);
    vec3 toSun = normalize(uSun - vWorld);
    float day = max(dot(n, toSun), 0.0);
    // A soft border between day and night, as on a real planet with air.
    float light = smoothstep(-0.06, 0.25, dot(n, toSun));
    vec3 c = uColour * (0.025 + 0.975 * light * (0.35 + 0.65 * day));
    // The edge of the disc catches light from the side: the air glows there.
    vec3 toEye = normalize(-vWorld);
    float rim = pow(1.0 - max(dot(n, toEye), 0.0), 3.0) * light;
    c += uColour * rim * uAir;
    c = mix(c, uColour, uGlow);
    if (uSim > 0.5) {
        // The place on the map. Longitude goes around, latitude from the north pole downward: the same
        // rule as the model uses, thus cell (i, j) of the model lies below point (i, j) of the picture.
        vec2 uv = vec2(atan(vBody.y, vBody.x) / 6.2831853 + 0.5,
                       0.5 - asin(clamp(vBody.z, -1.0, 1.0)) / 3.1415927);
        vec2 m = texture(uMap, uv).rg;
        if (uSim < 1.5) {
            // Cloud. It is white and it only shows where the star shines on it.
            float cl = smoothstep(0.06, 0.78, m.r) * uMix;
            c = mix(c, vec3(0.93, 0.95, 1.0) * light * (0.45 + 0.55 * day), cl * 0.85);
        } else if (uSim < 2.5) {
            // A planet with bands. The model gives the difference to the mean of the circle of latitude.
            c *= 1.0 + 0.45 * (m.r - 0.5) * 2.0 * uMix;
        } else {
            // The plasma of a star: hot cells and cool spots. The brightness follows T^4, and a spot is
            // about 30 % cooler than the gas around it.
            float warm = 1.0 + 0.08 * (m.r - 0.5) * 2.0 - (m.g > 0.5 ? 0.60 : 0.20) * (m.g - 0.5) * 2.0;
            c *= mix(1.0, pow(warm, 4.0), uMix);
        }
    }
    frag = vec4(c, 1.0);
})";

static const char *lineVert = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aPos;
uniform mat4 uViewProj;
void main() { gl_Position = uViewProj * vec4(aPos, 1.0); })";

static const char *lineFrag = R"(#version 300 es
precision highp float;
uniform vec4 uColour;
out vec4 frag;
void main() { frag = uColour; })";

static const char *starVert = R"(#version 300 es
precision highp float;
layout(location = 0) in vec3 aDir;          // direction to the star
layout(location = 1) in vec4 aColour;       // colour and brightness
uniform mat4 uViewProj;
uniform float uSize;
out vec4 vColour;
void main() {
    vColour = aColour;
    gl_Position = uViewProj * vec4(aDir, 1.0);
    gl_PointSize = aColour.a * uSize;
})";

static const char *starFrag = R"(#version 300 es
precision highp float;
in vec4 vColour;
out vec4 frag;
void main() {
    // A round point with a soft edge, not a square.
    vec2 d = gl_PointCoord - vec2(0.5);
    float r = length(d) * 2.0;
    float a = clamp(1.0 - r * r, 0.0, 1.0);
    frag = vec4(vColour.rgb * a, 1.0);
})";

// A mesh with its own buffer. The browser version needs only triangles and lines.
struct Mesh {
    GLuint vao = 0, vbo = 0, ebo = 0;
    int count = 0;

    // Makes the unit sphere: rings from pole to pole, sectors around.
    void sphere(int rings, int sectors) {
        std::vector<float> p;
        std::vector<unsigned short> idx;
        for (int i = 0; i <= rings; ++i) {
            double lat = k::pi * (double(i) / rings - .5);
            for (int j = 0; j <= sectors; ++j) {
                double lon = 2 * k::pi * double(j) / sectors;
                p.push_back(float(std::cos(lat) * std::cos(lon)));
                p.push_back(float(std::cos(lat) * std::sin(lon)));
                p.push_back(float(std::sin(lat)));
            }
        }
        for (int i = 0; i < rings; ++i)
            for (int j = 0; j < sectors; ++j) {
                unsigned short a = (unsigned short)(i * (sectors + 1) + j), b = (unsigned short)(a + sectors + 1);
                idx.insert(idx.end(), {a, b, (unsigned short)(a + 1), (unsigned short)(a + 1), b,
                                       (unsigned short)(b + 1)});
            }
        count = int(idx.size());
        glGenVertexArrays(1, &vao);
        glBindVertexArray(vao);
        glGenBuffers(1, &vbo);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, p.size() * 4, p.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, nullptr);
        glGenBuffers(1, &ebo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * 2, idx.data(), GL_STATIC_DRAW);
        glBindVertexArray(0);
    }

    // A buffer of points that changes in each frame: orbit lines and stars.
    void dynamic(int floatsPerPoint, bool colour) {
        glGenVertexArrays(1, &vao);
        glBindVertexArray(vao);
        glGenBuffers(1, &vbo);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        const int stride = floatsPerPoint * 4;
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
        if (colour) {
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride, (void *)12);
        }
        glBindVertexArray(0);
    }

    void upload(const std::vector<float> &v) {
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, v.size() * 4, v.data(), GL_DYNAMIC_DRAW);
    }
};

// ---------------------------------------------------------------------------------------------------
// The program
// ---------------------------------------------------------------------------------------------------

// One thing that the camera can follow: a planet, or a moon of a planet.
struct Target {
    std::string name;
    int body = -1; // number in sim.bodies
    int moon = -1; // number in moons, or -1
};

struct App {
    GLFWwindow *win = nullptr;
    Program sphereP, lineP, starP;
    Mesh ball, lines, stars;

    // Physics. The same classes as the Windows program.
    NBody sim;
    std::vector<Moon> moons;
    std::vector<Target> targets;
    std::vector<const BodyInfo *> info; // for each body: its table line, or nullptr
    int starCount = 0;

    // The clock. sim.t counts seconds from the epoch, 1 January 2025.
    bool running = true;
    double rate = 1;        // days in each second of real time
    double fps = 60;
    double lastTime = 0;
    double lastSimT = 0; // the clock of the simulation at the last frame, for the weather

    // The camera.
    int focus = 3;          // the Earth
    double dist = 4e5;      // km from the target
    double wantDist = 4e5;
    double yaw = .7, pitch = .35;
    bool dragging = false;
    double lastX = 0, lastY = 0;

    // The weather of the planet that the camera looks at, and the plasma of the Sun. A browser has one
    // thread, thus the model runs on a map of 128 x 64 cells: that costs about one millisecond.
    Weather air;
    std::string airBody;       // the planet whose air the model holds now
    GLuint airTex = 0;
    float airMix = 0;          // 0 = no cloud, 1 = the full model
    bool airBanded = false;
    StarSurface plasma;
    GLuint plasmaTex = 0;
    float plasmaMix = 0;
    bool plasmaOn = false;

    // What to draw.
    bool showOrbits = true, showMoons = true, showLabels = true, showStars = true, bigger = true;
    bool relativity = true;
    double gravity = 1;
    int width = 1280, height = 800;
    double uiScale = 1; // the scale that the menu uses now (the pixel ratio of the screen)
    ImVec2 panelMin{0, 0}, panelMax{0, 0}; // the rectangle of the menu, for the test under the mouse

    // The screen positions of the labels, filled while drawing.
    struct Label {
        ImVec2 at;
        std::string text;
        float size;
    };
    std::vector<Label> labels;
};

static App app;

// The date as a text, from the seconds since the epoch.
static std::string dateText(double t) {
    int y, m, d, hh, mm, ss;
    calendarDate(k::epoch + t / k::day, y, m, d, hh, mm, ss);
    char buf[64];
    snprintf(buf, sizeof buf, "%04d-%02d-%02d  %02d:%02d", y, m, d, hh, mm);
    return buf;
}

// The colour of a star from its index B-V. Hot stars are blue, cool stars are orange.
static vec3 starColour(double bv) {
    const double t = std::clamp(colourTemperature(bv), 2000.0, 40000.0);
    // A short table is sufficient for points of a few pixels.
    const double x = std::clamp((t - 2000) / 38000, 0.0, 1.0);
    return glm::mix(vec3(1.f, .72f, .45f), vec3(.72f, .80f, 1.f), float(std::pow(x, .45)));
}

// Fills the list of the bodies and the moons that the camera can follow.
static void makeTargets() {
    app.targets.clear();
    for (size_t i = 0; i < app.sim.bodies.size(); ++i) {
        Target t;
        t.name = app.sim.bodies[i].name;
        t.body = int(i);
        app.targets.push_back(t);
    }
    for (size_t j = 0; j < app.moons.size(); ++j) {
        for (size_t i = 0; i < app.sim.bodies.size(); ++i)
            if (app.sim.bodies[i].name == app.moons[j].parent) {
                Target t;
                t.name = app.moons[j].name + " (" + app.moons[j].parent + ")";
                t.body = int(i);
                t.moon = int(j);
                app.targets.push_back(t);
                break;
            }
    }
}

// The place of a target in kilometres, in the axes of the solar system.
static dvec3 placeOf(const Target &t, double jd) {
    dvec3 p = app.sim.bodies[t.body].r;
    if (t.moon >= 0) p += app.moons[t.moon].position(jd);
    return p;
}

// Loads the stars once into a buffer. Each star gets a direction and a brightness.
static void buildStars() {
    std::vector<Star> list = loadStars("/data");
    std::vector<float> v;
    v.reserve(list.size() * 7);
    for (const Star &s : list) {
        const double d = std::max(1e-3, double(glm::length(s.pos))); // parsec
        const double mag = s.absMag + 5 * std::log10(d / 10);        // brightness from the Earth
        if (mag > 6.6) continue;                                     // the eye sees to magnitude 6.5
        const vec3 dir = glm::normalize(s.pos);
        const vec3 c = starColour(s.bv);
        const float size = float(std::clamp(1.9 - .26 * mag, .35, 2.6));
        v.insert(v.end(), {dir.x, dir.y, dir.z, c.r, c.g, c.b, size});
    }
    app.starCount = int(v.size() / 7);
    app.stars.dynamic(7, true);
    app.stars.upload(v);
    printf("stars: %d\n", app.starCount);
}

// ---------------------------------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------------------------------

// Draws one body as a sphere. `centre` and `radius` are already in camera units.
static void drawBall(const mat4 &vp, const vec3 &centre, float radius, const vec3 &colour, const vec3 &sun,
                     float glow, float air, const glm::mat3 &spin, GLuint map = 0, float sim = 0,
                     float mix = 0) {
    app.sphereP.use();
    app.sphereP.set("uViewProj", vp);
    app.sphereP.set("uCentre", centre);
    app.sphereP.set("uRadius", radius);
    app.sphereP.set("uColour", colour);
    app.sphereP.set("uSun", sun);
    app.sphereP.set("uGlow", glow);
    app.sphereP.set("uAir", air);
    glUniformMatrix3fv(app.sphereP.at("uSpin"), 1, GL_FALSE, &spin[0][0]);
    glUniform1f(app.sphereP.at("uSim"), map ? sim : 0.f);
    glUniform1f(app.sphereP.at("uMix"), mix);
    glUniform1i(app.sphereP.at("uMap"), 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, map);
    glBindVertexArray(app.ball.vao);
    glDrawElements(GL_TRIANGLES, app.ball.count, GL_UNSIGNED_SHORT, nullptr);
}

// Makes a texture for a map of the weather model. The map goes around the planet, thus the filter must
// repeat in x; at the poles it must stop, or the north would mix with the south. WebGL2 has no direct
// state access, thus every call needs the texture bound first.
static GLuint makeMap(int w, int h, GLenum internal) {
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexStorage2D(GL_TEXTURE_2D, 1, internal, w, h);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

// Runs the air of one planet and gives back the map. `pixels` is the size of the body on the screen,
// `seconds` the simulated time since the last frame. The model only runs for a body that is large on
// the screen: a cloud that is smaller than one pixel cannot be seen.
static GLuint weatherOf(const std::string &name, const BodyInfo &b, float pixels, double seconds,
                        double sunLon, double sunLat, float &mix, bool &banded) {
    // The model starts to run at `wake`, but the cloud only begins to show at `near_`: the air of
    // the planet then already moves when a person first sees it.
    const float wake = 60, near_ = 150, full = 300;
    if (pixels < wake) {
        // Every body with air asks here in every frame. Only the body that the model holds may take
        // the cloud away again, or a far planet would clear the cloud of the planet in front.
        if (app.airBody == name) app.airMix = 0;
        return 0;
    }
    if (app.airBody != name) { // a new planet: start its air from the beginning
        float cloudy = 0;
        AirSetup set = airOf(name, b, 9.81, cloudy);
        if (cloudy <= 0) return 0;
        app.air.reset(set, 128, 64);
        app.airBody = name;
        app.airBanded = set.banded;
        app.airMix = 0;
        if (!app.airTex) app.airTex = makeMap(app.air.width(), app.air.height(), GL_R8);
    }
    // The clouds must move even when the clock of the game runs slowly, thus the model takes at least
    // twenty minutes of weather for each second of real time.
    app.air.step(std::max(seconds, 1200. / app.fps), sunLon, sunLat, 1);
    glBindTexture(GL_TEXTURE_2D, app.airTex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, app.air.width(), app.air.height(), GL_RED, GL_UNSIGNED_BYTE,
                    app.air.image().data());
    app.airMix += std::clamp(std::clamp((pixels - near_) / (full - near_), 0.f, 1.f) - app.airMix, -.03f,
                             .03f);
    if (app.airMix <= 0) return 0; // it runs, but nothing of it shows yet
    mix = app.airMix;
    banded = app.airBanded;
    return app.airTex;
}

// Runs the surface of the Sun. The gas turns over in about ten minutes; the model runs 150 times faster
// than the real time, thus a person sees the cells grow and go while the clock of the game stands.
static GLuint plasmaOf(float pixels, double realSeconds, float &mix) {
    const float near_ = 80, full = 240;
    if (pixels < near_) {
        app.plasmaMix = 0;
        return 0;
    }
    if (!app.plasmaOn) {
        app.plasma.reset({6.957e8, 5772, 24.47, 1}, 96, 48);
        app.plasmaTex = makeMap(app.plasma.width(), app.plasma.height(), GL_RG8);
        app.plasmaOn = true;
    }
    app.plasma.step(std::clamp(realSeconds, 0., .2) * 150, 2);
    glBindTexture(GL_TEXTURE_2D, app.plasmaTex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, app.plasma.width(), app.plasma.height(), GL_RG,
                    GL_UNSIGNED_BYTE, app.plasma.image().data());
    app.plasmaMix +=
        std::clamp(std::clamp((pixels - near_) / (full - near_), 0.f, 1.f) - app.plasmaMix, -.04f, .04f);
    mix = app.plasmaMix;
    return app.plasmaTex;
}

// Draws a closed line: an orbit.
static void drawLoop(const mat4 &vp, const std::vector<float> &points, float r, float g, float b, float a) {
    if (points.size() < 6) return;
    app.lineP.use();
    app.lineP.set("uViewProj", vp);
    glUniform4f(app.lineP.at("uColour"), r, g, b, a);
    app.lines.upload(points);
    glDrawArrays(GL_LINE_LOOP, 0, int(points.size() / 3));
}

// One frame: physics, camera, picture, menus.
static void frame() {
    // ---- the size of the page ----
    double cssW = 0, cssH = 0;
    emscripten_get_element_css_size("#canvas", &cssW, &cssH);
    const double pixel = std::min(2.0, emscripten_get_device_pixel_ratio());
    const int w = std::max(16, int(cssW * pixel)), h = std::max(16, int(cssH * pixel));
    if (w != app.width || h != app.height) {
        app.width = w;
        app.height = h;
        // glfwSetWindowSize sets the size of the canvas AND the size that GLFW reports. Dear ImGui asks
        // GLFW for the size. With emscripten_set_canvas_element_size the two sizes differ, and the menu
        // then lands in the wrong corner of a screen with a high pixel density.
        glfwSetWindowSize(app.win, w, h);
    }
    // The picture uses the real pixels of the screen, thus the menu must grow by the same factor. Without
    // this the menu is small and hard to hit on a screen that runs at 150 %.
    if (app.uiScale != pixel) {
        ImGui::GetStyle().ScaleAllSizes(float(pixel / app.uiScale));
        ImGui::GetStyle().FontScaleDpi = float(pixel); // ImGui draws the letters again at this size
        app.uiScale = pixel;
    }

    // ---- the clock ----
    const double now = emscripten_get_now() / 1000.0;
    double dt = app.lastTime > 0 ? now - app.lastTime : 1. / 60;
    app.lastTime = now;
    dt = std::min(dt, .1); // after a pause of the browser, do not jump
    app.fps = app.fps * .9 + .1 / std::max(1e-3, dt);

    if (app.running && app.rate != 0) {
        const double want = app.sim.t + app.rate * dt * k::day;
        const double dir = app.rate > 0 ? 1 : -1;
        // The integrator chooses its own step. A limit of steps keeps the page smooth.
        for (int i = 0; i < 60 && (want - app.sim.t) * dir > 0; ++i) app.sim.step(dir);
    }
    const double jd = k::epoch + app.sim.t / k::day;
    // The time that passed for the simulation in this frame. The weather uses it, thus the clouds move
    // with the date of the game and stand still when the clock stands.
    const double simStep = std::max(0., app.sim.t - app.lastSimT);
    app.lastSimT = app.sim.t;

    // ---- the camera ----
    app.dist += (app.wantDist - app.dist) * std::min(1.0, dt * 9);
    const Target &tgt = app.targets[size_t(app.focus)];
    const dvec3 look = placeOf(tgt, jd);
    const dvec3 back{std::cos(app.pitch) * std::cos(app.yaw), std::cos(app.pitch) * std::sin(app.yaw),
                     std::sin(app.pitch)};
    const dvec3 eye = look + back * app.dist;
    const double scale = 1 / app.dist; // the camera is 1 unit from its target

    const mat4 proj = glm::perspective(float(45 * k::pi / 180), float(w) / float(h), 1e-5f, 1e9f);
    const mat4 view = glm::lookAt(vec3(0), vec3((look - eye) * scale), vec3(0, 0, 1));
    const mat4 vp = proj * view;
    const vec3 sunPos = vec3((app.sim.bodies[0].r - eye) * scale);

    glViewport(0, 0, w, h);
    glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST); // the bodies never cut each other: a sort is sufficient
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // ---- the stars, in a sky that does not move with the camera ----
    if (app.showStars && app.starCount) {
        const mat4 skyVp = proj * glm::lookAt(vec3(0), vec3(-back), vec3(0, 0, 1));
        app.starP.use();
        app.starP.set("uViewProj", skyVp);
        app.starP.set("uSize", float(std::max(1.0, pixel)));
        glBindVertexArray(app.stars.vao);
        glDrawArrays(GL_POINTS, 0, app.starCount);
    }

    // ---- the bodies, from far to near ----
    struct Item {
        double away;
        int body, moon;
    };
    std::vector<Item> items;
    for (size_t i = 0; i < app.sim.bodies.size(); ++i)
        items.push_back({glm::length(app.sim.bodies[i].r - eye), int(i), -1});
    if (app.showMoons)
        for (size_t j = 0; j < app.moons.size(); ++j) {
            for (size_t i = 0; i < app.sim.bodies.size(); ++i)
                if (app.sim.bodies[i].name == app.moons[j].parent) {
                    const dvec3 p = app.sim.bodies[i].r + app.moons[j].position(jd);
                    items.push_back({glm::length(p - eye), int(i), int(j)});
                    break;
                }
        }
    std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) { return a.away > b.away; });

    app.labels.clear();
    // The smallest body on the screen is 2.5 pixels wide. Without this, a planet is one tenth of a pixel.
    const double perPixel = (45 * k::pi / 180) / h;
    for (const Item &it : items) {
        dvec3 p = app.sim.bodies[it.body].r;
        double radius = app.sim.bodies[it.body].radius;
        vec3 colour{.6f, .6f, .62f};
        float glow = 0, air = 0;
        std::string name = app.sim.bodies[it.body].name;
        if (it.moon >= 0) {
            p += app.moons[it.moon].position(jd);
            radius = app.moons[it.moon].radius;
            name = app.moons[it.moon].name;
        }
        if (const BodyInfo *bi = infoFor(name)) {
            colour = bi->colour;
            air = float(std::min(1.0, bi->airDensity * 2));
            if (name == "Sun") glow = 1;
        }
        if (radius <= 0) continue;
        const double away = glm::length(p - eye);
        double shown = radius;
        if (app.bigger) shown = std::max(radius, away * perPixel * 2.5);
        // The spin of the body at this date, from the IAU numbers.
        glm::mat3 spin(1.f);
        if (const BodyInfo *bi = infoFor(name)) spin = glm::mat3(bodyRotation(*bi, jd));
        const vec3 centre = vec3((p - eye) * scale);

        // The weather, or the plasma of the Sun. Only one body at a time gets a model, because the
        // camera can only be near one, and a browser has one thread for everything.
        GLuint map = 0;
        float sim = 0, mixIn = 0;
        const float pixels = float(radius / (away * perPixel));
        if (name == "Sun") {
            map = plasmaOf(pixels, dt, mixIn);
            sim = 3;
        } else if (const BodyInfo *bi = infoFor(name); bi && bi->airDensity > 0) {
            // The point above which the Sun stands, in the axes of the body.
            const vec3 toSun = glm::normalize(sunPos - centre);
            const vec3 sb = glm::transpose(spin) * toSun;
            bool banded = false;
            map = weatherOf(name, *bi, pixels, simStep, std::atan2(sb.y, sb.x),
                            std::asin(std::clamp(sb.z, -1.f, 1.f)), mixIn, banded);
            sim = banded ? 2.f : 1.f;
        }
        drawBall(vp, centre, float(shown * scale), colour, sunPos, glow, air, spin, map, sim, mixIn);

        if (app.showLabels) {
            // The place on the screen. w of the clip position says whether the body is in front.
            const glm::vec4 clip = vp * glm::vec4(vec3((p - eye) * scale), 1.f);
            if (clip.w > 0) {
                const ImVec2 at{float((clip.x / clip.w * .5f + .5f) * w),
                                float((1 - (clip.y / clip.w * .5f + .5f)) * h)};
                if (at.x > -100 && at.y > -50 && at.x < w + 100 && at.y < h + 50)
                    app.labels.push_back({at, name, float(shown * scale)});
            }
        }
    }

    // ---- the orbits ----
    if (app.showOrbits) {
        std::vector<float> pts;
        // The place AND the speed of the Sun. The elements need the motion of the body against the Sun,
        // thus the code must take away the speed of the Sun from the speed of the body, not its place.
        const dvec3 sun = app.sim.bodies[0].r;
        const dvec3 sunV = app.sim.bodies[0].v;
        for (size_t i = 1; i < app.sim.bodies.size(); ++i) {
            const Body &b = app.sim.bodies[i];
            if (b.gm <= 0 && b.radius <= 0) continue;
            const double mu = app.sim.bodies[0].gm + b.gm;
            Elements el = elementsFromState(mu, b.r - sun, b.v - sunV);
            if (!(el.a > 0) || el.e >= 1) continue; // only closed orbits
            pts.clear();
            for (int s = 0; s < 160; ++s) {
                Elements e2 = el;
                e2.M = 2 * k::pi * s / 160;
                dvec3 r, v;
                stateFromElements(mu, e2, r, v);
                const dvec3 q = (sun + r - eye) * scale;
                pts.insert(pts.end(), {float(q.x), float(q.y), float(q.z)});
            }
            drawLoop(vp, pts, .45f, .62f, .95f, .33f);
        }
        // The moons of the body that the camera follows.
        if (app.showMoons) {
            const int host = app.targets[size_t(app.focus)].body;
            for (const Moon &m : app.moons) {
                if (m.parent != app.sim.bodies[size_t(host)].name) continue;
                const double period = m.n > 0 ? 2 * k::pi / m.n : 0;
                if (period <= 0) continue;
                pts.clear();
                for (int s = 0; s < 96; ++s) {
                    const dvec3 q =
                        (app.sim.bodies[size_t(host)].r + m.position(jd + period * s / 96) - eye) * scale;
                    pts.insert(pts.end(), {float(q.x), float(q.y), float(q.z)});
                }
                drawLoop(vp, pts, .75f, .78f, .55f, .36f);
            }
        }
    }

    // ---- the menus ----
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    if (app.showLabels) {
        ImDrawList *dl = ImGui::GetForegroundDrawList();
        for (const App::Label &l : app.labels) {
            const float r = std::max(3.f, l.size * float(h) / 2.2f);
            dl->AddText({l.at.x + r + 4, l.at.y - 7}, IM_COL32(205, 215, 235, 190), l.text.c_str());
        }
    }

    ImGui::SetNextWindowPos({16, 16}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({330, 0}, ImGuiCond_FirstUseEver);
    ImGui::Begin("Quantum Cosmos", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::TextUnformatted(dateText(app.sim.t).c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%.0f FPS", app.fps);

    if (ImGui::Button(app.running ? "Pause" : "Play")) app.running = !app.running;
    ImGui::SameLine();
    if (ImGui::Button("Now")) {
        app.sim.bodies = loadPlanets("/data");
        app.sim.t = 0;
        app.sim.init();
    }
    ImGui::SameLine();
    if (ImGui::Button("Back")) app.rate = -std::abs(app.rate);
    ImGui::SameLine();
    if (ImGui::Button("Forward")) app.rate = std::abs(app.rate);

    float r = float(std::log10(std::max(1e-4, std::abs(app.rate))));
    if (ImGui::SliderFloat("Speed", &r, -2.f, 3.f, "%.2f"))
        app.rate = (app.rate < 0 ? -1 : 1) * std::pow(10.f, r);
    ImGui::TextDisabled("%s per second", app.rate >= 365 ? "years" : app.rate >= 1 ? "days" : "hours");
    ImGui::SameLine();
    ImGui::TextDisabled("(%.3g days)", std::abs(app.rate));

    ImGui::Separator();
    // The list of the bodies and the moons.
    if (ImGui::BeginCombo("Go to", app.targets[size_t(app.focus)].name.c_str())) {
        for (int i = 0; i < int(app.targets.size()); ++i)
            if (ImGui::Selectable(app.targets[size_t(i)].name.c_str(), i == app.focus)) {
                app.focus = i;
                // Start at a distance where the body fills a part of the screen.
                double rad = app.sim.bodies[app.targets[size_t(i)].body].radius;
                if (app.targets[size_t(i)].moon >= 0) rad = app.moons[app.targets[size_t(i)].moon].radius;
                app.wantDist = std::max(rad * 6, 2e4);
            }
        ImGui::EndCombo();
    }
    float z = float(std::log10(app.wantDist));
    if (ImGui::SliderFloat("Distance", &z, 3.f, 10.5f, "%.2f")) app.wantDist = std::pow(10.f, z);
    ImGui::TextDisabled("%s", app.dist > 1.5e8 ? "au" : "km");
    ImGui::SameLine();
    ImGui::TextDisabled("%.4g", app.dist > 1.5e8 ? app.dist / 1.495978707e8 : app.dist);

    ImGui::Separator();
    ImGui::Checkbox("Orbits", &app.showOrbits);
    ImGui::SameLine();
    ImGui::Checkbox("Moons", &app.showMoons);
    ImGui::Checkbox("Labels", &app.showLabels);
    ImGui::SameLine();
    ImGui::Checkbox("Stars", &app.showStars);
    ImGui::Checkbox("Enlarge the small bodies", &app.bigger);

    ImGui::Separator();
    ImGui::TextDisabled("The physics");
    if (ImGui::Checkbox("Correction of Einstein", &app.relativity)) {
        app.sim.opt.relativity = app.relativity;
    }
    float g = float(app.gravity);
    if (ImGui::SliderFloat("Strength of gravity", &g, .2f, 3.f, "%.2f")) {
        app.gravity = g;
        app.sim.opt.gScale = g;
    }
    if (app.gravity != 1) ImGui::TextDisabled("The orbits are no longer the real ones.");

    // What the camera follows.
    ImGui::Separator();
    const Target &t2 = app.targets[size_t(app.focus)];
    const std::string who = t2.moon >= 0 ? app.moons[t2.moon].name : app.sim.bodies[t2.body].name;
    if (const BodyInfo *bi = infoFor(who)) {
        ImGui::TextUnformatted(who.c_str());
        ImGui::TextDisabled("%s, radius %.0f km", bi->type, bi->radius);
        if (bi->tempK > 0) ImGui::TextDisabled("%.0f K", bi->tempK);
        if (bi->fact && *bi->fact) ImGui::TextWrapped("%s", bi->fact);
    }
    ImGui::Separator();
    ImGui::TextDisabled("Drag: turn.  Wheel: zoom.");
    ImGui::TextDisabled("Data: JPL Horizons, 1 January 2025.");
    // Keep the rectangle. The mouse callbacks use it, because WantCaptureMouse of Dear ImGui holds
    // the answer of the frame before, and a click that jumps to a new place then goes to the wrong
    // receiver.
    app.panelMin = ImGui::GetWindowPos();
    const ImVec2 panelSize = ImGui::GetWindowSize();
    app.panelMax = {app.panelMin.x + panelSize.x, app.panelMin.y + panelSize.y};
    ImGui::End();

    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

// ---------------------------------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------------------------------

// True when the pointer is over the menu. The place comes from GLFW, thus it is the place of this event
// and not the place of the frame before.
static bool overPanel() {
    double x = 0, y = 0;
    glfwGetCursorPos(app.win, &x, &y);
    return x >= app.panelMin.x && x <= app.panelMax.x && y >= app.panelMin.y && y <= app.panelMax.y;
}

static void onMouseButton(GLFWwindow *, int button, int action, int) {
    // The GLFW of Emscripten sends no "the mouse moved" event with a button press. Thus a press that
    // comes without a move first reaches the menu at the old place of the mouse, and the menu misses the
    // button under the pointer. This callback runs before the one of Dear ImGui (ImGui keeps it in a
    // chain and calls it first), thus the new place goes into the queue before the press.
    double mx = 0, my = 0;
    glfwGetCursorPos(app.win, &mx, &my);
    ImGui::GetIO().AddMousePosEvent(float(mx), float(my));

    if (overPanel() || ImGui::GetIO().WantCaptureMouse) return; // the menu takes this press
    if (button == GLFW_MOUSE_BUTTON_LEFT) app.dragging = action == GLFW_PRESS;
}

static void onMouseMove(GLFWwindow *, double x, double y) {
    if (app.dragging) {
        app.yaw -= (x - app.lastX) * .006;
        app.pitch = std::clamp(app.pitch + (y - app.lastY) * .006, -1.52, 1.52);
    }
    app.lastX = x;
    app.lastY = y;
}

static void onWheel(GLFWwindow *, double, double dy) {
    // The wheel also carries a place. Give it to the menu, or the next click uses the old place.
    double mx = 0, my = 0;
    glfwGetCursorPos(app.win, &mx, &my);
    ImGui::GetIO().AddMousePosEvent(float(mx), float(my));
    if (overPanel() || ImGui::GetIO().WantCaptureMouse) return;
    app.wantDist = std::clamp(app.wantDist * std::pow(.86, dy), 1e3, 3e10);
}

// ---------------------------------------------------------------------------------------------------

int main() {
    // Without this, the output stays in the buffer of stdout and the console of the browser shows nothing
    // until the program ends. A program with a main loop never ends.
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (!glfwInit()) {
        printf("GLFW did not start\n");
        return 1;
    }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_ES_API);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
    app.win = glfwCreateWindow(app.width, app.height, "Quantum Cosmos", nullptr, nullptr);
    if (!app.win) {
        printf("no WebGL2 context\n");
        return 1;
    }
    glfwMakeContextCurrent(app.win);
    glfwSetMouseButtonCallback(app.win, onMouseButton);
    glfwSetCursorPosCallback(app.win, onMouseMove);
    glfwSetScrollCallback(app.win, onWheel);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    // Without this, a drag on any empty place in the panel moves the panel. In a browser that happens by
    // accident, thus the panel moves only by its bar.
    ImGui::GetIO().ConfigWindowsMoveFromTitleBarOnly = true;
    ImGui::StyleColorsDark();
    ImGuiStyle &s = ImGui::GetStyle();
    s.WindowRounding = 10;
    s.FrameRounding = 6;
    s.GrabRounding = 6;
    s.WindowPadding = {14, 12};
    s.ItemSpacing = {8, 6};
    s.Colors[ImGuiCol_WindowBg] = ImVec4(.055f, .063f, .086f, .93f);
    s.Colors[ImGuiCol_FrameBg] = ImVec4(.12f, .14f, .18f, 1.f);
    s.Colors[ImGuiCol_Button] = ImVec4(.16f, .19f, .25f, 1.f);
    s.Colors[ImGuiCol_SliderGrab] = ImVec4(.35f, .55f, .95f, 1.f);
    ImGui_ImplGlfw_InitForOpenGL(app.win, true);
    ImGui_ImplGlfw_InstallEmscriptenCallbacks(app.win, "#canvas");
    ImGui_ImplOpenGL3_Init("#version 300 es");

    app.sphereP.make(sphereVert, sphereFrag);
    app.lineP.make(lineVert, lineFrag);
    app.starP.make(starVert, starFrag);
    app.ball.sphere(36, 56);
    app.lines.dynamic(3, false);

    // The same data files as the Windows program.
    app.sim.bodies = loadPlanets("/data");
    app.sim.opt.relativity = true;
    app.sim.t = 0;
    app.sim.init();
    app.moons = loadMoons("/data", app.sim.bodies);
    buildStars();
    makeTargets();
    printf("bodies: %d, moons: %d\n", int(app.sim.bodies.size()), int(app.moons.size()));

    emscripten_set_main_loop(frame, 0, true);
    return 0;
}
