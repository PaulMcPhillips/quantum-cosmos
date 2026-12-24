// The interface that each scale of the simulation implements, and the shared application data.
#pragma once
#include "../core/atom.h"
#include "../core/constants.h"
#include "../core/cosmic.h"
#include "../core/recorder.h"
#include "../gfx/render.h"
#include "imgui.h"
#include <chrono>
#include <optional>

namespace qc {
// The buttons at the top right. They are the same for all scales.
struct Overlays {
    bool radiation = false, gravity = false, magnetic = false, paths = true, labels = true, plates = false;
    bool plateColours = false, seaFloor = false; // two more views for the plate tectonics
};

// An object that one scene gives to a different scene, for example a planet from the Forge.
struct CustomBody {
    std::string name, kind;
    double massKg = 0, radiusKm = 1;
    double temperature = 0, luminosity = 0;          // K and W, only for objects that make their own light
    double au = 1.5;                                 // distance from its star
    Layers layers;                                   // parts of metal, rock, water and gas
    std::vector<std::pair<std::string, double>> mix; // parts of the elements

    bool hole() const { return kind == "Black hole"; }

    // Stars, brown dwarfs, white dwarfs and neutron stars make light. All of them have more than 13 Jupiter
    // masses, and planets have less.
    bool shines() const { return massKg >= .0124 * k::Msun && !hole(); }
};

// The scales, from small to large.
enum SceneId {
    SceneNucleus,
    SceneAtom,
    SceneWave,
    SceneMolecules,
    SceneLife,
    SceneForge,
    SceneFormation,
    SceneUniverse,
    SceneBlackHole,
    SceneMerger,
    SceneBuild,
    SceneCount
};

// Data and services that all scenes share.
struct App {
    Renderer &r;
    AtomData &atoms;
    Overlays ov;
    int request = -1;
    std::optional<CustomBody> toUniverse;
    std::optional<CustomBody> toForge;
    int forgeElement = 0;
    double wall = 0;
    ImFont *bold = nullptr;
    bool freeze = false;
    bool singleRocks = false; // the scene "Planet formation" uses its slow, exact method
    std::string focus;
    std::string saves; // folder for the systems and the results of the player
    ImVec2 viewMin{}, viewMax{};
    mutable std::vector<ImVec4> labelBoxes; // screen areas that already have a label in this frame

    // Asks the main loop to open a different scene.
    void go(int scene) { request = scene; }

    void label(const View &v, dvec3 p, const std::string &t, ImU32 colour,
               float dy = 0) const { // text at a 3D position
        vec2 s;
        if (!ov.labels || !v.project(p, s)) return;
        float k = 1 / r.renderScale;
        auto *d = ImGui::GetBackgroundDrawList();
        ImVec2 z = ImGui::CalcTextSize(t.c_str());
        ImVec2 at(s.x * k + 9, s.y * k - z.y / 2 + dy);
        ImVec4 b(at.x, at.y, at.x + z.x, at.y + z.y);
        for (auto &o : labelBoxes)
            if (b.x < o.z && b.z > o.x && b.y < o.w && b.w > o.y) return;
        labelBoxes.push_back(b); /* labels must not cover each other */
        d->AddText({at.x + 1, at.y + 1}, IM_COL32(0, 0, 0, 200), t.c_str());
        d->AddText(at, colour, t.c_str());
    }
};

// One scale of the universe. The main loop calls update() and draw() for the scene that is open.
class Scene {
public:
    explicit Scene(App &a) : app(a) {}

    virtual ~Scene() = default;
    App &app;
    Camera cam;
    bool playing = true, ready = false;
    double rate = 1;
    virtual const char *name() const = 0;
    virtual const char *scale() const = 0;
    virtual const char *info() const = 0;

    virtual void choose(int) {} // starts the experiment with this number

    virtual void start() {}

    virtual void update(double dt) = 0;
    virtual void draw(const View &v) = 0;
    virtual void panel() = 0;
    virtual double now() const = 0;

    virtual double tMin() const { return 0; }

    virtual double tMax() const = 0;

    // 0: the time slider is linear. Else it is logarithmic: half of the slider shows the first part of the
    // history. The value is the time (after tMin) at which the scale changes from linear to logarithmic.
    virtual double timeCurve() const { return 0; }

    virtual void seek(double t) = 0; // the time slider
    virtual std::string timeText(double t) const = 0;
    virtual std::string rateText() const = 0;
    virtual double rateMin() const = 0;
    virtual double rateMax() const = 0;

    virtual bool busy() const { return false; }

    virtual void restart() { start(); }

    virtual float nearPlane() const { return float(cam.dist * .02); }

    virtual vec3 background() const { return {.006f, .008f, .014f}; }

    virtual void click(const View &, vec2) {}

    // The mouse as a tool of the scene. If press() returns true for the left button, the camera does not
    // turn. The scene then gets pull() for each picture until the player releases the button. All positions
    // are in pixels of the picture.
    virtual bool press(const View &, vec2) { return false; }

    virtual void pull(const View &, vec2) {}

    virtual void release(const View &, vec2) {}

    virtual void hover(const View &, vec2, bool /*inside*/) {} // false: the mouse is on a menu

    virtual void keys() {} // more keys for this scene

    // The key Esc: the scene stops its current tool. The result is false when no tool is in use. Then the
    // program uses the key to leave the full screen.
    virtual bool cancel() { return false; }

    virtual const char *keyHelp() const { return ""; }

    virtual int zoomIn() const { return -1; }

    virtual int zoomOut() const { return -1; } // the next scene when the mouse wheel reaches the limit

    virtual void overlayNote() {} // explains the overlay buttons at this scale

    virtual bool hasPlates() const { return false; } // the button "Plates" has a function in this scene
};

// Base class for simulations that calculate step by step. It records states, thus the slider can go back.
// When you go forward, it calculates all steps up to the selected time.
template <class State>
class Stepped : public Scene {
public:
    using Scene::Scene;
    Recorder<State> rec;
    double target = -1, carry = 0, horizon = 1;
    bool slow = false;
    virtual State &state() = 0;
    virtual double stateTime() const = 0;
    virtual double stepSize() const = 0;
    virtual void advance(int steps) = 0;

    virtual void restored() {}

    // Starts a new recording with the present state as time zero.
    void begin(double interval, double horizon_, size_t limit = 240) {
        rec.limit = limit;
        rec.clear(interval);
        rec.add(stateTime(), state());
        target = -1;
        carry = 0;
        horizon = horizon_;
    }

    double now() const override { return stateTime(); }

    double tMax() const override { return std::max(horizon, rec.last()); }

    bool busy() const override { return target >= 0; }

    // The time slider. Backward: load a saved state. Forward: set a target that update() then calculates.
    void seek(double t) override {
        t = std::max(0., t);
        if (t < stateTime()) {
            double at;
            if (auto *s = rec.rewind(t, at)) {
                state() = *s;
                restored();
            }
        }
        if (t > stateTime() + stepSize())
            target = t;
        else
            target = -1;
    }

    // Calculates the steps for this frame. A time budget keeps the picture smooth:
    // if the computer is too slow, the simulation runs slower but does not stop the menu.
    void update(double dt) override {
        auto t0 = std::chrono::steady_clock::now();
        auto ms = [&] {
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        };
        bool catchUp = target >= 0;
        double budget = catchUp ? 45 : 13;
        slow = false;
        if (!catchUp) {
            if (!playing) return;
            carry += rate * dt / stepSize();
        }
        while (catchUp ? stateTime() < target : carry >= 1) {
            int n = catchUp ? std::max(1, int(std::min(8., std::ceil((target - stateTime()) / stepSize()))))
                            : int(std::min(4., carry));
            advance(n);
            carry -= n;
            if (rec.due(stateTime())) rec.add(stateTime(), state());
            if (ms() > budget) {
                slow = !catchUp && carry > 4;
                if (!catchUp) carry = std::min(carry, 1.);
                break;
            }
        }
        if (catchUp) carry = 0;
        if (catchUp && stateTime() >= target - 1e-12) target = -1;
        if (stateTime() > horizon * .98) horizon *= 1.5;
    }
};

// Small user interface helpers
namespace ui {
// All fixed sizes in the menus are for a display scale of 100 %. Multiply them by this number: at 150 %, the
// letters are 1.5 times as large, and also the buttons need 1.5 times as much space.
inline float unit() { return ImGui::GetFontSize() / 16.5f; }

// A headline with a line below it.
inline void title(App &a, const char *t) {
    ImGui::Dummy({0, 4});
    if (a.bold) ImGui::PushFont(a.bold, 0);
    ImGui::TextUnformatted(t);
    if (a.bold) ImGui::PopFont();
    ImGui::Separator();
}

// Draws the name of a slider, and returns the text that Dear ImGui needs to identify the slider.
inline std::string sliderName(const char *n) {
    ImGui::TextDisabled("%s", n);
    ImGui::SetNextItemWidth(-1);
    return std::string("##") + n;
}

// A slider with its name above it. `log` gives a logarithmic scale. Ctrl + click lets the user type a value.
// "AlwaysClamp" keeps a typed value inside of the limits.
inline bool slide(const char *n, double *v, double lo, double hi, const char *f = "%.3g", bool log = false) {
    return ImGui::SliderScalar(sliderName(n).c_str(), ImGuiDataType_Double, v, &lo, &hi, f,
                               ImGuiSliderFlags_AlwaysClamp | (log ? ImGuiSliderFlags_Logarithmic : 0));
}

// The same slider for whole numbers.
inline bool slideI(const char *n, int *v, int lo, int hi) {
    return ImGui::SliderInt(sliderName(n).c_str(), v, lo, hi, "%d", ImGuiSliderFlags_AlwaysClamp);
}

// For tests: if this pointer is not null, each row also adds its name and its value here. See app/robot.h.
inline std::vector<std::pair<std::string, std::string>> *record = nullptr;

// Gives the robot a value that is not in a normal line of the menu.
inline void remember(const char *name, const std::string &value) {
    if (record) record->push_back({name, value});
}

// One line with a name and a value.
inline void row(const char *k, const char *f, ...) {
    ImGui::TextDisabled("%s", k);
    ImGui::SameLine(140 * unit());
    va_list a;
    va_start(a, f);
    if (record) {
        char b[256];
        va_list c; // the list can be read only one time, thus this needs a copy
        va_copy(c, a);
        vsnprintf(b, sizeof b, f, c);
        va_end(c);
        record->push_back({k, b});
    }
    ImGui::TextV(f, a);
    va_end(a);
}

// Explanatory text.
inline void note(const char *t) {
    ImGui::PushStyleColor(ImGuiCol_Text, {.62f, .69f, .8f, 1});
    ImGui::TextWrapped("%s", t);
    ImGui::PopStyleColor();
}
} // namespace ui

using ScenePtr = std::unique_ptr<Scene>;
ScenePtr makeNucleus(App &);
ScenePtr makeAtom(App &);
ScenePtr makeWave(App &);
ScenePtr makeMolecules(App &);
ScenePtr makeLife(App &);
ScenePtr makeForge(App &);
ScenePtr makeFormation(App &);
ScenePtr makeUniverse(App &);
ScenePtr makeBlackHole(App &);
ScenePtr makeMerger(App &);
ScenePtr makeBuild(App &);
std::string number(double v, int digits = 3); // 1.23 x 10^4 style for large and small numbers
} // namespace qc
