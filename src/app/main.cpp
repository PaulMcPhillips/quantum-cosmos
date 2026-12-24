// QuantumCosmos: a simulator for all scales, from quarks to galaxies.
// This file makes the window, the menu and the main loop. Each scale is a "Scene".
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include "robot.h"
#include "../scenes/scene.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cstring>
#include <filesystem>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../../third_party/stb_image_write.h"
#ifdef _WIN32 // laptops with two GPUs: ask the driver for the fast one
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif
using namespace qc;

// The command-line options. They let a test open any scene at any time and save a picture.
struct Options {
    int scene = SceneUniverse, frames = 0, w = 1600, h = 900;
    std::string shot, focus;
    double time = -1e300, dist = 0, yaw = 99, pitch = 99, rate = 0, simulate = 0;
    std::string overlay;
    bool noUi = false, tour = false;
    double wheel = 0;
    int preset = -1;
    std::string play;  // steps for the robot
    std::string saves; // folder for the systems and the results of the player
    double scale = 0;  // size of the menus. 0 = as the display scale of Windows
};

static void style(App &app, float scale) { // dark theme with one accent colour
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    const char *f = "C:/Windows/Fonts/segoeui.ttf", *fb = "C:/Windows/Fonts/seguisb.ttf";
    namespace fs = std::filesystem;
    // Adds the symbols (for example the star) of a second font to the last font.
    auto symbols = [&](float size) {
        if (!fs::exists("C:/Windows/Fonts/seguisym.ttf")) return;
        ImFontConfig m;
        m.MergeMode = true;
        io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/seguisym.ttf", size, &m);
    };
    if (fs::exists(f)) {
        io.Fonts->AddFontFromFileTTF(f, 16.5f * scale);
        symbols(16.f * scale);
    } else
        io.Fonts->AddFontDefault();
    app.bold = fs::exists(fb) ? io.Fonts->AddFontFromFileTTF(fb, 18 * scale) : nullptr;
    if (app.bold) symbols(17.f * scale);
    auto &s = ImGui::GetStyle();
    s.WindowRounding = 10;
    s.FrameRounding = 6;
    s.GrabRounding = 6;
    s.PopupRounding = 8;
    s.ScrollbarRounding = 8;
    s.WindowBorderSize = 1;
    s.FramePadding = {9, 5};
    s.ItemSpacing = {8, 6};
    s.WindowPadding = {14, 12};
    s.ScrollbarSize = 11;
    s.GrabMinSize = 12;
    auto c = s.Colors;
    ImVec4 acc(.24f, .56f, 1, 1), bg(.035f, .045f, .07f, .86f);
    c[ImGuiCol_WindowBg] = bg;
    c[ImGuiCol_PopupBg] = {.05f, .06f, .09f, .97f};
    c[ImGuiCol_Border] = {.3f, .42f, .65f, .22f};
    c[ImGuiCol_FrameBg] = {.12f, .15f, .22f, .8f};
    c[ImGuiCol_FrameBgHovered] = {.17f, .22f, .32f, .9f};
    c[ImGuiCol_FrameBgActive] = {.2f, .27f, .4f, 1};
    c[ImGuiCol_Button] = {.13f, .18f, .28f, .9f};
    c[ImGuiCol_ButtonHovered] = {.2f, .34f, .58f, 1};
    c[ImGuiCol_ButtonActive] = acc;
    c[ImGuiCol_Header] = {.18f, .32f, .56f, .75f};
    c[ImGuiCol_HeaderHovered] = {.2f, .38f, .66f, .8f};
    c[ImGuiCol_HeaderActive] = acc;
    c[ImGuiCol_SliderGrab] = acc;
    c[ImGuiCol_SliderGrabActive] = {.5f, .75f, 1, 1};
    c[ImGuiCol_CheckMark] = {.45f, .75f, 1, 1};
    c[ImGuiCol_Separator] = {.3f, .42f, .65f, .3f};
    c[ImGuiCol_TextDisabled] = {.55f, .62f, .74f, 1};
    c[ImGuiCol_PlotLines] = {.4f, .75f, 1, 1};
    c[ImGuiCol_TableRowBgAlt] = {1, 1, 1, .03f};
    c[ImGuiCol_TableHeaderBg] = {.12f, .16f, .25f, 1};
    s.ScaleAllSizes(scale);
}

// The monitor that shows the largest part of the window. GLFW has no function for this. The result is nullptr
// when the PC has no monitor, for example during a remote session.
static GLFWmonitor *monitorOf(GLFWwindow *win) {
    int x, y, w, h, n = 0, most = 0;
    glfwGetWindowPos(win, &x, &y);
    glfwGetWindowSize(win, &w, &h);
    GLFWmonitor **all = glfwGetMonitors(&n), *best = n ? all[0] : nullptr;
    for (int i = 0; i < n; ++i) {
        const GLFWvidmode *m = glfwGetVideoMode(all[i]);
        if (!m) continue;
        int left, top;
        glfwGetMonitorPos(all[i], &left, &top);
        // the size of the area that the window and the monitor have in common
        int a = std::min(x + w, left + m->width) - std::max(x, left);
        int b = std::min(y + h, top + m->height) - std::max(y, top);
        if (a > 0 && b > 0 && a * b > most) most = a * b, best = all[i];
    }
    return best;
}

// Changes from the window to the full screen, or back. The window then gets its old place again.
static void fullScreen(GLFWwindow *win) {
    static int x = 100, y = 100, w = 1280, h = 720;
    if (glfwGetWindowMonitor(win)) {
        glfwSetWindowMonitor(win, nullptr, x, y, w, h, 0);
        return;
    }
    GLFWmonitor *m = monitorOf(win);
    const GLFWvidmode *mode = m ? glfwGetVideoMode(m) : nullptr;
    if (!mode) return;
    glfwGetWindowPos(win, &x, &y);
    glfwGetWindowSize(win, &w, &h);
    glfwSetWindowMonitor(win, m, 0, 0, mode->width, mode->height, mode->refreshRate);
}

// Shows two lines of text in an empty window. The program uses this while a new scene is not ready.
static void waitPicture(GLFWwindow *win, const std::string &title, const char *text) {
    int w, h;
    glfwGetFramebufferSize(win, &w, &h);
    if (w < 8 || h < 8) return; // the window is minimised
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    auto *d = ImGui::GetForegroundDrawList();
    ImVec2 a = ImGui::CalcTextSize(title.c_str()), b = ImGui::CalcTextSize(text);
    d->AddText({(w - a.x) / 2, h / 2.f - a.y * 1.3f}, IM_COL32(235, 240, 250, 255), title.c_str());
    d->AddText({(w - b.x) / 2, h / 2.f + b.y * .3f}, IM_COL32(150, 165, 190, 255), text);
    ImGui::Render();
    const float black[4] = {0, 0, 0, 1};
    glClearNamedFramebufferfv(0, GL_COLOR, 0, black);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, w, h);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glfwSwapBuffers(win);
}

// A button that stays on. It gets a colour while it is on.
static bool toggle(const char *n, bool *v, ImVec4 col, const char *tip) {
    bool on = *v;
    if (on) {
        ImGui::PushStyleColor(ImGuiCol_Button, col);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, col);
    }
    bool r = ImGui::Button(n);
    if (on) ImGui::PopStyleColor(2);
    if (r) *v = !*v;
    ImGui::SetItemTooltip("%s", tip);
    return r;
}

// The scenes in the order of enum SceneId: the text on the button and the name for the option --scene.
struct SceneName {
    const char *button, *option;
};

static const SceneName sceneNames[] = {{"Nucleus", "nucleus"},
                                       {"Atom", "atom"},
                                       {"Wave", "wave"},
                                       {"Molecules", "molecules"},
                                       {"Life", "life"},
                                       {"Forge", "forge"},
                                       {"Planet formation", "formation"},
                                       {"Universe", "universe"},
                                       {"Black hole", "blackhole"},
                                       {"Galaxies", "galaxies"},
                                       {"Sandbox", "sandbox"}};
static_assert(std::size(sceneNames) == SceneCount);

// Changes "universe" or "7" to the number of the scene.
static int sceneNumber(const std::string &text) {
    for (int i = 0; i < SceneCount; ++i)
        if (text == sceneNames[i].option) return i;
    return std::clamp(atoi(text.c_str()), 0, int(SceneCount) - 1);
}

// Reads the options, opens the window and runs the main loop until the user closes the window.
int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    Options o;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&] { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--scene")
            o.scene = sceneNumber(next());
        else if (a == "--frames")
            o.frames = atoi(next());
        else if (a == "--shot")
            o.shot = next();
        else if (a == "--time")
            o.time = atof(next());
        else if (a == "--focus")
            o.focus = next();
        else if (a == "--dist")
            o.dist = atof(next());
        else if (a == "--yaw")
            o.yaw = atof(next());
        else if (a == "--pitch")
            o.pitch = atof(next());
        else if (a == "--rate")
            o.rate = atof(next());
        else if (a == "--overlay")
            o.overlay = next();
        else if (a == "--simulate")
            o.simulate = atof(next());
        else if (a == "--no-ui")
            o.noUi = true;
        else if (a == "--wheel")
            o.wheel = atof(next());
        else if (a == "--tour")
            o.tour = true;
        else if (a == "--preset")
            o.preset = atoi(next());
        else if (a == "--play")
            o.play = next();
        else if (a == "--saves")
            o.saves = next();
        else if (a == "--scale")
            o.scale = atof(next());
        else if (a == "--size")
            sscanf(next(), "%dx%d", &o.w, &o.h);
        else {
            printf("Options: --scene NAME or 0..%d  --focus NAME  --time T  --dist D  --yaw A  --pitch A  "
                   "--rate R  "
                   "--overlay rgmtcf  --simulate SECONDS  --frames N  --shot FILE.png  --size WxH  --no-ui  "
                   "--preset N  --tour (opens all scenes, for a test)  --wheel V (turns the wheel, for a "
                   "test)  --play FILE (a robot uses the menus, see src/app/robot.h)  --saves FOLDER  "
                   "--scale 1.5 (size of the menus)\n",
                   SceneCount - 1);
            return a == "--help" ? 0 : 1;
        }
    }
    if (!glfwInit()) {
        printf("GLFW did not start.\n");
        return 1;
    }
    bool hidden = !o.shot.empty() || o.tour || !o.play.empty();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_VISIBLE, !hidden);
    if (!hidden) glfwWindowHint(GLFW_MAXIMIZED, 1);
    if (hidden) glfwWindowHint(GLFW_DECORATED, 0);
    GLFWwindow *win = glfwCreateWindow(o.w, o.h, "QuantumCosmos", nullptr, nullptr);
    if (!win) {
        printf("This program needs OpenGL 4.5. Update the graphics driver.\n");
        return 1;
    }
    glfwMakeContextCurrent(win);
    glfwSwapInterval(hidden ? 0 : 1);
    if (!loadGl([](const char *n) { return reinterpret_cast<void *>(glfwGetProcAddress(n)); })) return 1;
    printf("GPU: %s\n", reinterpret_cast<const char *>(glGetString(GL_RENDERER)));
    int glErrors = 0;
    glEnable(GL_DEBUG_OUTPUT);
    glDebugMessageCallback(
        [](GLenum, GLenum type, GLuint, GLenum sev, GLsizei, const GLchar *m, const void *u) {
            if (type == GL_DEBUG_TYPE_ERROR || sev == GL_DEBUG_SEVERITY_HIGH) {
                int &n = *static_cast<int *>(const_cast<void *>(u));
                if (n++ < 12) printf("OpenGL: %s\n", m);
            }
        },
        &glErrors);
    ImGui::CreateContext();
    int code = 0;
    {
        Renderer ren;
        AtomData atoms;
        if (!atoms.load(findPath("data"))) {
            // All small scales need this data, thus the program cannot continue.
            const char *why =
                "The data folder is not complete. Run this command in the folder of the project:\n\n"
                "python tools/fetch_data.py atoms";
            printf("%s\n", why);
#ifdef _WIN32
            if (!hidden) MessageBoxA(nullptr, why, "Quantum Cosmos", MB_ICONERROR);
#endif
            return 1;
        }
        App app{ren, atoms};
        app.focus = o.focus;
        // A test must not change the results of the player.
        std::error_code none;
        app.saves = !o.saves.empty() ? o.saves
                    : hidden         ? utf8(std::filesystem::temp_directory_path(none) / "QuantumCosmos-test")
                                     : utf8(std::filesystem::path(findPath("data")).parent_path() / "saves");
        float sx = 1, sy = 1;
        glfwGetWindowContentScale(win, &sx, &sy);
        if (hidden) sx = 1;
        if (o.scale > 0) sx = float(std::clamp(o.scale, .5, 4.));
        style(app, sx);

        ImGui_ImplGlfw_InitForOpenGL(win, true);
        ImGui_ImplOpenGL3_Init("#version 450");
        ScenePtr scenes[SceneCount],
            otherMethod; // the scene "Planet formation" has two methods, thus two scenes
        ScenePtr (*make[SceneCount])(App &) = {makeNucleus,   makeAtom,   makeWave,      makeMolecules,
                                               makeLife,      makeForge,  makeFormation, makeUniverse,
                                               makeBlackHole, makeMerger, makeBuild};
        int cur = o.scene;
        float fade = 1;
        bool ui = !o.noUi, help = false;
        double exposure = 1, contrast = 1, saturation = 1;
        for (char c : o.overlay) {
            if (c == 'r') app.ov.radiation = true;
            if (c == 'g') app.ov.gravity = true;
            if (c == 'm') app.ov.magnetic = true;
            if (c == 't') app.ov.plates = true;
            if (c == 'c') app.ov.plateColours = true;
            if (c == 'f') app.ov.seaFloor = true;
            if (c == 'P') app.ov.paths = false;
            if (c == 'L') app.ov.labels = false;
        }
        // Goes to a scene. Do not call this between ImGui::NewFrame() and ImGui::Render().
        bool singleRocks = false; // the method that scenes[SceneFormation] uses now
        auto open = [&](int i) {
            if (app.singleRocks != singleRocks) {
                std::swap(scenes[SceneFormation], otherMethod);
                singleRocks = app.singleRocks;
            }
            if (!scenes[i]) {
                // The graphics driver translates the shaders of the scene for the graphics card. It keeps the
                // result on the disk, thus only the first time is slow.
                if (!hidden)
                    waitPicture(win, std::string("The scene \"") + sceneNames[i].button + "\" starts",
                                "The first time, the graphics driver needs some seconds.");
                scenes[i] = make[i](app);
            }
            auto &s = *scenes[i];
            if (!s.ready || app.forgeElement || (app.toForge && i == SceneForge)) {
                s.start();
                s.ready = true;
            }
            cur = i;
            fade = 1;
        };
        open(cur);
        {
            auto &s = *scenes[cur];
            if (o.preset >= 0) s.choose(o.preset);
            if (o.dist > 0) s.cam.setDist(o.dist);
            if (o.yaw < 90) s.cam.yaw = o.yaw;
            if (o.pitch < 90) s.cam.pitch = o.pitch;
            if (o.rate > 0) s.rate = o.rate;
            if (o.time > -1e299) s.seek(o.time);
            if (hidden)
                for (double t = 0; t < o.simulate; t += 1 / 60.) {
                    app.wall += 1 / 60.;
                    s.update(1 / 60.);
                }
        }
        GLuint shotFbo = 0, shotTex = 0;
        if (hidden) {
            glCreateFramebuffers(1, &shotFbo);
            glCreateTextures(GL_TEXTURE_2D, 1, &shotTex);
            glTextureStorage2D(shotTex, 1, GL_RGBA8, o.w, o.h);
            glNamedFramebufferTexture(shotFbo, GL_COLOR_ATTACHMENT0, shotTex, 0);
        }
        double last = glfwGetTime(), fps = 60, wheelLimit = 0;
        int frame = 0;
        double t0 = 0;
        dvec2 press{0, 0};
        bool drag = false; // the mouse turns the camera
        int held = -1;     // the scene that uses the left mouse button now, or -1
        int arrive = 0;    // 1: the wheel zooms into the next scene, -1: it zooms out to the next scene
        // Saves the finished picture in a PNG file. Only the hidden mode uses this.
        auto save = [&](const std::string &file) {
            std::vector<unsigned char> px(size_t(o.w) * o.h * 3);
            glBindFramebuffer(GL_FRAMEBUFFER, shotFbo);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, o.w, o.h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
            stbi_flip_vertically_on_write(1); // OpenGL starts at the bottom, PNG starts at the top
            if (!stbi_write_png(file.c_str(), o.w, o.h, 3, px.data(), o.w * 3))
                printf("Cannot write %s\n", file.c_str());
        };
        Robot robot;
        if (!o.play.empty()) {
            robot.load(o.play);
            robot.status = [&] {
                Scene &q = *scenes[cur];
                return std::string(q.name()) + ": " + q.timeText(q.now()) +
                       (q.playing ? ", playing" : ", paused") + ", " + q.rateText();
            };
            robot.brightness = [&](int x, int y, int w, int h) {
                x = std::clamp(x, 0, o.w - 1), y = std::clamp(y, 0, o.h - 1);
                w = std::clamp(w, 1, o.w - x), h = std::clamp(h, 1, o.h - y);
                std::vector<unsigned char> px(size_t(w) * h * 3);
                glBindFramebuffer(GL_FRAMEBUFFER, shotFbo);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(x, o.h - y - h, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data()); // OpenGL: y goes up
                double sum = 0;
                for (auto c : px) sum += c;
                return sum / px.size() / 255;
            };
        }
        while (!glfwWindowShouldClose(win)) {
            glfwPollEvents();
            double tn = glfwGetTime(), dt = std::clamp(tn - last, 1e-4, .1);
            last = tn;
            if (hidden) dt = 1 / 60.;
            app.wall += dt;
            fps += (1 / dt - fps) * .05;
            int ww, wh;
            if (hidden)
                ww = o.w, wh = o.h;
            else
                glfwGetFramebufferSize(win, &ww, &wh);
            if (ww < 8 || wh < 8) {
                glfwWaitEventsTimeout(.1);
                continue;
            }
            if (o.tour) { // test: opens each scene, changes the overlays, moves the time slider and zooms
                int step = frame % 24, i = frame / 24;
                if (i >= SceneCount * 2) {
                    printf("Tour complete: %d scenes, shader errors %d, OpenGL errors %d\n", SceneCount * 2,
                           Shader::errorCount(), glErrors);
                    code = Shader::errorCount() || glErrors;
                    break;
                }
                if (step == 0) app.go(i % SceneCount);
                Scene &q = *scenes[cur];
                if (step == 4 && i >= SceneCount) q.choose(i % 4 + 1); // the second visit opens an experiment
                if (step == 6) app.ov = {true, true, true, true, true, true, true, i < SceneCount};
                if (step == 14) app.ov = {};
                if (step == 10) q.seek(q.tMin() + (q.tMax() - q.tMin()) * .01);
                if (step == 18) q.seek(q.tMin());
                if (step == 12) q.cam.wantDist *= .5;
                if (step == 16) q.cam.wantDist *= 4;
                if (step == 20) q.restart();
            }
            if (app.request >= 0) {
                int r = app.request;
                app.request = -1;
                open(r);
                if (arrive) { // the player came with the wheel: the camera continues its motion
                    auto &c = scenes[r]->cam;
                    c.setDist(arrive > 0 ? std::min(c.maxDist * .7, c.dist * 1.8)
                                         : std::max(c.minDist * 1.5, c.dist * .5));
                    if (r != SceneUniverse) c.wantDist = c.dist * (arrive > 0 ? .55 : 2);
                    arrive = 0;
                }
            }
            Scene &s = *scenes[cur];
            ImGuiIO &io = ImGui::GetIO();
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            if (hidden) {
                io.DisplaySize = {float(ww), float(wh)};
                io.DeltaTime = 1 / 60.f;
            }
            if (!o.play.empty()) {
                if (frame == 0) ren.textures.waitAll();
                // The maps load in the background. The robot is faster than a player, thus it must wait for
                // them.
                if (!robot.update(s.busy() || !ren.textures.idle())) {
                    printf("Shader errors %d, OpenGL errors %d\n", Shader::errorCount(), glErrors);
                    code = Shader::errorCount() || glErrors || robot.errors;
                    ImGui::EndFrame();
                    break;
                }
            }
            ImGui::NewFrame();
            app.labelBoxes.clear();
            ren.renderScale = std::clamp(ren.renderScale, .5f, 2.f);
            ren.resize(int(ww * ren.renderScale), int(wh * ren.renderScale));
            s.cam.smooth(dt);
            s.update(dt);
            View v = makeView(s.cam, ren.w, ren.h, s.nearPlane(), float(app.wall));
            double wheel = io.MouseWheel; // Dear ImGui collects the events of the wheel
            if (o.wheel != 0) {
                wheel = o.wheel;
                static int seen = -1;
                if (seen != cur) {
                    seen = cur;
                    printf("scale: %s\n", s.name());
                }
            }
            // ---- mouse: drag = turn, wheel = zoom, click = select. The scene can use the left button for
            // its own tool.
            vec2 mouse = vec2(io.MousePos.x, io.MousePos.y) * ren.renderScale;
            if (held != cur) held = -1; // the player opened a different scene
            if (!io.WantCaptureMouse) {
                if (ImGui::IsMouseClicked(0) && s.press(v, mouse)) held = cur;
                if ((ImGui::IsMouseClicked(0) && held < 0) || ImGui::IsMouseClicked(1)) {
                    drag = true;
                    press = {io.MousePos.x, io.MousePos.y};
                }
                if (wheel != 0) {
                    double f = std::exp(-wheel * .17), nd = s.cam.wantDist * f;
                    bool in = nd<s.cam.minDist, out = nd> s.cam.maxDist;
                    s.cam.wantDist = nd;
                    wheelLimit = in || out ? wheelLimit + std::abs(wheel) : 0;
                    if (wheelLimit > 5) {
                        int n = in ? s.zoomIn() : s.zoomOut();
                        wheelLimit = 0;
                        if (n >= 0) app.go(n), arrive = in ? 1 : -1;
                    }
                }
            }
            if (drag) {
                ImVec2 d = io.MouseDelta;
                s.cam.yaw -= d.x * .005;
                s.cam.pitch = std::clamp(s.cam.pitch + d.y * .005, -1.55, 1.55);
                if ((held >= 0 || !ImGui::IsMouseDown(0)) && !ImGui::IsMouseDown(1)) {
                    drag = false;
                    if (glm::distance(press, dvec2(io.MousePos.x, io.MousePos.y)) < 4) s.click(v, mouse);
                }
            }
            if (held >= 0 && ImGui::IsMouseDown(0))
                s.pull(v, mouse);
            else if (held >= 0) {
                held = -1;
                s.release(v, mouse);
            }
            s.hover(v, mouse, !io.WantCaptureMouse && !drag);
            if (!io.WantTextInput) {
                if (ImGui::IsKeyPressed(ImGuiKey_Space)) s.playing = !s.playing;
                if (ImGui::IsKeyPressed(ImGuiKey_H)) ui = !ui;
                if (ImGui::IsKeyPressed(ImGuiKey_R)) app.ov.radiation = !app.ov.radiation;
                if (ImGui::IsKeyPressed(ImGuiKey_G)) app.ov.gravity = !app.ov.gravity;
                if (ImGui::IsKeyPressed(ImGuiKey_M)) app.ov.magnetic = !app.ov.magnetic;
                if (ImGui::IsKeyPressed(ImGuiKey_P)) app.ov.paths = !app.ov.paths;
                if (ImGui::IsKeyPressed(ImGuiKey_L)) app.ov.labels = !app.ov.labels;
                if (ImGui::IsKeyPressed(ImGuiKey_T) && s.hasPlates()) app.ov.plates = !app.ov.plates;
                if (ImGui::IsKeyPressed(ImGuiKey_F1)) help = !help;
                s.keys();
                if (ImGui::IsKeyPressed(ImGuiKey_F5)) Shader::reloadAll();
                if (ImGui::IsKeyPressed(ImGuiKey_Period)) s.rate = std::min(s.rateMax(), s.rate * 2);
                if (ImGui::IsKeyPressed(ImGuiKey_Comma)) s.rate = std::max(s.rateMin(), s.rate / 2);
                if (ImGui::IsKeyPressed(ImGuiKey_F11, false)) fullScreen(win);
                // Esc first stops the tool of the scene. If there is no tool in use, it leaves the full
                // screen.
                if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !s.cancel() && glfwGetWindowMonitor(win))
                    fullScreen(win);
            }
            ren.textures.pump();
            ren.vignette = .25f;
            ren.contrast = ren.saturation = 1;
            ren.begin(v, s.background());
            s.draw(v);
            ren.exposure *= float(exposure);
            ren.contrast *= float(contrast);
            ren.saturation *= float(saturation);
            ren.finish(ww, wh, hidden ? shotFbo : 0);
            if (ui) {
                float W = float(ww), H = float(wh), pad = 10 * sx;
                auto fl = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
                float top = 0;
                // ---- top bar: the scales and the overlay buttons
                ImGui::SetNextWindowPos({pad, pad});
                ImGui::SetNextWindowSize({W - 2 * pad, 0});
                ImGui::Begin("top", nullptr, fl | ImGuiWindowFlags_AlwaysAutoResize);
                for (int i = 0; i < SceneCount; ++i) {
                    if (i) ImGui::SameLine(0, 4 * sx);
                    bool on = i == cur;
                    if (on) ImGui::PushStyleColor(ImGuiCol_Button, {.2f, .45f, .85f, 1});
                    if (ImGui::Button(sceneNames[i].button)) app.go(i);
                    if (on) ImGui::PopStyleColor();
                }
                float need = (s.hasPlates() ? 402 : 340) * sx;
                if (ImGui::GetContentRegionMax().x - need >
                    ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x)
                    ImGui::SameLine(ImGui::GetContentRegionMax().x - need);
                toggle("Radiation", &app.ov.radiation, {.75f, .5f, .1f, 1}, "Show radiation (R)");
                ImGui::SameLine(0, 4);
                toggle("Gravity", &app.ov.gravity, {.15f, .45f, .8f, 1}, "Show gravity (G)");
                ImGui::SameLine(0, 4);
                toggle("Magnetic", &app.ov.magnetic, {.65f, .2f, .35f, 1},
                       "Show magnetic fields and poles (M)");
                ImGui::SameLine(0, 4);
                if (s.hasPlates()) {
                    toggle("Plates", &app.ov.plates, {.7f, .4f, .1f, 1},
                           "Show the borders and the motion of the plates (T)");
                    ImGui::SameLine(0, 4);
                }
                toggle("Paths", &app.ov.paths, {.15f, .5f, .35f, 1}, "Show paths (P)");
                ImGui::SameLine(0, 4);
                toggle("Labels", &app.ov.labels, {.35f, .38f, .45f, 1}, "Show names (L)");
                top = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y;
                ImGui::End();
                // ---- time bar
                float barH = 0;
                ImGui::SetNextWindowPos({pad, H - pad}, 0, {0, 1});
                ImGui::SetNextWindowSize({W - 2 * pad, 0});
                ImGui::Begin("time", nullptr, fl | ImGuiWindowFlags_AlwaysAutoResize);
                if (ImGui::Button(s.playing ? "Pause" : "Play", {74 * sx, 0})) s.playing = !s.playing;
                ImGui::SetItemTooltip("Space");
                ImGui::SameLine();
                if (ImGui::Button("Restart")) s.restart();
                ImGui::SameLine();
                double t = s.now(), lo = s.tMin(), hi = s.tMax();
                ImGui::AlignTextToFramePadding();
                ImGui::Text("%s", s.timeText(t).c_str());
                if (s.busy()) {
                    ImGui::SameLine();
                    ImGui::TextColored({1, .8f, .3f, 1}, "calculating...");
                }
                ImGui::SameLine(ImGui::GetContentRegionMax().x - 560 * sx);
                double lr = std::log10(s.rate), l0 = std::log10(s.rateMin()), l1 = std::log10(s.rateMax());
                ImGui::TextDisabled("Speed");
                ImGui::SameLine();
                ImGui::SetNextItemWidth(190 * sx);
                // "AlwaysClamp" keeps a value that the user types (Ctrl + click) inside of the limits
                if (ImGui::SliderScalar("##rate", ImGuiDataType_Double, &lr, &l0, &l1, "",
                                        ImGuiSliderFlags_AlwaysClamp))
                    s.rate = std::pow(10, lr);
                ImGui::SameLine();
                ImGui::TextUnformatted(s.rateText().c_str());
                ImGui::SetNextItemWidth(-1);
                // The slider holds a time, or the logarithm of a time (see Scene::timeCurve).
                const double curve = s.timeCurve();
                auto toSlider = [&](double x) { return curve > 0 ? std::log1p((x - lo) / curve) : x; };
                auto toTime = [&](double x) { return curve > 0 ? lo + curve * std::expm1(x) : x; };
                double at = toSlider(t), left = toSlider(lo), right = toSlider(hi);
                if (ImGui::SliderScalar("##time", ImGuiDataType_Double, &at, &left, &right, "",
                                        ImGuiSliderFlags_AlwaysClamp))
                    s.seek(toTime(at));
                if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) {
                    float f = (io.MousePos.x - ImGui::GetItemRectMin().x) / ImGui::GetItemRectSize().x;
                    ImGui::SetTooltip("%s", s.timeText(toTime(left + (right - left) * f)).c_str());
                }
                barH = ImGui::GetWindowSize().y;
                ImGui::End();
                // ---- parameter panel
                float pw = 330 * sx;
                ImGui::SetNextWindowPos({W - pad - pw, top + pad});
                ImGui::SetNextWindowSize({pw, H - top - barH - 3 * pad});
                ImGui::Begin("panel", nullptr, fl);
                s.panel();
                ui::title(app, "Image");
                ui::slide("Exposure", &exposure, .1, 5, "%.2f", true);
                ui::slide("Contrast", &contrast, .6, 1.8, "%.2f");
                ui::slide("Colour strength", &saturation, 0, 2, "%.2f");
                float q = ren.renderScale;
                ImGui::TextDisabled("Resolution scale");
                ImGui::SetNextItemWidth(-1);
                if (ImGui::SliderFloat("##rs", &q, .5f, 2, "%.2f")) ren.renderScale = q;
                double fv = s.cam.fov * 57.29578;
                if (ui::slide("Field of view (degrees)", &fv, 10, 100, "%.0f")) s.cam.fov = fv / 57.29578;
                ImGui::Checkbox("Smooth edges", &ren.fxaa);
                ImGui::End();
                // ---- information box
                ImGui::SetNextWindowPos({pad, top + pad});
                ImGui::SetNextWindowSize({300 * sx, 0});
                ImGui::Begin("info", nullptr, fl | ImGuiWindowFlags_AlwaysAutoResize);
                if (app.bold) ImGui::PushFont(app.bold, 0);
                ImGui::TextUnformatted(s.name());
                if (app.bold) ImGui::PopFont();
                ImGui::SameLine();
                ImGui::TextDisabled("%s", s.scale());
                ui::note(s.info());
                s.overlayNote();
                if (ren.textures.missing && (cur == SceneUniverse || cur == SceneBuild))
                    ui::note(
                        "The maps of the planets are not installed, thus these surfaces are not real. The "
                        "file README.md tells you how to get the maps.");
                ImGui::TextDisabled("%.0f FPS   F1: help   H: hide the menu", hidden ? 60. : fps);
                ImGui::End();
                if (help) {
                    ImGui::SetNextWindowPos({W / 2, H / 2}, ImGuiCond_Appearing, {.5f, .5f});
                    ImGui::Begin("Help", &help,
                                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse);
                    const bool next = s.zoomIn() >= 0 || s.zoomOut() >= 0; // not all scenes have one
                    ImGui::Text("Drag: turn the camera\n"
                                "Wheel: zoom%s\n"
                                "Click: select an object\n"
                                "Space: play or pause\n"
                                ", and . : slower or faster\n"
                                "R G M P L: radiation, gravity, magnetic, paths, labels\n"
                                "T: plate tectonics\n"
                                "H: hide the menu     F11: full screen     F5: load the shaders again\n\n"
                                "Time slider: drag it to go to any time. If the time is not calculated yet,\n"
                                "the program calculates all steps up to it.",
                                next ? ". At the limit, the wheel goes to the next scale." : "");
                    if (*s.keyHelp()) {
                        ImGui::Separator();
                        ImGui::TextUnformatted(s.keyHelp());
                    }
                    ImGui::End();
                }
            }
            fade = std::max(0.f, fade - float(dt) * 2.2f);
            if (fade > 0 && !hidden)
                ImGui::GetForegroundDrawList()->AddRectFilled({0, 0}, {float(ww), float(wh)},
                                                              IM_COL32(0, 0, 0, int(fade * fade * 255)));
            ImGui::Render();
            glBindFramebuffer(GL_FRAMEBUFFER, hidden ? shotFbo : 0);
            glViewport(0, 0, ww, wh);
            glDisable(GL_DEPTH_TEST);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            glDisable(GL_SCISSOR_TEST);
            if (!hidden)
                glfwSwapBuffers(win);
            else
                glFinish(); // without a monitor, nothing else stops the program from sending too many frames
            ++frame;
            if (!robot.picture.empty()) save(robot.picture);
            if (hidden && !o.tour && !robot.active()) {
                if (frame == 2) ren.textures.waitAll();
                if (frame == 6) {
                    glFinish();
                    t0 = glfwGetTime();
                }
                int want = std::max(o.frames, 12);
                if (frame >= want && !s.busy()) {
                    glFinish();
                    double ms = (glfwGetTime() - t0) * 1000 / std::max(1, frame - 6);
                    save(o.shot);
                    printf("%s: %.1f ms per frame, shader errors %d, OpenGL errors %d\n", s.name(), ms,
                           Shader::errorCount(), glErrors);
                    code = Shader::errorCount() || glErrors;
                    break;
                }
            } else if (!hidden && o.frames && frame >= o.frames) {
                printf("%.0f FPS, shader errors %d, OpenGL errors %d\n", fps, Shader::errorCount(), glErrors);
                break;
            }
        }
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwTerminate();
    return code;
}
