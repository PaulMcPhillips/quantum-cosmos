// The game "Quantum Cosmos": all scales, from quarks to galaxies.
// This file reads the options, makes the menus around the picture and runs the main loop. Each scale is a
// "Scene". The simulations and the pictures are in the engine (folder "engine").
#include "engine/platform/robot.h"
#include "engine/platform/window.h"
#include "engine/ui/labels.h"
#include "engine/ui/theme.h"
#include "missions.h"
#include "scene.h"
#include "engine/core/wikitext.h"
#include "engine/ui/wiki.h"
#include "tour.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
using namespace qc;

// The command-line options. They let a test open any scene at any time and save a picture.
struct Options {
    int scene = SceneUniverse, frames = 0, w = 1600, h = 900;
    std::string shot, focus;
    double time = -1e300, dist = 0, yaw = 99, pitch = 99, rate = 0, simulate = 0;
    std::string overlay;
    bool noUi = false, tour = false;
    bool film = false; // start the guided tour at once
    int stop = 0;      // the tour starts at this stop. It helps a test to make a picture.
    double wheel = 0;
    int preset = -1;
    std::string play;  // steps for the robot
    std::string saves; // folder for the systems and the results of the player
    double scale = 0;  // size of the menus. 0 = as the display scale of Windows
    int quality = -1;  // hold this quality, 0 (least work) to 4. -1 = the program chooses
};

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

static const SceneName sceneNames[] = {{"Nucleus", "nucleus"},   {"Atom", "atom"},
                                       {"Wave", "wave"},         {"Molecules", "molecules"},
                                       {"Proteins", "proteins"}, {"Life", "life"},
                                       {"Cell", "cell"},         {"Tissue", "tissue"},
                                       {"Worm", "worm"},         {"Evolution", "evolution"},
                                       {"Forge", "forge"},       {"Planet formation", "formation"},
                                       {"Universe", "universe"}, {"Black hole", "blackhole"},
                                       {"Galaxies", "galaxies"}, {"Sandbox", "sandbox"}};
static_assert(std::size(sceneNames) == SceneCount);

// Changes "universe" or "7" to the number of the scene.
static int sceneNumber(const std::string &text) {
    for (int i = 0; i < SceneCount; ++i)
        if (text == sceneNames[i].option) return i;
    // A number also selects a scene. Any other text was a mistake, for example a name with a capital
    // letter. Name the scenes and stop: before, such a text gave scene 0 without a word.
    if (!text.empty() && text.find_first_not_of("0123456789") == std::string::npos)
        return std::clamp(atoi(text.c_str()), 0, int(SceneCount) - 1);
    printf("Unknown scene \"%s\". The names are:", text.c_str());
    for (int i = 0; i < SceneCount; ++i) printf(" %s", sceneNames[i].option);
    printf("\n");
    std::exit(1);
}

// Real time in seconds, for measurements
static double seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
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
        else if (a == "--film")
            o.film = true;
        else if (a == "--stop")
            o.stop = atoi(next());
        else if (a == "--preset")
            o.preset = atoi(next());
        else if (a == "--play")
            o.play = next();
        else if (a == "--saves")
            o.saves = next();
        else if (a == "--scale")
            o.scale = atof(next());
        else if (a == "--quality")
            o.quality = std::clamp(atoi(next()), 0, 4);
        else if (a == "--size")
            sscanf(next(), "%dx%d", &o.w, &o.h);
        else if (a == "--version") {
            // CMake writes QC_VERSION from the line project(... VERSION ...) in CMakeLists.txt.
            printf("Quantum Cosmos %s\n", QC_VERSION);
            return 0;
        } else {
            printf(
                "Options: --scene NAME or 0..%d  --focus NAME  --time T  --dist D  --yaw A  --pitch A  "
                "--rate R  "
                "--overlay rgmtcf  --simulate SECONDS  --frames N  --shot FILE.png  --size WxH  --no-ui  "
                "--preset N  --film (the guided tour)  --stop N (the tour starts here)  --tour (opens all "
                "scenes, for a test)  --wheel V (turns the wheel, for a "
                "test)  --play FILE (a robot uses the menus, see engine/platform/robot.h)  --saves FOLDER  "
                "--scale 1.5 (size of the menus)  --quality N (0 to 4)  --version\n",
                SceneCount - 1);
            return a == "--help" ? 0 : 1;
        }
    }
    const bool hidden = !o.shot.empty() || o.tour || !o.play.empty();
    Window win;
    if (!win.open({"Quantum Cosmos", o.w, o.h, hidden, o.scale})) return 1;
    int code = 0;
    {
        Renderer ren;
        AtomData atoms;
        if (!atoms.load(findPath("data"))) {
            // All small scales need this data, thus the program cannot continue.
            const char *why =
                "The folder \"data\" is missing or not complete. Unpack the complete zip file into a folder, "
                "and start the program there.\n\nFor developers: python tools/fetch_data.py atoms";
            hidden ? void(printf("%s\n", why)) : messageBox("Quantum Cosmos", why);
            return 1;
        }
        App app{ren, atoms};
        app.focus = o.focus;
        if (o.quality >= 0) {
            app.quality.automatic = false;
            app.quality.level = o.quality;
        }
        // A test must not change the results of the player.
        std::error_code none;
        app.saves = !o.saves.empty() ? o.saves
                    : hidden         ? utf8(std::filesystem::temp_directory_path(none) / "QuantumCosmos-test")
                                     : utf8(std::filesystem::path(findPath("data")).parent_path() / "saves");
        const float sx = win.scale;
        ui::applyTheme(sx);
        ImGui::GetStyle().Colors[ImGuiCol_WindowBg].w = .88f; // the picture is visible behind the menus
        addMissionSystems();
        ScenePtr scenes[SceneCount],
            otherMethod; // the scene "Planet formation" has two methods, thus two scenes
        ScenePtr (*make[SceneCount])(App &) = {makeNucleus,  makeAtom,      makeWave,   makeMolecules,
                                               makeProteins, makeLife,      makeCell,   makeTissue,
                                               makeWorm,     makeEvolution, makeForge,  makeFormation,
                                               makeUniverse, makeBlackHole, makeMerger, makeBuild};
        int cur = o.scene;
        float fade = 1;
        bool ui = !o.noUi, help = false;
        double exposure = 1, contrast = 1, saturation = 1;
        double sharp = 1; // "Resolution scale": the pixels of the picture for each pixel of the window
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
                    win.message(std::string("The scene \"") + sceneNames[i].button + "\" starts",
                                "The first time, the graphics driver needs some seconds.");
                scenes[i] = make[i](app);
            }
            Space &s = scenes[i]->space();
            if (!s.ready || app.forgeElement || (app.toForge && i == SceneForge)) {
                s.start();
                s.ready = true;
            }
            cur = i;
            fade = 1;
        };
        open(cur);
        {
            Space &s = scenes[cur]->space();
            if (o.preset >= 0) s.choose(o.preset);
            if (o.dist > 0) s.cam.setDist(o.dist);
            if (o.yaw < 90) s.cam.yaw = o.yaw;
            if (o.pitch < 90) s.cam.pitch = o.pitch;
            if (o.rate > 0) { // a speed on the command line is a command, thus it stops the automatic one
                s.followZoom = false;
                s.rate = o.rate;
            }
            if (o.time > -1e299) s.seek(o.time);
            if (hidden)
                for (double t = 0; t < o.simulate; t += 1 / 60.) {
                    app.wall += 1 / 60.;
                    s.update(1 / 60.);
                }
        }
        // The guided tour: a film from the quark to the galaxy with captions and a ruler of the sizes.
        Tour tour;
        if (o.film) {
            tour.start(app, ui, o.stop);
            ui = false;
        }
        double wheelLimit = 0;
        int frame = 0;
        double t0 = 0;
        double last = 0, slowest = 0; // the time of the last frame and the longest frame, s
        dvec2 press{0, 0};
        bool drag = false; // the mouse turns the camera
        int held = -1;     // the scene that uses the left mouse button now, or -1
        int arrive = 0;    // 1: the wheel zooms into the next scene, -1: it zooms out to the next scene
        Robot robot;
        if (!o.play.empty()) {
            robot.load(o.play);
            robot.status = [&] {
                Space &q = scenes[cur]->space();
                return std::string(q.name()) + ": " + q.timeText(q.now()) +
                       (q.playing ? ", playing" : ", paused") + ", " + q.rateText();
            };
            robot.brightness = [&](int x, int y, int w, int h) { return win.brightness(x, y, w, h); };
        }
        while (!win.closing()) {
            if (!win.beginFrame()) continue; // the window is minimised
            const double dt = win.dt;
            const int ww = win.w, wh = win.h;
            app.wall += dt;
            // Watches the frame rate and lowers the quality when the picture cannot keep up.
            // A hidden window (the tour, the robot) runs as fast as it can, thus it never lowers.
            if (!win.hidden) app.quality.watch(win.took, uint32_t(cur));
            if (o.tour) { // test: opens each scene, changes the overlays, moves the time slider and zooms
                int step = frame % 24, i = frame / 24;
                if (i >= SceneCount * 2) {
                    printf("Tour complete: %d scenes, shader errors %d, OpenGL errors %d\n", SceneCount * 2,
                           Shader::errorCount(), win.errors);
                    code = Shader::errorCount() || win.errors;
                    break;
                }
                if (step == 0) app.go(i % SceneCount);
                Space &q = scenes[cur]->space();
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
                    auto &c = scenes[r]->space().cam;
                    c.setDist(arrive > 0 ? std::min(c.maxDist * .7, c.dist * 1.8)
                                         : std::max(c.minDist * 1.5, c.dist * .5));
                    if (r != SceneUniverse) c.wantDist = c.dist * (arrive > 0 ? .55 : 2);
                    arrive = 0;
                }
            }
            Scene &scene = *scenes[cur];
            Space &s = scene.space();
            if (tour.running()) {
                tour.update(app, cur, s, dt);
                if (!tour.running()) ui = tour.menus(); // the last stop is over
            }
            ImGuiIO &io = ImGui::GetIO();
            win.beginMenus();
            if (!o.play.empty()) {
                if (frame == 0) ren.textures.waitAll();
                // The maps load in the background. The robot is faster than a player, thus it must wait for
                // them.
                if (!robot.update(s.busy() || !ren.textures.idle(), s.growing())) {
                    printf("Shader errors %d, OpenGL errors %d\n", Shader::errorCount(), win.errors);
                    code = Shader::errorCount() || win.errors || robot.errors;
                    ImGui::EndFrame();
                    break;
                }
            }
            ImGui::NewFrame();
            app.labels.clear();
            app.texts.clear();
            // The pixels of the picture for each pixel of the window: what the user asked for, times what the
            // level of the quality allows. All that goes from the window to the picture uses this number.
            ren.renderScale = float(std::clamp(sharp, .5, 2.) * app.quality.sharpness());
            ren.resize(int(ww * ren.renderScale), int(wh * ren.renderScale));
            // The menus cover the edges of the window: the info box on the left, the panel on the right, and
            // the two bars.
            app.covered = ui ? vec4(320, 60, 350, 90) * float(sx) : vec4(0);
            s.cam.smooth(dt);
            s.paceByZoom(); // the speed of the clock follows the zoom, when the user asked for it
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
                if (wheel != 0 && !s.wheel(v, mouse, wheel, io.KeyCtrl)) {
                    double f = std::exp(-wheel * .17), nd = s.cam.wantDist * f;
                    bool in = nd<s.cam.minDist, out = nd> s.cam.maxDist;
                    s.cam.wantDist = nd;
                    wheelLimit = in || out ? wheelLimit + std::abs(wheel) : 0;
                    if (wheelLimit > 5) {
                        int n = in ? scene.zoomIn() : scene.zoomOut();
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
            if (!io.WantTextInput && tour.running()) {
                // While the tour runs, the keys belong to the tour.
                if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) tour.finish(app);
                if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, false)) tour.skip(app, 1);
                if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false)) tour.skip(app, -1);
                if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) tour.pause();
                if (ImGui::IsKeyPressed(ImGuiKey_F11, false)) win.fullScreen();
                if (!tour.running()) ui = tour.menus();
            } else if (!io.WantTextInput) {
                if (ImGui::IsKeyPressed(ImGuiKey_Space)) s.playing = !s.playing;
                if (ImGui::IsKeyPressed(ImGuiKey_H)) ui = !ui;
                if (ImGui::IsKeyPressed(ImGuiKey_R)) app.ov.radiation = !app.ov.radiation;
                if (ImGui::IsKeyPressed(ImGuiKey_G)) app.ov.gravity = !app.ov.gravity;
                if (ImGui::IsKeyPressed(ImGuiKey_M)) app.ov.magnetic = !app.ov.magnetic;
                if (ImGui::IsKeyPressed(ImGuiKey_P)) app.ov.paths = !app.ov.paths;
                if (ImGui::IsKeyPressed(ImGuiKey_L)) app.ov.labels = !app.ov.labels;
                if (ImGui::IsKeyPressed(ImGuiKey_T) && scene.hasPlates()) app.ov.plates = !app.ov.plates;
                if (ImGui::IsKeyPressed(ImGuiKey_F1)) help = !help;
                // F2 opens the wiki: all articles about the physics, the scenes and the editor.
                if (ImGui::IsKeyPressed(ImGuiKey_F2))
                    *ui::wikiShown() ? void(*ui::wikiShown() = false)
                                     : ui::wikiShow(wiki::articleOf(sceneNames[cur].option));
                scene.keys();
                if (ImGui::IsKeyPressed(ImGuiKey_F5)) Shader::reloadAll();
                // The keys for faster and slower are a command of the user, thus they switch the
                // automatic speed off. Without this, the next picture would undo the key.
                if (ImGui::IsKeyPressed(ImGuiKey_Period)) {
                    s.rate = std::min(s.rateMax(), s.rate * 2);
                    s.followZoom = false;
                }
                if (ImGui::IsKeyPressed(ImGuiKey_Comma)) {
                    s.rate = std::max(s.rateMin(), s.rate / 2);
                    s.followZoom = false;
                }
                if (ImGui::IsKeyPressed(ImGuiKey_F11, false)) win.fullScreen();
                // Esc first stops the tool of the scene. If there is no tool in use, it leaves the full
                // screen.
                if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !s.cancel() && win.isFull())
                    win.fullScreen();
            }
            ren.textures.pump();
            ren.vignette = .25f;
            ren.contrast = ren.saturation = 1;
            ren.begin(v, s.background());
            s.draw(v);
            ren.exposure *= float(exposure);
            ren.contrast *= float(contrast);
            ren.saturation *= float(saturation);
            ren.finish(ww, wh, win.target);
            ui::drawTexts(ImGui::GetBackgroundDrawList(), app.texts, {0, 0}, 1 / ren.renderScale);
            ui::drawLabels(ImGui::GetBackgroundDrawList(), app.labels, {0, 0}, 1 / ren.renderScale);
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
                float need = (scene.hasPlates() ? 402 : 340) * sx;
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
                if (scene.hasPlates()) {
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
                if (ImGui::Button("Tour")) {
                    tour.start(app, ui);
                    ui = false;
                }
                ImGui::SetItemTooltip("A guided film from the quark to the galaxy");
                ImGui::SameLine();
                double t = s.now(), lo = s.tMin(), hi = s.tMax();
                ImGui::AlignTextToFramePadding();
                ImGui::Text("%s", s.timeText(t).c_str());
                if (s.busy()) {
                    ImGui::SameLine();
                    ImGui::TextColored({1, .8f, .3f, 1}, "calculating...");
                }
                // A scene with a viewPeriod() can set its own speed from the zoom. The switch for that
                // stands beside the slider, and it takes the slider out of the hands of the user.
                const bool canFollow = s.viewPeriod() > 0;
                ImGui::SameLine(ImGui::GetContentRegionMax().x - (canFollow ? 690 : 560) * sx);
                if (canFollow) {
                    ImGui::Checkbox("Zoom sets the speed", &s.followZoom);
                    ImGui::SetItemTooltip("The clock follows the camera: hours on a planet, years in the "
                                          "system, millions of years between the galaxies");
                    ImGui::SameLine();
                }
                double lr = std::log10(s.rate), l0 = std::log10(s.rateMin()), l1 = std::log10(s.rateMax());
                ImGui::TextDisabled("Speed");
                ImGui::SameLine();
                ImGui::SetNextItemWidth(190 * sx);
                // A scene without a viewPeriod() has no such switch, thus its slider must always work.
                ImGui::BeginDisabled(canFollow && s.followZoom);
                // "AlwaysClamp" keeps a value that the user types (Ctrl + click) inside of the limits
                if (ImGui::SliderScalar("##rate", ImGuiDataType_Double, &lr, &l0, &l1, "",
                                        ImGuiSliderFlags_AlwaysClamp))
                    s.rate = std::pow(10, lr);
                ImGui::EndDisabled();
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
                scene.panel();
                ui::title("Image");
                ui::slide("Exposure", &exposure, .1, 5, "%.2f", true);
                ui::slide("Contrast", &contrast, .6, 1.8, "%.2f");
                ui::slide("Colour strength", &saturation, 0, 2, "%.2f");
                float q = float(sharp);
                ImGui::TextDisabled("Resolution scale");
                ImGui::SetNextItemWidth(-1);
                if (ImGui::SliderFloat("##rs", &q, .5f, 2, "%.2f")) sharp = q;
                double fv = s.cam.fov * 57.29578;
                if (ui::slide("Field of view (degrees)", &fv, 10, 100, "%.0f")) s.cam.fov = fv / 57.29578;
                ImGui::Checkbox("Smooth edges", &ren.fxaa);
                ImGui::End();
                // ---- information box
                ImGui::SetNextWindowPos({pad, top + pad});
                ImGui::SetNextWindowSize({300 * sx, 0});
                ImGui::Begin("info", nullptr, fl | ImGuiWindowFlags_AlwaysAutoResize);
                ImGui::PushFont(ui::bold, 18 * sx);
                ImGui::TextUnformatted(s.name());
                ImGui::PopFont();
                ImGui::SameLine();
                ImGui::TextDisabled("%s", s.scale());
                ui::note(s.info());
                scene.overlayNote();
                if (ren.textures.missing && (cur == SceneUniverse || cur == SceneBuild))
                    ui::note(
                        "The maps of the planets are not installed, thus these surfaces are not real. The "
                        "README file in the folder of the program tells you how to get the maps.");
                // A link to the article of this scene. The wiki opens beside the picture.
                {
                    const std::string id = wiki::articleOf(sceneNames[cur].option);
                    if (wiki::find(id)) {
                        ImGui::TextDisabled("Wiki:");
                        ImGui::SameLine();
                        ui::wikiLink(id.c_str(), "about this scene");
                    }
                }
                ImGui::TextDisabled("%.0f FPS   F1: help   F2: wiki   H: hide the menu",
                                    hidden ? 60. : win.fps);
                ImGui::End();
                if (help) {
                    ImGui::SetNextWindowPos({W / 2, H / 2}, ImGuiCond_Appearing, {.5f, .5f});
                    ImGui::Begin("Help", &help,
                                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse);
                    const bool next = scene.zoomIn() >= 0 || scene.zoomOut() >= 0; // not all scenes have one
                    ImGui::Text("Drag: turn the camera\n"
                                "Wheel: zoom%s\n"
                                "Click: select an object\n"
                                "Space: play or pause\n"
                                ", and . : slower or faster\n"
                                "R G M P L: radiation, gravity, magnetic, paths, labels\n"
                                "T: plate tectonics\n"
                                "H: hide the menu     F11: full screen     F5: load the shaders again\n"
                                "Escape: end the tour, the year view or the tool, then the full screen\n\n"
                                "Time slider: drag it to go to any time. If the time is not calculated yet,\n"
                                "the program calculates all steps up to it.",
                                next ? ". At the limit, the wheel goes to the next scale." : "");
                    if (*scene.keyHelp()) {
                        ImGui::Separator();
                        ImGui::TextUnformatted(scene.keyHelp());
                    }
                    ImGui::Separator();
                    if (ImGui::Button("Open the wiki (F2)"))
                        ui::wikiShow(wiki::articleOf(sceneNames[cur].option));
                    // The version helps when somebody reports a fault.
                    ImGui::SameLine();
                    ImGui::TextDisabled("Quantum Cosmos " QC_VERSION);
                    ImGui::End();
                }
                ui::wikiWindow(sx);
            }
            tour.draw(s, float(ww), float(wh), sx);
            fade = std::max(0.f, fade - float(dt) * 2.2f);
            if (fade > 0 && !hidden)
                ImGui::GetForegroundDrawList()->AddRectFilled({0, 0}, {float(ww), float(wh)},
                                                              IM_COL32(0, 0, 0, int(fade * fade * 255)));
            win.endFrame();
            ++frame;
            if (!robot.picture.empty()) win.save(robot.picture);
            if (hidden && !o.tour && !robot.active()) {
                if (frame == 2) ren.textures.waitAll();
                if (frame == 6) {
                    glFinish();
                    t0 = last = seconds();
                } else if (frame > 6) {
                    // The mean hides a program that stands still for a moment, thus the longest frame counts
                    // too.
                    const double now = seconds();
                    slowest = std::max(slowest, now - last);
                    last = now;
                }
                int want = std::max(o.frames, 12);
                if (frame >= want && !s.busy() && !s.growing()) {
                    glFinish();
                    double ms = (seconds() - t0) * 1000 / std::max(1, frame - 6);
                    win.save(o.shot);
                    printf("%s: %.1f ms per frame, slowest %.0f ms, shader errors %d, OpenGL errors %d\n",
                           s.name(), ms, slowest * 1000, Shader::errorCount(), win.errors);
                    code = Shader::errorCount() || win.errors;
                    break;
                }
            } else if (!hidden && o.frames && frame >= o.frames) {
                printf("%.0f FPS, shader errors %d, OpenGL errors %d\n", win.fps, Shader::errorCount(),
                       win.errors);
                break;
            }
        }
    }
    return code;
}
