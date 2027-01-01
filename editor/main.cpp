// The main program of the editor: the window, the panels and the main loop.
#include "editor.h"
#include "engine/ui/quality.h"
#include "engine/ui/wiki.h"
#include "engine/ui/theme.h"
#include "imgui_internal.h" // the editor builds its layout with the dock builder
#include <algorithm>
#include <filesystem>
#include <cstring>
using namespace qc;

namespace fs = std::filesystem;

namespace qc {
void Editor::say(const std::string &text, int kind) {
    notes.push_back({engine.wall, kind, text});
    if (notes.size() > 400) notes.erase(notes.begin());
    ui::toast(text, kind);
    status = text;
}

std::string worldFolder() {
    std::error_code e;
    const char *home = getenv("USERPROFILE");
    fs::path p = home ? fs::path(home) / "Documents" / "Quantum Cosmos"
                      : fs::temp_directory_path(e) / "Quantum Cosmos";
    fs::create_directories(p, e);
    return utf8(p);
}

// ---------------------------------------------------------------- actions
// A star with one planet: a new world shows at once what the editor does.
void Editor::exampleWorld() {
    Space *s = space();
    if (!s) return;
    const auto types = s->objectTypes();
    auto add = [&](const char *want, const char *name, dvec3 place, dvec3 speed) {
        for (auto &t : types)
            if (t.name == std::string(want)) {
                const uint32_t id = world.addObject(*s, t, name);
                Object *o = s->plan.find(id);
                o->point("place", dvec3(0)) = place;
                o->point("speed", dvec3(0)) = speed;
                return;
            }
    };
    add("Star", "Star", {0, 0, 0}, {0, 0, 0});
    add("Rocky planet", "Planet", {1.496e8, 0, 0}, {0, 29.78, 0});
    s->start();
    s->cam.target = {0, 0, 0};
    s->cam.setDist(3.4e8);
    world.dirty = false;
}

void Editor::newWorld(const std::string &type) {
    world.start(type);
    object = 0;
    playing = false;
    series.clear();
    say("New world: " + std::string(findSpaceType(type) ? findSpaceType(type)->name : type));
}

void Editor::openFile(const std::string &path) {
    std::string error;
    if (world.open(path, error)) {
        object = 0;
        playing = false;
        series.clear();
        lastFile = path;
        say("Opened " + fs::path(path).filename().string(), 1);
        if (!error.empty()) {
            // This version does not know a part of the file. The next save must not write over the file, or
            // that part is lost. Without a file name, the editor makes a new file.
            world.file.clear();
            say("Only a part of this file opened. " + error, 2);
        }
    } else
        say("The file does not open: " + error, 3);
}

void Editor::saveFile(bool askName) {
    std::string path = world.file;
    if (askName || path.empty()) {
        std::string name = world.spaces.empty() ? "world" : world.spaces.front()->plan.name;
        for (char &c : name)
            if (!isalnum(uint8_t(c))) c = '-';
        path = (fs::path(worldFolder()) / (name + ".world.json")).string();
        for (int i = 2; fs::exists(path) && i < 99; ++i)
            path = (fs::path(worldFolder()) / (name + "-" + std::to_string(i) + ".world.json")).string();
    }
    if (world.save(path)) {
        lastFile = path;
        say("Saved as " + fs::path(path).filename().string(), 1);
    } else
        say("The file does not save.", 3);
}

void Editor::addSpace(const std::string &type) {
    world.mark("Add a space");
    const uint32_t id = world.add(type, 0);
    if (!id) return;
    world.active = id;
    object = 0;
    if (Space *s = space()) {
        s->start();
        s->ready = true;
    }
    say("Added the space " + std::string(findSpaceType(type)->name));
}

void Editor::addObject(const ObjectType &t) {
    Space *s = space();
    if (!s) return;
    world.mark("Add an object");
    object = world.addObject(*s, t);
    s->start(); // the simulation starts again with the new object
    say("Added " + t.name);
}

void Editor::deleteSelected() {
    Space *s = space();
    if (s && object) {
        world.mark("Remove an object");
        world.removeObject(*s, object);
        object = 0;
        s->start();
        say("Removed the object");
    } else if (s && world.spaces.size() > 1) {
        world.mark("Remove a space");
        world.remove(s->plan.id);
        if (Space *q = space())
            if (!q->ready) {
                q->start();
                q->ready = true;
            }
        say("Removed the space");
    }
}

void Editor::duplicateObject() {
    Space *s = space();
    if (!s || !object) return;
    for (auto &o : s->plan.objects)
        if (o.id == object) {
            world.mark("Copy an object");
            Object copy = o;
            copy.name += " (copy)";
            copy.point("place", dvec3(0)) += dvec3(s->reach() * .05, 0, 0);
            uint32_t id = 1;
            for (auto &q : s->plan.objects) id = std::max(id, q.id + 1);
            copy.id = id;
            s->plan.objects.push_back(copy);
            object = id;
            s->start();
            say("Copied the object");
            return;
        }
}

void Editor::restart() {
    if (Space *s = space()) {
        s->restart();
        s->ready = true;
        for (auto &q : series) {
            q.time.clear();
            q.value.clear();
        }
        say("The simulation starts again");
    }
}

void Editor::focusOnSelection() {
    Space *s = space();
    if (!s) return;
    Spot spot;
    if (object && s->spot(object, spot)) {
        s->cam.target = spot.place;
        if (spot.radius > 0) s->cam.wantDist = std::max(spot.radius * 6, s->cam.minDist * 2);
    } else {
        s->cam.target = {0, 0, 0};
        s->cam.wantDist = s->reach() * 2;
    }
}

// Writes a change at the present time, or changes the start when the clock is at zero.
void Editor::record(const std::string &item, const Value &v, uint32_t who) {
    Space *s = space();
    if (!s) return;
    const double t = s->now();
    if (t <= s->tMin() + 1e-12) { // at the start: the value belongs to the plan
        if (who)
            for (auto &o : s->plan.objects) {
                if (o.id != who) continue;
                o.values[item] = v;
                s->start();
            }
        else
            s->plan.values[item] = v;
        return;
    }
    // Later: the change belongs to the time line. The simulation then repeats it after a new start.
    for (auto &c : s->plan.changes)
        if (c.object == who && c.item == item && std::abs(c.time - t) < 1e-9) {
            c.value = v;
            return;
        }
    Change c;
    c.time = t;
    c.object = who;
    c.item = item;
    c.value = v;
    s->plan.changes.push_back(c);
    std::sort(s->plan.changes.begin(), s->plan.changes.end(),
              [](const Change &a, const Change &b) { return a.time < b.time; });
    world.dirty = true;
    say("Change at " + s->timeText(t) + ": " + item);
}
} // namespace qc

// ---------------------------------------------------------------- the layout
// Puts the panels in their places the first time. Later, the file layout.ini keeps the places of the user.
static void buildLayout(ImGuiID id) {
    ImGui::DockBuilderRemoveNode(id);
    ImGui::DockBuilderAddNode(id, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(id, ImGui::GetMainViewport()->WorkSize);
    ImGuiID left, right, bottom, leftBottom, centre;
    left = ImGui::DockBuilderSplitNode(id, ImGuiDir_Left, .20f, nullptr, &centre);
    right = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Right, .26f, nullptr, &centre);
    bottom = ImGui::DockBuilderSplitNode(centre, ImGuiDir_Down, .30f, nullptr, &centre);
    leftBottom = ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, .45f, nullptr, &left);
    ImGui::DockBuilderDockWindow("World", left);
    ImGui::DockBuilderDockWindow("Library", leftBottom);
    ImGui::DockBuilderDockWindow("Inspector", right);
    // The wiki is a tab beside the view: an article needs the wide part of the window.
    ImGui::DockBuilderDockWindow("Wiki", centre);
    ImGui::DockBuilderDockWindow("View", centre);
    ImGui::DockBuilderDockWindow("Time line", bottom);
    ImGui::DockBuilderDockWindow("Charts", bottom);
    ImGui::DockBuilderDockWindow("Console", bottom);
    ImGui::DockBuilderFinish(id);
}

// The row of buttons above the view: play, pause, step, restart and the speed.
static void toolbar(Editor &ed, float height) {
    Space *s = ed.space();
    ImGui::BeginChild("toolbar", {0, height}, 0, ImGuiWindowFlags_NoScrollbar);
    const float pad = 6 * ui::unit();
    ImGui::SetCursorPos({pad, (height - ImGui::GetFrameHeight()) * .5f});
    const bool play = ed.playing;
    if (ui::iconButton(play ? ICON_PAUSE : ICON_PLAY, play ? "Pause (Space)" : "Play (Space)", play,
                       ui::col::good))
        ed.playing = !ed.playing;
    ImGui::SameLine(0, 4 * ui::unit());
    if (ui::iconButton(ICON_NEXT, "One step (N)")) {
        ed.step = true;
        ed.playing = false;
    }
    ImGui::SameLine(0, 4 * ui::unit());
    if (ui::iconButton(ICON_REFRESH, "Back to the start (Ctrl+R)")) ed.restart();
    ImGui::SameLine(0, 4 * ui::unit());
    if (ui::iconButton(ICON_HISTORY, "Start again at the end", ed.loop)) ed.loop = !ed.loop;
    ImGui::SameLine(0, 14 * ui::unit());
    if (s) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(s->timeText(s->now()).c_str());
        ImGui::SameLine(0, 14 * ui::unit());
        ImGui::TextDisabled("Speed");
        ImGui::SameLine(0, 6 * ui::unit());
        ImGui::SetNextItemWidth(160 * ui::unit());
        double r = s->rate, lo = s->rateMin(), hi = s->rateMax();
        if (ImGui::SliderScalar("##rate", ImGuiDataType_Double, &r, &lo, &hi, "",
                                ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp)) {
            s->rate = r;
            s->followZoom = false; // a command of the user: from now on the zoom does not set the speed
        }
        if (s->viewPeriod() > 0) { // only some spaces know the speed that fits to the zoom
            ImGui::SameLine(0, 4 * ui::unit());
            if (ui::iconButton(ICON_ZOOM, "The zoom sets the speed", s->followZoom))
                s->followZoom = !s->followZoom;
        }
        ImGui::SameLine(0, 8 * ui::unit());
        ImGui::TextDisabled("%s", s->rateText().c_str());
    }
    // The right side: the buttons for the overlays
    const float need = 210 * ui::unit();
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - need));
    auto &ov = ed.engine.ov;
    if (ui::iconButton(ICON_BOLT, "Radiation", ov.radiation, ui::col::warn)) ov.radiation = !ov.radiation;
    ImGui::SameLine(0, 4 * ui::unit());
    if (ui::iconButton(ICON_GLOBE, "Gravity", ov.gravity, ui::col::accent)) ov.gravity = !ov.gravity;
    ImGui::SameLine(0, 4 * ui::unit());
    if (ui::iconButton(ICON_PULSE, "Magnetic field", ov.magnetic, ui::col::violet))
        ov.magnetic = !ov.magnetic;
    ImGui::SameLine(0, 4 * ui::unit());
    if (ui::iconButton(ICON_PLACE, "Paths", ov.paths, ui::col::good)) ov.paths = !ov.paths;
    ImGui::SameLine(0, 4 * ui::unit());
    if (ui::iconButton(ICON_TAG, "Names", ov.labels, ui::col::good)) ov.labels = !ov.labels;
    ImGui::SameLine(0, 4 * ui::unit());
    if (ui::iconButton(ICON_MOVE, "Handles on the selected object", ed.showHandles))
        ed.showHandles = !ed.showHandles;
    ImGui::EndChild();
}

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    std::string openPath, shot, play, tour, panel, startType;
    bool demo = false;
    int w = 1700, h = 980, frames = 0;
    double scale = 0;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&] { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--open")
            openPath = next();
        else if (a == "--shot")
            shot = next();
        else if (a == "--play")
            play = next();
        else if (a == "--frames")
            frames = atoi(next());
        else if (a == "--scale")
            scale = atof(next());
        else if (a == "--tour")
            tour = next();
        else if (a == "--demo")
            demo = true;
        else if (a == "--panel")
            panel = next();
        else if (a == "--space")
            startType = next();
        else if (a == "--size")
            sscanf(next(), "%dx%d", &w, &h);
        else if (a == "--version") {
            // CMake writes QC_VERSION from the line project(... VERSION ...) in CMakeLists.txt.
            printf("Cosmos Editor %s\n", QC_VERSION);
            return 0;
        } else {
            printf("Options: --open FILE  --shot FILE.png  --size WxH  --frames N  --scale S  --play FILE  "
                   "--tour "
                   "NAME (opens every kind of space, saves and opens a file: a test)  --version\n");
            return a == "--help" ? 0 : 1;
        }
    }
    const bool hidden = !shot.empty() || !play.empty() || !tour.empty();
    Window win;
    if (!win.open({"Cosmos Editor", w, h, hidden, scale})) return 1;
    Renderer ren;
    AtomData atoms;
    if (!atoms.load(findPath("data"))) {
        const char *why =
            "The folder \"data\" is missing or not complete. Unpack the complete zip file into a folder, and "
            "start the program there.\n\nFor developers: python tools/fetch_data.py atoms";
        hidden ? void(printf("%s\n", why)) : messageBox("Cosmos Editor", why);
        return 1;
    }
    Engine engine{ren, atoms};
    Editor ed{engine, win};
    ui::applyTheme(win.scale);
    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    static std::string ini = (fs::path(worldFolder()) / "layout.ini").string();
    if (!hidden) io.IniFilename = ini.c_str();
    if (!openPath.empty())
        ed.openFile(openPath);
    else
        ed.newWorld(startType.empty() ? "gravity" : startType);
    if (ed.world.spaces.size() == 1 && ed.world.spaces.front()->plan.objects.empty()) ed.exampleWorld();
    if (!tour.empty()) ed.playing = true;
    if (demo) { // a picture for the documentation: an object is selected and the clock runs
        ed.playing = true;
        if (Space *q = ed.space()) {
            if (!q->plan.objects.empty()) ed.object = q->plan.objects.back().id;
            q->rate = q->rateMax() > 1e6 ? 3600 * 24 * 9 : q->rate;
        }
    }
    bool first = true;
    int frame = 0, part = 0;
    int code = 0;
    bool qualityOpen = false; // the window under View > Picture quality
    while (!win.closing()) {
        if (!win.beginFrame()) continue;
        const double dt = win.dt;
        engine.wall += dt;
        // Watches the frame rate and lowers the quality when the picture cannot keep up.
        if (!win.hidden) engine.quality.watch(win.took, ed.world.active);
        win.beginMenus();
        // The test opens each kind of space, runs it and uses the panels.
        if (!tour.empty()) {
            const int every = 30;
            if (frame % every == 0) {
                part = frame / every;
                if (part >= int(spaceTypes().size()) + 3) {
                    printf("Editor tour: %d spaces, shader errors %d, OpenGL errors %d\n",
                           int(spaceTypes().size()), Shader::errorCount(), win.errors);
                    code = Shader::errorCount() || win.errors;
                    break;
                }
                if (part < int(spaceTypes().size())) {
                    ed.newWorld(spaceTypes()[part].id);
                    if (spaceTypes()[part].id == "gravity") ed.exampleWorld();
                    if (Space *q = ed.space()) {
                        ed.object = q->plan.objects.empty() ? 0 : q->plan.objects.front().id;
                        q->seek(q->tMin() + (q->tMax() - q->tMin()) * .02);
                    }
                } else if (part == int(spaceTypes().size())) {
                    ed.world.file = (fs::path(worldFolder()) / tour).string();
                    ed.saveFile(false);
                } else if (part == int(spaceTypes().size()) + 1)
                    ed.openFile((fs::path(worldFolder()) / tour).string());
                else {
                    // The last part tests the world model: add, change, undo, redo and remove.
                    ed.newWorld("gravity");
                    ed.exampleWorld();
                    Space *q = ed.space();
                    const size_t start = q->plan.objects.size();
                    const auto types = q->objectTypes();
                    if (!types.empty()) ed.addObject(types.front());
                    const size_t added = q->plan.objects.size();
                    ed.object = q->plan.objects.back().id;
                    ed.duplicateObject();
                    const size_t copied = q->plan.objects.size();
                    ed.world.undo();
                    ed.world.undo();
                    q = ed.space();
                    const size_t back = q->plan.objects.size();
                    ed.world.redo();
                    const size_t again = ed.space()->plan.objects.size();
                    const bool ok =
                        added == start + 1 && copied == start + 2 && back == start && again == start + 1;
                    printf(
                        "Editor checks: objects %d, with a copy %d, after two undo %d, after redo %d: %s\n",
                        int(added), int(copied), int(back), int(again), ok ? "correct" : "WRONG");
                    if (!ok) code = 1;
                }
            }
        }
        ImGui::NewFrame();
        engine.labels.clear();
        engine.texts.clear();
        ren.textures.pump();
        // ---- the space that runs now
        Space *s = ed.space();
        if (s) {
            s->playing = ed.playing;
            s->cam.smooth(dt);
            if (ed.step) {
                s->playing = true;
                s->update(1 / 60.);
                s->playing = false;
                ed.step = false;
            } else {
                s->paceByZoom(); // the speed of the clock follows the zoom, when the user asked for it
                s->update(ed.playing ? dt * ed.speed : 0);
            }
            if (ed.loop && ed.playing && s->now() >= s->tMax() * .999) s->seek(s->tMin());
            ed.collect(dt);
        }
        // ---- the window of the whole screen that holds the panels
        const ImGuiViewport *vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::SetNextWindowViewport(vp->ID);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
        ImGui::Begin("root", nullptr,
                     ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                         ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                         ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_MenuBar);
        ImGui::PopStyleVar(2);
        // ---- menu bar
        bool wantOpen = false, wantSaveAs = false;
        if (ImGui::BeginMenuBar()) {
            if (ImGui::BeginMenu("File")) {
                if (ImGui::BeginMenu("New world")) {
                    std::string group;
                    for (auto &t : spaceTypes()) {
                        if (t.group != group) {
                            group = t.group;
                            ImGui::SeparatorText(group.c_str());
                        }
                        if (ImGui::MenuItem(t.name.c_str())) ed.newWorld(t.id);
                        ImGui::SetItemTooltip("%s", t.info.c_str());
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::MenuItem("Open...", "Ctrl+O")) wantOpen = true;
                if (ImGui::MenuItem("Save", "Ctrl+S")) ed.saveFile(false);
                if (ImGui::MenuItem("Save as...")) wantSaveAs = true;
                ImGui::Separator();
                if (ImGui::MenuItem("Show the folder of the worlds")) { ed.say(worldFolder()); }
                ImGui::Separator();
                if (ImGui::MenuItem("Exit", "Alt+F4")) win.close();
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Edit")) {
                if (ImGui::MenuItem("Undo", "Ctrl+Z", false, ed.world.canUndo())) {
                    ed.world.undo();
                    ed.say("Undo");
                }
                if (ImGui::MenuItem("Redo", "Ctrl+Y", false, ed.world.canRedo())) {
                    ed.world.redo();
                    ed.say("Redo");
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Copy the object", "Ctrl+D", false, ed.object)) ed.duplicateObject();
                if (ImGui::MenuItem("Remove", "Del")) ed.deleteSelected();
                ImGui::Separator();
                if (ImGui::MenuItem("Find a command...", "Ctrl+K")) ed.paletteOpen = true;
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Simulation")) {
                if (ImGui::MenuItem(ed.playing ? "Pause" : "Play", "Space")) ed.playing = !ed.playing;
                if (ImGui::MenuItem("One step", "N")) {
                    ed.step = true;
                    ed.playing = false;
                }
                if (ImGui::MenuItem("Back to the start", "Ctrl+R")) ed.restart();
                ImGui::MenuItem("Start again at the end", nullptr, &ed.loop);
                ImGui::Separator();
                if (Space *q = ed.space()) { // "Back to the start" and the menus above can have changed it
                    double r = q->rate;
                    ImGui::SetNextItemWidth(220 * ui::unit());
                    if (ui::slider("Speed of the clock##rate", &r, q->rateMin(), q->rateMax(), "%.4g",
                                   true)) {
                        q->rate = r;
                        q->followZoom = false;
                    }
                    if (q->viewPeriod() > 0)
                        ImGui::MenuItem("The zoom sets the speed", nullptr, &q->followZoom);
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("View")) {
                ImGui::MenuItem("Handles", nullptr, &ed.showHandles);
                ImGui::MenuItem("Grid", nullptr, &ed.showGrid);
                ImGui::MenuItem("Names", nullptr, &ed.engine.ov.labels);
                if (ImGui::MenuItem("Show everything", "F")) ed.focusOnSelection();
                ImGui::Separator();
                ImGui::MenuItem("Picture quality", nullptr, &qualityOpen);
                if (ImGui::MenuItem("Place the panels again")) first = true;
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Help")) {
                if (ImGui::MenuItem("Keys and mouse", "F1")) ed.helpOpen = true;
                if (ImGui::MenuItem("Wiki", "F2")) ui::wikiShow("start");
                if (ImGui::MenuItem("About the editor")) ed.aboutOpen = true;
                ImGui::EndMenu();
            }
            // The name of the file on the right side of the menu bar
            const std::string name =
                ed.world.file.empty() ? "new world" : fs::path(ed.world.file).filename().string();
            const std::string text = name + (ed.world.dirty ? " *" : "");
            ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(text.c_str()).x - 16 * ui::unit());
            ImGui::TextDisabled("%s", text.c_str());
            ImGui::EndMenuBar();
        }
        toolbar(ed, ImGui::GetFrameHeight() + 14 * ui::unit());
        const ImGuiID dock = ImGui::GetID("dock");
        if (first || !ImGui::DockBuilderGetNode(dock)) {
            ImGui::DockSpace(dock, {0, 0}, ImGuiDockNodeFlags_PassthruCentralNode);
            buildLayout(dock);
            first = false;
        } else
            ImGui::DockSpace(dock, {0, 0}, ImGuiDockNodeFlags_PassthruCentralNode);
        ImGui::End();
        // ---- the panels
        ed.hierarchyPanel();
        ed.libraryPanel();
        ed.inspectorPanel();
        ed.viewport();
        ed.timelinePanel();
        ed.chartPanel();
        ed.consolePanel();
        ed.wikiPanel();
        // Something asked for an article: bring the panel to the front.
        if (*ui::wikiShown()) {
            ImGui::SetWindowFocus("Wiki");
            *ui::wikiShown() = false;
        }
        ed.palette();
        ed.help();
        if (!panel.empty() && frame == 30) ImGui::SetWindowFocus(panel.c_str());
        // ---- the window that sets how much work a picture is worth
        if (qualityOpen) {
            ImGui::SetNextWindowSize({360 * ui::unit(), 0}, ImGuiCond_FirstUseEver);
            if (ImGui::Begin("Picture quality", &qualityOpen, ImGuiWindowFlags_AlwaysAutoResize))
                ui::qualityPanel(ed.engine.quality, win.fps);
            ImGui::End();
        }
        // ---- the status bar at the lower edge
        ImGui::SetNextWindowPos({vp->WorkPos.x, vp->WorkPos.y + vp->WorkSize.y - ImGui::GetFrameHeight()});
        ImGui::SetNextWindowSize({vp->WorkSize.x, ImGui::GetFrameHeight()});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
        ImGui::Begin("status", nullptr,
                     ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                         ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                         ImGuiWindowFlags_NoSavedSettings);
        ImGui::TextDisabled("%s", ed.status.c_str());
        char right[160];
        // Ask for the space again: a menu above (Undo, New world, Remove) can have replaced it in this frame,
        // and then `s` points to memory that is free.
        Space *now = ed.space();
        snprintf(right, sizeof right, "%s   %d spaces   %.0f FPS", now ? now->name() : "-",
                 int(ed.world.spaces.size()), win.fps);
        ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(right).x - 14 * ui::unit());
        ImGui::TextDisabled("%s", right);
        ImGui::End();
        ImGui::PopStyleVar();
        // ---- keys
        if (!io.WantTextInput) {
            const bool ctrl = io.KeyCtrl;
            if (ImGui::IsKeyPressed(ImGuiKey_Space)) ed.playing = !ed.playing;
            if (ImGui::IsKeyPressed(ImGuiKey_N) && !ctrl) {
                ed.step = true;
                ed.playing = false;
            }
            if (ctrl && ImGui::IsKeyPressed(ImGuiKey_S)) ed.saveFile(false);
            if (ctrl && ImGui::IsKeyPressed(ImGuiKey_O)) wantOpen = true;
            if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Z)) ed.world.undo();
            if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Y)) ed.world.redo();
            if (ctrl && ImGui::IsKeyPressed(ImGuiKey_D)) ed.duplicateObject();
            if (ctrl && ImGui::IsKeyPressed(ImGuiKey_R)) ed.restart();
            if (ctrl && ImGui::IsKeyPressed(ImGuiKey_K)) ed.paletteOpen = true;
            if (ImGui::IsKeyPressed(ImGuiKey_Delete)) ed.deleteSelected();
            if (ImGui::IsKeyPressed(ImGuiKey_F)) ed.focusOnSelection();
            if (ImGui::IsKeyPressed(ImGuiKey_F1)) ed.helpOpen = !ed.helpOpen;
            if (ImGui::IsKeyPressed(ImGuiKey_F2)) ui::wikiShow("start");
            if (ImGui::IsKeyPressed(ImGuiKey_F5)) Shader::reloadAll();
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) ed.object = 0;
        }
        // ---- the simple dialog for a file name
        static bool openDialog = false, saveDialog = false;
        if (wantOpen) openDialog = true;
        if (wantSaveAs) saveDialog = true;
        if (openDialog) {
            const std::string f = askFile("Open a world", false, openDialog);
            if (!f.empty()) ed.openFile(f);
        }
        if (saveDialog) {
            const std::string f = askFile("Save the world", true, saveDialog);
            if (!f.empty()) {
                ed.world.file = f;
                ed.saveFile(false);
            }
        }
        for (auto &file : win.dropped) ed.openFile(file);
        win.dropped.clear();
        ui::drawToasts(float(win.w), float(win.h), dt);
        win.endFrame();
        ++frame;
        // With --shot the option --frames gives the frame for the picture, as in the game. The weather of a
        // planet needs some seconds, thus the picture waits for it.
        if (shot.empty()) {
            if (frames && frame >= frames) break;
        } else if (frame >= (frames ? frames : 90) && !(ed.space() && ed.space()->growing())) {
            win.save(shot);
            printf("Editor: %.1f ms per frame, shader errors %d, OpenGL errors %d\n", 1000 / win.fps,
                   Shader::errorCount(), win.errors);
            code = Shader::errorCount() || win.errors;
            break;
        }
    }
    return code;
}
