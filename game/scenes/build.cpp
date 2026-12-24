// The mini-game "Sandbox". The player launches objects, and gravity decides what happens next.
// The missions are in missions.cpp and the physics is in engine/physics/sandbox.h. This file reads the mouse,
// moves the camera and shows the menu. The class SystemView of the engine draws the objects.
#include "game/missions.h"
#include "game/scene.h"
#include "engine/physics/solar.h"
#include "engine/render/systemview.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>

namespace qc {
namespace fs = std::filesystem;

// ------------------------------------------------------------------ Numbers as text

// A number and its unit. f is a format for printf, for example "%.3g".
static std::string format(const char *f, double x, const char *unit) {
    char b[96];
    snprintf(b, sizeof b, f, x);
    return std::string(b) + " " + unit;
}

// A length of time in the largest unit that gives a clear number.
static std::string spanText(double s) {
    double a = std::abs(s);
    if (a >= 1000 * k::year) return format("%.4g", s / k::year / 1000, "thousand years");
    if (a >= 2 * k::year) return format("%.4g", s / k::year, "years");
    if (a >= 2 * k::day) return format("%.4g", s / k::day, "days");
    if (a >= 2 * 3600) return format("%.3g", s / 3600, "hours");
    if (a >= 120) return format("%.3g", s / 60, "minutes");
    if (a >= 1 || a == 0) return format("%.3g", s, "seconds");
    return format("%.3g", s * 1000, "ms");
}

// A speed in m/s or km/s. Very fast objects show a part of the speed of light.
static std::string speedText(double kms) {
    double a = std::abs(kms);
    if (a > .1 * k::c_km) return format("%.3g", kms / k::c_km * 100, "% of the speed of light");
    return a >= 1 || a == 0 ? format("%.4g", kms, "km/s") : format("%.3g", kms * 1000, "m/s");
}

// A mass in comparison with a known object: Suns, Jupiters, Earths, Moons or kg.
static std::string massText(double kg) {
    if (kg >= .05 * k::Msun) return format("%.4g", kg / k::Msun, "Suns");
    if (kg >= .1 * k::Mjup) return format("%.4g", kg / k::Mjup, "Jupiters");
    if (kg >= .02 * k::Mearth) return format("%.4g", kg / k::Mearth, "Earths");
    if (kg >= 1e19) return format("%.4g", kg / 7.342e22, "Moons");
    return number(kg) + " kg";
}

// The axis around which most of the objects go around the object number `centre`. A new object then goes in
// the same direction as the others.
static dvec3 turnAxis(const Sandbox &w, int centre) {
    dvec3 L(0);
    for (size_t i = 0; i < w.s.things.size(); ++i) {
        Home h = w.home(i);
        if (h.index != centre) continue;
        auto &t = w.s.things[i];
        dvec3 q = glm::cross(t.r - h.r, t.v - h.v);
        if (glm::length(q) > 0) L += glm::normalize(q);
    }
    return glm::length(L) > .1 ? glm::normalize(L) : dvec3(0, 0, 1);
}

// The name of the centre of an orbit: one object, two objects or a group.
static std::string centreName(const Sandbox &w, const Home &h) {
    const Thing &first = w.s.things[h.index];
    if (h.members == 2)
        for (auto &t : w.s.things) // the mass of the group tells which object is the second one
            if (t.id != first.id && std::abs(h.mass - first.mass - t.mass) < 1e-9 * h.mass)
                return first.name + " and " + t.name;
    return h.members > 1 ? "a group of " + std::to_string(h.members) : first.name;
}

// The direction of a circular orbit at the place x (relative to the centre).
static dvec3 circleWay(dvec3 axis, dvec3 x) {
    dvec3 way = glm::cross(axis, x);
    if (glm::length(way) < 1e-6 * glm::length(x)) way = glm::cross(dvec3(1, 0, 0), x); // x is on the axis
    return glm::normalize(way);
}

// ------------------------------------------------------------------ The scene

class BuildScene : public Space, public Scene {
public:
    explicit BuildScene(App &a) : Space(a), Scene(a), view(a) {
        for (auto &l : launchTypes()) amount.push_back(l.usual);
        view.load();
        line.onStep = [this](const Sandbox &w) { view.record(w); };
        line.onChange = [this](double t) { view.forget(t); };
        folder = app.saves;
        readProgress();
        cam.maxDist = 1e14;
        cam.pitch = .85;
        cam.yaw = -1.2;
    }

    Space &space() override { return *this; }

    const char *name() const override { return "Sandbox"; }

    double metre() const override { return 1000; } // lengths are in km

    const char *scale() const override { return "10\u2074 - 10\u00b9\u2075 m"; }

    const char *info() const override { return about.c_str(); }

    void start() override {
        if (setup < 0 && mission < 0)
            open(findSetup("One star"), -1);
        else
            restart();
    }

    void restart() override {
        if (mission >= 0)
            open(findSetup(missions()[mission].setup), mission);
        else if (setup >= 0)
            open(setup, -1);
        else // a system from a file
            openSystem(loaded, fileView);
    }

    // For the options --preset and --tour: the start systems, and from 100 the missions.
    void choose(int n) override {
        if (n >= 100)
            startMission(std::clamp(n - 100, 0, int(missions().size()) - 1));
        else
            open(std::clamp(n, 0, int(setups().size()) - 1), -1);
    }

    double now() const override { return line.now; }

    double tMax() const override { return horizon; }

    bool busy() const override { return goal >= 0; }

    double rateMin() const override { return 1e-3; }

    double rateMax() const override { return 1e6 * k::year; }

    void seek(double t) override {
        aim = {};
        goal = std::max(0., t);
    }

    std::string timeText(double t) const override {
        if (setup >= 0 && !strcmp(setups()[setup].name, "Solar system")) { // this one has a real date
            int y, m, d, h, i, s;
            calendarDate(k::epoch + t / k::day, y, m, d, h, i, s);
            char b[64];
            snprintf(b, sizeof b, "%04d-%02d-%02d  %02d:%02d", y, m, d, h, i);
            return b;
        }
        return spanText(t);
    }

    std::string rateText() const override {
        if (playing && aim.on) return "stopped while you aim";
        if (playing && rateNow < .6 * rate) return "slow motion: " + spanText(rateNow) + " per second";
        return spanText(rate) + " per second";
    }

    float nearPlane() const override {
        double d = cam.dist;
        dvec3 e = cam.eye();
        for (auto &b : view.bodies) d = std::min(d, glm::distance(b.r, e) - b.t->radius);
        return float(std::clamp(d * .1, 1e-3, 1e8));
    }

    vec3 background() const override { return vec3(0); }

    void update(double dt) override;
    void draw(const View &v) override;
    void panel() override;
    void overlayNote() override;
    bool press(const View &v, vec2 mouse) override;
    void pull(const View &v, vec2 mouse) override;
    void release(const View &v, vec2 mouse) override;
    void hover(const View &v, vec2 mouse, bool inside) override;
    void click(const View &v, vec2 mouse) override;
    void keys() override;
    bool cancel() override;

    const char *keyHelp() const override {
        return "Left mouse button: launch an object. Pull it to give the object a speed\n"
               "Right mouse button: turn the camera\n"
               "Shift: move the object up or down before you launch it\n"
               "N: launch tool on or off    Enter: launch    Esc: cancel the launch\n"
               "Delete: remove the selected object\n"
               "Ctrl + Z: undo the last action    C: the camera follows the selected object";
    }

private:
    // The object before its launch. The time stands still while the player aims.
    struct Aim {
        bool on = false, held = false; // the mouse button is down
        bool pulled = false;           // false: the object gets the speed of a circular orbit
        dvec3 r{0}, v{0};              // km, km/s
        Home home;                     // the centre of its orbit
        double circle = 0;             // speed of a circular orbit, or a usual speed in empty space
        dvec3 forward{0, 1, 0};        // direction of a circular orbit
        double outer = 0;              // ring of debris: radius of the outer edge, km
        vec2 from{0};                  // the mouse at the start
    };

    // ---- the system
    void open(int number, int missionNumber);
    void openSystem(const Sandbox &w, const FileView &v);
    void ready_(double clock, double width, const std::string &focusName);

    void startMission(int n) { open(findSetup(missions()[n].setup), n); }

    // What the player wants to do. The mouse and the menu change the system between the calculation and the
    // picture. But the picture uses pointers to the present objects. Thus each action waits in a list, and
    // the next update() does it before it makes a new picture.
    struct Wish {
        std::string what;
        std::function<void(Sandbox &)> run;
        bool launch = false; // it counts as a launch of the player
        bool select = false; // select the new object
    };

    void act(const std::string &what, std::function<void(Sandbox &)> run, bool launch = false,
             bool select = false);
    void actions();
    void follow(double dt);
    void setFocus(uint32_t id, bool zoom);
    dvec3 middle();

    // ---- the launch tool
    dvec3 normal(const View &v) const { return facing ? -dvec3(v.fwd) : dvec3(0, 0, 1); }

    bool onPlane(const View &v, vec2 mouse, dvec3 through, dvec3 &hit) const;
    bool place(const View &v, vec2 mouse);
    void beginAim(dvec3 r);
    void moveAim(dvec3 r);
    void aimed();
    void launch();

    // During a mission, the player can only launch objects. All other tools would make the missions too easy.
    bool onlyLaunch() const { return mission >= 0 && !won; }

    Thing object() const;
    std::string objectName() const;
    double unitLength(const View &v) const;
    // ---- the picture
    void drawGrid(const View &v);
    void drawAim(const View &v);
    void drawNames(const View &v);
    void drawOverlays(const View &v);
    void text(const View &v, dvec3 p, const std::string &t, ImU32 colour, vec2 shift = {10, 0}) const;
    // ---- the menu
    void launchMenu();
    void undoButton();
    void aimMenu();
    void systemMenu();
    void missionMenu();
    void objectMenu();
    void listMenu();
    void logMenu();
    void physicsMenu();
    void fileMenu();
    void banner();
    void feed();
    void checkMission();
    void readProgress();
    void writeProgress() const;

    float pixel() const { return app.r.renderScale * ImGui::GetFontSize() / 16.5f; } // size of a "pixel"

    std::vector<Wish> wishes;
    bool back = false; // the player wants to undo the last action
    Timeline line;
    SystemView view;
    Forecaster fore;
    Sandbox base;               // the system at the moment of the aim
    std::vector<double> amount; // the mass for each type of object, in its unit
    int type = 3, setup = -1, mission = -1;
    std::string about = "Launch objects and see what gravity does with them.";
    // the clock
    double rateNow = 1, goal = -1, horizon = 1, late = 0;
    double carry = 0; // a part of the time that is too short for the clock, see update()
    bool slowMotion = true, finishAlone = true;
    // the camera
    uint32_t focus = 0, selected = 0;
    dvec3 target{0}, glide{0};    // place in the centre of the picture, and its distance to the focus
    double pace = 5;              // speed at which `glide` becomes zero, 1/s
    std::vector<uint32_t> family; // without a focus: the objects whose centre of mass the camera follows
    double autoZoom = 0;          // the last camera distance that the program selected, or 0
    double startZoom = 1;         // the camera distance at the start of the system
    // the tool
    bool tool = true, quick = true, facing = false;
    Aim aim;
    static constexpr float near_ = 13; // the mouse selects an object that is nearer than this (pixels)
    dvec3 ground{0}, cursor{0};        // the place of the mouse on the plane, and with the height
    double lift = 0;                   // height above the plane, km
    bool raised = false; // the height comes from the key Shift, thus it is only for the next object
    bool showCursor = false;
    vec2 mouse{0};
    int over = -1; // the object below the mouse
    char title[40] = "";
    const char *wantTab = nullptr; // open this page of the menu in the next picture
    int counter = 0;
    // the missions
    std::vector<int> best; // stars for each mission
    std::string progress;
    bool won = false, hint = false;
    int stars = 0;
    double checked = 0;
    // files
    fs::path folder;
    char fileName[48] = "My system";
    std::string fileNote;
    Sandbox loaded;
    FileView fileView;

    // messages in the picture
    struct Line {
        double shown;
        std::string text;
        Event::Type type;
        double time =
            -1e300; // of the event. After "Undo", the event is in the future, and the text goes away
    };

    std::vector<Line> messages;
    double told = -1; // events up to this time are already in the list
    double measured = -1, energy = 0, heat = 0, momentum = 0, spin = 0, mass = 0;
};

// ------------------------------------------------------------------ Systems, time and camera

void BuildScene::open(int number, int missionNumber) {
    const Setup &s = setups()[std::max(0, number)];
    setup = std::max(0, number);
    mission = missionNumber;
    line.begin(s);
    about = s.info;
    ready_(s.rate, s.view, s.focus);
    // To watch a scenario, the player needs the mouse for the camera.
    tool = mission >= 0 || s.group == Setup::Build;
}

void BuildScene::openSystem(const Sandbox &w, const FileView &v) {
    setup = mission = -1;
    line.begin(w);
    about = "A system from a file.";
    ready_(std::clamp(v.clock, rateMin(), rateMax()), v.width, v.focus);
}

// The same preparations for all systems.
void BuildScene::ready_(double clock, double width, const std::string &focusName) {
    view.clear();
    rate = rateNow = clock;
    horizon = clock * 60;
    goal = -1;
    late = carry = 0;
    playing = true;
    aim = {};
    lift = 0;
    raised = false;
    wishes.clear();
    back = false;
    family.clear();
    won = hint = false;
    stars = counter = 0;
    progress.clear();
    messages.clear();
    told = line.now;
    focus = selected = 0;
    std::string wanted = app.focus.empty() ? focusName : app.focus;
    for (auto &t : line.sim.s.things)
        if (t.name == wanted) focus = selected = t.id;
    view.prepare(line.sim, line.now, 0, 0, true);
    target = glide = dvec3(0);
    cam.minDist = 1;
    cam.setDist(startZoom = width / (2 * std::tan(cam.fov / 2) * 16 / 9));
    autoZoom = 0;
    follow(0);
    glide = dvec3(0);
    follow(0);
}

// An action of the player or of the menu. The timeline remembers it, thus the slider can go back.
void BuildScene::act(const std::string &what, std::function<void(Sandbox &)> run, bool launch, bool select) {
    if (goal < 0) wishes.push_back({what, std::move(run), launch, select}); // otherwise the program is busy
}

// Does all actions that wait.
void BuildScene::actions() {
    if (back && goal < 0) {
        aim = {};
        // The way back can need more time than one picture. Then it continues as a jump of the time slider.
        double t = line.undo(.045);
        if (line.now < t) goal = t;
        told = line.now;
    }
    back = false;
    for (auto &w : wishes) {
        line.act(w.what, std::move(w.run), w.launch);
        told = std::nextafter(line.now, -1e300); // show the events of this moment, too
        view.watchFrom(line.now);
        if (w.select && !line.sim.s.things.empty()) selected = line.sim.s.things.back().id;
    }
    wishes.clear();
}

void BuildScene::update(double dt) {
    actions();
    bool jump = goal >= 0;
    if (jump) {
        bool complete = line.seek(goal, .045);
        late = complete ? 0 : late + dt;
        carry = 0;
        if (complete) goal = -1;
        told = line.now;
    } else if (playing && !aim.on) {
        // Near an interesting event, the clock becomes slower. The change is smooth.
        double most = slowMotion ? line.sim.watchRate(line.now) : 1e300, want = std::min(rate, most);
        rateNow *= std::pow(want / rateNow, 1 - std::exp(-dt / (want < rateNow ? .1 : .45)));
        rateNow = std::clamp(rateNow, rateMin() * .01, std::min(rate, most * 1.05));
        // After millions of years, the time of one picture can be smaller than the last digit of the clock.
        // `carry` keeps the part that the clock did not accept, and the next picture uses it.
        double add = rateNow * dt + carry, next = line.now + add;
        carry = add - (next - line.now);
        bool intime = line.run(next, .013);
        late = intime ? std::max(0., late - 2 * dt) : late + dt;
    }
    // A disc of debris with thousands of collisions can be too slow for the clock that the player selected.
    // Then the program calculates only the final state of the disc. It does not do this in the past of a
    // later launch: this action would change the future, and the launch would be lost.
    if (late > (jump ? 1.5 : 3) && finishAlone && line.sim.hasDiscs() && line.laterActions() == 0) {
        line.automatic("The disc becomes calm", [](Sandbox &w) { w.finishDiscs(); });
        messages.push_back(
            {app.wall, "The program calculated the end of this disc in one step", Event::Info});
        late = 0;
    }
    if (line.now > horizon * .97) horizon *= 1.5;
    view.prepare(line.sim, line.now, dt, playing && !aim.on ? rateNow : 0, jump);
    follow(dt);
    for (auto &e : line.sim.s.events)
        if (e.time > told && e.time <= line.now && e.type != Event::Launch)
            messages.push_back({app.wall, e.text, e.type, e.time});
    told = std::max(told, line.now);
    std::erase_if(messages, [&](const Line &l) { return app.wall - l.shown > 11 || l.time > line.now; });
    checkMission();
}

// The centre of mass of the objects that belong together. An object that is so fast that it leaves the others
// for ever does not count. Otherwise the camera would look at an empty place between them.
dvec3 BuildScene::middle() {
    std::vector<const SystemView::Shown *> list;
    for (auto &b : view.bodies)
        if (!b.t->minor) list.push_back(&b);
    if (list.empty()) return target;
    std::stable_sort(list.begin(), list.end(), [](auto *a, auto *b) { return a->t->mass > b->t->mass; });
    if (list.size() > 60) list.resize(60); // the lightest objects do not move the centre
    dvec3 r(0), v(0);
    for (;;) {
        double M = 0;
        r = v = dvec3(0);
        for (auto *b : list) M += b->t->mass, r += b->t->mass * b->r, v += b->t->mass * b->v;
        r /= M, v /= M;
        // The energy of each object for 1 kg. A positive energy means: the others cannot hold it.
        size_t worst = 0;
        double most = 0;
        for (size_t i = 1; i < list.size(); ++i) {
            double e = .5 * glm::dot(list[i]->v - v, list[i]->v - v);
            for (auto *b : list)
                if (b != list[i])
                    e -= kmG * line.sim.opt.gravity * b->t->mass /
                         std::max(glm::distance(b->r, list[i]->r), 1.);
            if (e > most) most = e, worst = i;
        }
        if (!worst) break;
        list.erase(list.begin() + worst);
    }
    std::vector<uint32_t> now;
    for (auto *b : list) now.push_back(b->t->id);
    std::sort(now.begin(), now.end());
    // A different group has a different centre. The camera then moves smoothly from the old one to the new
    // one.
    if (now != family && !family.empty()) glide = target - r, pace = 5;
    family = std::move(now);
    return r;
}

// The smallest distance (km) between the camera and the centre of an object. The camera must stay outside of
// it.
static double nearestView(const Thing *t) {
    return t ? t->radius * (t->kind == Kind::BlackHole ? 2.4 : 1.06) : .5;
}

// The camera follows the object in the focus. If a different object swallowed it, the camera follows that
// one.
void BuildScene::follow(double dt) {
    const auto *b = view.find(focus);
    const auto *cloud = b ? nullptr : view.cloud(focus); // the tides broke the object: follow its debris
    if (focus && !b && !cloud) {
        double least = 1e300;
        for (auto &o : view.bodies) {
            double d = glm::distance(o.r, target) - o.t->radius;
            if (d < least && !o.t->minor) {
                least = d;
                b = &o;
            }
        }
        glide = target - (b ? b->r : dvec3(0));
        pace = 5;
        focus = b ? b->t->id : 0;
    }
    // In a scenario to watch, the camera comes nearer to the debris. If the player turns the mouse wheel, the
    // distance is not the last automatic distance, and the camera leaves the zoom to the player.
    double wanted = 0;
    if (cloud)
        wanted = std::max(cloud->size * 7, 3 * cam.minDist);
    else if (b && b->t->kind == Kind::BlackHole && !line.sim.before.clouds.empty()) {
        // The gas of a broken star flies far away before a part of it comes back. Show this part.
        std::vector<double> away;
        for (auto &p : line.sim.before.pieces) away.push_back(glm::distance(p.r, b->r));
        if (away.size() > 50) {
            auto part = away.begin() + away.size() / 3;
            std::nth_element(away.begin(), part, away.end());
            wanted = std::clamp(*part * 2.6, startZoom, startZoom * 10);
        }
    }
    if (!wanted || setup < 0 || setups()[setup].group == Setup::Build)
        autoZoom = 0;
    else if (autoZoom == 0 || cam.wantDist == autoZoom)
        cam.wantDist = autoZoom = wanted;
    if (selected && !view.find(selected) && !view.cloud(selected)) selected = 0;
    glide *= std::exp(-dt * pace);
    dvec3 centre = b ? b->r : cloud ? cloud->r : middle();
    if (b || cloud) family.clear();
    target = centre + glide;
    cam.target = target;
    view.still = b ? focus : 0;
    cam.minDist = nearestView(b ? b->t : nullptr);
}

// Moves the camera to an object. With `zoom`, it also goes near to it.
void BuildScene::setFocus(uint32_t id, bool zoom) {
    const auto *b = view.find(id);
    const auto *cloud = view.cloud(id);
    dvec3 place = b ? b->r : cloud ? cloud->r : middle();
    glide = target - place; // the camera then moves smoothly from the old place to the new place
    focus = b || cloud ? id : 0;
    if (focus) selected = id;
    // The limit must change now. With the limit of the old object, the camera would stop far away from a
    // small planet if it comes from a star.
    cam.minDist = nearestView(b ? b->t : nullptr);
    if (b && zoom) cam.wantDist = b->t->radius * (b->t->light > 0 ? 9 : 5);
    if (cloud && zoom) cam.wantDist = cloud->size * 7;
    // After 1.5 s, the way that remains is 1 % of the distance to the object. Without this, the camera would
    // need much more time for a small planet that is far away.
    pace = std::clamp(std::log(glm::length(glide) / (.01 * cam.wantDist) + 1) / 1.5, 5., 25.);
}

// ------------------------------------------------------------------ The launch tool

// The point where the line from the camera through the mouse meets the launch plane.
bool BuildScene::onPlane(const View &v, vec2 m, dvec3 through, dvec3 &hit) const {
    dvec3 d = dvec3(v.fwd) + double(v.tanHalf) * ((2. * m.x / v.w - 1) * v.aspect() * dvec3(v.right) +
                                                  (1 - 2. * m.y / v.h) * dvec3(v.up));
    dvec3 n = normal(v);
    double slope = glm::dot(d, n), t = glm::dot(through - v.eye, n) / slope;
    if (std::abs(slope) < .015 * glm::length(d) || t <= 0)
        return false; // the line and the plane are parallel
    hit = v.eye + d * t;
    return true;
}

// Finds the place for the new object. With Shift, the mouse changes the height above the plane.
bool BuildScene::place(const View &v, vec2 m) {
    dvec3 n = normal(v);
    if (ImGui::GetIO().KeyShift && showCursor) {
        lift += (mouse.y - m.y) / v.pixels(1, glm::distance(cursor, v.eye));
        raised = true;
    } else if (!onPlane(v, m, target + n * lift, cursor))
        return false;
    else
        ground = cursor - n * lift;
    cursor = ground + n * lift;
    return true;
}

// In the picture, this length (km) is always 100 pixels long. A pull with this length gives the speed of a
// circular orbit.
double BuildScene::unitLength(const View &v) const {
    return 100. * pixel() / v.pixels(1, std::max(glm::distance(aim.r, v.eye), 1e-6));
}

// The name for the next object: the text of the player, or the type and a number.
std::string BuildScene::objectName() const {
    return title[0] ? title : std::string(launchTypes()[type].name) + " " + std::to_string(counter + 1);
}

// The object that the player launches now, with its place and its speed.
Thing BuildScene::object() const {
    Thing t = makeLaunch(type, amount[type], objectName());
    t.r = aim.r;
    t.v = aim.v;
    return t;
}

// The player selected a place. The object starts with the speed of a circular orbit.
void BuildScene::beginAim(dvec3 r) {
    base = line.at(line.now);
    aim = {};
    aim.on = true;
    aim.r = r;
    aim.home = base.around(r);
    if (aim.home.index >= 0) {
        dvec3 x = r - aim.home.r;
        double d = glm::length(x), m = launchTypes()[type].ring ? 0 : amount[type] * launchTypes()[type].unit;
        aim.circle = std::sqrt(kmG * base.opt.gravity * (aim.home.mass + m) / std::max(d, 1e-9));
        aim.forward = circleWay(turnAxis(base, aim.home.index), x);
        aim.v = aim.home.v + aim.forward * aim.circle;
        aim.outer = d * 1.25;
    } else {
        // In empty space there is no circular orbit. An object with the usual speed moves through a tenth of
        // the picture height in one second.
        double height = 2 * std::tan(cam.fov / 2) * glm::distance(r, cam.eye());
        aim.circle = std::min(.1 * height / std::max(rate, 1e-9), .2 * k::c_km);
    }
    aimed();
}

// The player changes the place, the type or the mass of the object that waits. The direction of its speed
// stays the same, and also its speed as a part of the speed of a circular orbit.
void BuildScene::moveAim(dvec3 r) {
    const Aim old = aim;
    beginAim(r);
    bool orbit = aim.home.index >= 0;
    if (orbit != (old.home.index >= 0)) return; // the object moved into empty space, or out of it
    if (!orbit) {
        aim.v = old.v;
        aim.circle = old.circle;
    } else if (old.circle > 0) {
        aim.v = aim.home.v + (old.v - old.home.v) * (aim.circle / old.circle);
        aim.outer = old.outer * glm::distance(r, aim.home.r) / glm::distance(old.r, old.home.r);
    }
    aimed();
}

// The place, the speed or the mass changed: calculate the forecast again.
void BuildScene::aimed() {
    if (!launchTypes()[type].ring) fore.begin(base, object());
}

bool BuildScene::press(const View &v, vec2 m) {
    if (!tool || goal >= 0 || view.pick(v, m, near_ * pixel()) >= 0 || !place(v, m)) return false;
    beginAim(cursor);
    aim.held = true;
    aim.from = m;
    return true;
}

// The mouse moves while the button is down. The arrow from the object to the mouse gives the speed: 100
// pixels are the speed of a circular orbit. For a ring, the mouse gives the outer edge.
void BuildScene::pull(const View &v, vec2 m) {
    if (!aim.on) return;
    dvec3 p;
    if (!onPlane(v, m, aim.r, p)) return;
    aim.pulled = glm::distance(m, aim.from) > 8 * pixel();
    if (launchTypes()[type].ring) {
        double inner = glm::distance(aim.r, aim.home.r), d = glm::distance(p, aim.home.r);
        aim.outer = aim.pulled ? std::max(inner * 1.02, d) : inner * 1.25;
        return;
    }
    dvec3 old = aim.v, pulled = p - aim.r, still = aim.home.index < 0 ? dvec3(0) : aim.home.v;
    double speed = std::min(glm::length(pulled) / unitLength(v) * aim.circle, .25 * k::c_km);
    if (aim.pulled)
        aim.v = still + glm::normalize(pulled) * speed;
    else
        aim.v = still + (aim.home.index < 0 ? dvec3(0) : aim.forward * aim.circle);
    if (old != aim.v) aimed();
}

// The button is up again. With "Launch on release" the object starts now. Otherwise the player can change the
// values in the menu first.
void BuildScene::release(const View &v, vec2 m) {
    if (!aim.on) return;
    pull(v, m);
    aim.held = false;
    if (quick) launch();
}

void BuildScene::launch() {
    if (!aim.on) return;
    const LaunchType &l = launchTypes()[type];
    std::string label = objectName();
    if (!l.ring && base.s.things.size() >= size_t(mostThings)) {
        messages.push_back(
            {app.wall, "There are already " + std::to_string(mostThings) + " objects", Event::Info});
        aim = {};
        return;
    }
    if (l.ring) {
        if (aim.home.index < 0) {
            messages.push_back({app.wall, "A ring needs an object in its centre", Event::Info});
            aim = {};
            return;
        }
        dvec3 at = aim.r;
        double inner = glm::distance(aim.r, aim.home.r), outer = aim.outer, m = amount[type] * l.unit;
        inner = std::max(inner, base.s.things[aim.home.index].radius * 1.05);
        outer = std::max(outer, inner * 1.02);
        Layers mix = l.mix;
        // The centre can be one object or a group, for example two stars.
        act("Launch: " + label, [=](Sandbox &w) { w.belt(w.around(at), inner, outer, m, 900, mix); }, true);
    } else {
        Thing t = object();
        for (auto &o : base.s.things)
            if (glm::distance(o.r, t.r) < o.radius + t.radius) {
                messages.push_back({app.wall, "This place is inside of " + o.name, Event::Info});
                aim = {};
                return;
            }
        act("Launch: " + label, [t](Sandbox &w) { w.launch(t); }, true, true);
    }
    ++counter;
    title[0] = 0;
    aim = {};
    if (raised) lift = 0, raised = false;
}

void BuildScene::hover(const View &v, vec2 m, bool inside) {
    over = inside && !aim.held ? view.pick(v, m, near_ * pixel()) : -1;
    showCursor = inside && tool && !aim.on && goal < 0 && over < 0 && place(v, m);
    mouse = m;
}

// A click without the launch tool, or on an object: select it.
void BuildScene::click(const View &v, vec2 m) {
    int i = view.pick(v, m, near_ * pixel());
    uint32_t id = i >= 0 ? view.bodies[i].t->id : view.pickCloud(v, m, 10 * pixel());
    if (!id) return;
    wantTab = "Object";
    if (selected == id)
        setFocus(id, false); // the second click: the camera follows this object
    else
        selected = id;
}

void BuildScene::keys() {
    bool ctrl = ImGui::GetIO().KeyCtrl;
    if (ImGui::IsKeyPressed(ImGuiKey_N, false)) tool = !tool, aim = {};
    if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) && aim.on) launch();

    if (ImGui::IsKeyPressed(ImGuiKey_C, false) && selected) setFocus(selected, false);
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Z, false) && goal < 0) back = true;
    const auto *b = view.find(selected);
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) && b && !onlyLaunch()) {
        uint32_t id = selected;
        act("Remove " + b->t->name, [id](Sandbox &w) { w.remove(id); });
    }
}

// Removes the arrow of the launch tool. The result is false when there is no arrow.
bool BuildScene::cancel() {
    bool was = aim.on;
    aim = {};
    return was;
}

// ------------------------------------------------------------------ The picture

// Text next to a 3D position. In contrast to App::label(), it always appears.
void BuildScene::text(const View &v, dvec3 p, const std::string &t, ImU32 colour, vec2 shift) const {
    vec2 s;
    if (!v.project(p, s)) return;
    float q = 1 / app.r.renderScale;
    auto *d = ImGui::GetBackgroundDrawList();
    ImVec2 z = ImGui::CalcTextSize(t.c_str()), at(s.x * q + shift.x, s.y * q + shift.y - z.y / 2);
    d->AddText({at.x + 1, at.y + 1}, IM_COL32(0, 0, 0, 220), t.c_str());
    d->AddText(at, colour, t.c_str());
}

// Circles around the centre of the orbit, with their distances. They show the launch plane.
void BuildScene::drawGrid(const View &v) {
    dvec3 c = target, n = normal(v);
    if (aim.on ? aim.home.index >= 0 : showCursor) {
        Home h = aim.on ? aim.home : line.sim.around(cursor);
        if (h.index >= 0) {
            const auto *b = view.find((aim.on ? base.s : line.sim.s).things[h.index].id);
            c = h.members == 1 && b ? b->r : h.r;
        }
    }
    c += n * glm::dot(target - c, n); // onto the plane of the mouse
    dvec3 x = glm::normalize(glm::cross(std::abs(n.z) < .9 ? dvec3(0, 0, 1) : dvec3(0, 1, 0), n)),
          y = glm::cross(n, x);
    double S = std::max(cam.dist, glm::distance(c, target)), R = 0;
    vec4 grey(.45f, .6f, .85f, .045f);
    // Rings with a round number in their name: in au for large distances, in km for small distances
    for (double unit : {1., k::au_km}) {
        double power = std::pow(10, std::floor(std::log10(S * 1.6 / unit)));
        for (double step : {.02, .05, .1, .2, .5, 1., 2., 5.}) {
            double ring = step * power * unit;
            if (ring < .08 * S || ring > 3 * S || (ring > .049 * k::au_km) != (unit > 1)) continue;
            circleLine(app, v, c, ring, grey, x, y, 1.1f);
            app.label(v, c + x * ring, distanceText(ring), IM_COL32(130, 160, 210, 150), -8);
            R = std::max(R, ring);
        }
    }
    for (int i = 0; i < 12; ++i) {
        double a = i * k::pi / 6;
        dvec3 d = x * cos(a) + y * sin(a);
        app.r.line(v.rel(c + d * (R * .04)), v.rel(c + d * R), vec4(vec3(grey), .03f), vec4(vec3(grey), .01f),
                   1.f);
    }
}

// The new object, the arrow of its speed and the forecast of its path.
void BuildScene::drawAim(const View &v) {
    auto &r = app.r;
    const LaunchType &l = launchTypes()[type];
    const vec4 blue(.35f, .75f, 1, .95f), warn(1, .55f, .25f, .95f);
    dvec3 n = normal(v), at = aim.on ? aim.r : cursor;
    if (std::abs(lift) > 0) { // a line down to the plane shows the height
        r.line(v.rel(at), v.rel(at - n * lift), {.5f, .7f, 1, .5f}, {.5f, .7f, 1, .5f}, 1.2f);
        circleLine(app, v, at - n * lift, 8 * pixel() / v.pixels(1, glm::distance(at, v.eye)),
                   {.5f, .7f, 1, .5f});
    }
    if (!aim.on) { // the player only moves the mouse: show the circular orbit for this place
        r.points.push_back({v.rel(at), 11 * pixel(), {.4f, .8f, 1, 2}});
        Home h = line.sim.around(at);
        if (h.index < 0) return;
        const auto *b = view.find(line.sim.s.things[h.index].id);
        dvec3 c = h.members == 1 && b ? b->r : h.r, x = at - c;
        double d = glm::length(x);
        if (d > 0)
            circleLine(app, v, c, d, {.35f, .75f, 1, .35f}, x / d, circleWay(turnAxis(line.sim, h.index), x),
                       1.3f);
        text(v, at, std::string(l.name) + ": " + distanceText(d) + " from " + centreName(line.sim, h),
             IM_COL32(150, 205, 255, 230), {12, -14});
        return;
    }
    dvec3 c = aim.home.index < 0 ? dvec3(0) : aim.home.r;
    if (l.ring) {
        if (aim.home.index < 0) {
            text(v, at, "A ring needs an object in its centre", IM_COL32(255, 180, 120, 255));
            return;
        }
        double inner = glm::distance(aim.r, c);
        for (int i = 0; i <= 14; ++i)
            circleLine(app, v, c, inner + (aim.outer - inner) * i / 14,
                       {.8f, .7f, .55f, i % 14 ? .16f : .8f});
        text(v, at, "Ring from " + distanceText(inner) + " to " + distanceText(aim.outer),
             IM_COL32(235, 215, 180, 255), {12, -14});
        return;
    }
    // The object itself
    double real = object().radius, dist = glm::distance(at, v.eye);
    r.spheres.push_back({v.rel(at),
                         float(std::max(real, double(5 * pixel() / v.pixels(1, dist)))),
                         {.35f, .7f, 1, .75f},
                         .6f});

    // The arrow. The two circles are the speed of a circular orbit and the escape speed.
    double L = unitLength(v);
    dvec3 still = aim.home.index < 0 ? dvec3(0) : aim.home.v, speed = aim.v - still;
    dvec3 x = glm::normalize(glm::cross(std::abs(n.z) < .9 ? dvec3(0, 0, 1) : dvec3(0, 1, 0), n)),
          y = glm::cross(n, x);
    if (aim.home.index >= 0) {
        circleLine(app, v, at, L, {.4f, 1, .55f, .5f}, x, y, 1.3f);
        circleLine(app, v, at, L * std::sqrt(2.), {1, .55f, .4f, .5f}, x, y, 1.3f);
        // The names of the circles are on the side that is opposite to the arrow.
        dvec3 back = glm::length(speed) > 0 ? -glm::normalize(speed) : x;
        text(v, at + back * L, "circle", IM_COL32(130, 255, 160, 200), {4, -9});
        text(v, at + back * L * std::sqrt(2.), "escape", IM_COL32(255, 160, 130, 200), {4, -9});
    }
    double fast = glm::length(speed);
    if (fast > 0 && aim.circle > 0) {
        dvec3 d = speed / fast, tip = at + d * (fast / aim.circle * L), side = glm::cross(dvec3(v.fwd), d);
        side = glm::length(side) > 1e-6 ? glm::normalize(side) : dvec3(v.right);
        double head = std::min(double(12 * pixel() / v.pixels(1, dist)), .4 * glm::distance(tip, at));
        vec4 yellow(1, .85f, .35f, 1);
        r.line(v.rel(at), v.rel(tip), yellow, yellow, 2.6f);
        r.line(v.rel(tip), v.rel(tip - d * head + side * (head * .5)), yellow, yellow, 2.6f);
        r.line(v.rel(tip), v.rel(tip - d * head - side * (head * .5)), yellow, yellow, 2.6f);
        char b[96];
        if (aim.home.index >= 0)
            snprintf(b, sizeof b, "%s  (%.2f x circular)", speedText(fast).c_str(), fast / aim.circle);
        else
            snprintf(b, sizeof b, "%s", speedText(fast).c_str());
        text(v, tip, b, IM_COL32(255, 225, 130, 255), {14, 0});
    }

    // The forecast. It grows from picture to picture.
    fore.grow(.005);
    const Forecast &f = fore.f;
    dvec3 centre = f.host || aim.home.index >= 0 ? c : dvec3(0);
    vec4 colour = f.hits ? warn : blue;
    size_t N = f.path.size();
    if (f.orbits && !f.hits && f.period > 0) // one turn is enough
        while (N > 2 && f.time[N - 1] > f.period * 1.01) --N;
    for (size_t i = 1; i < N; ++i) {
        // Dashes: a solid line would look like the trail of a real object.
        if (i / 3 % 2) continue;
        float a = .95f - .6f * float(i) / N;
        r.line(v.rel(centre + f.path[i - 1]), v.rel(centre + f.path[i]), vec4(vec3(colour), a),
               vec4(vec3(colour), a), 2);
    }
    if (N < 2) return;
    dvec3 end = centre + f.path[N - 1];
    auto nameOf = [&](uint32_t id) {
        const Thing *t = base.find(id);
        return t ? t->name : std::string("an object");
    };
    if (f.hits) {
        r.points.push_back({v.rel(end), 16 * pixel(), {1, .5f, .2f, 3}});
        text(v, end, (f.breaks ? "breaks near " : "hits ") + nameOf(f.hits) + " after " + spanText(f.hitTime),
             IM_COL32(255, 170, 110, 255));
    } else if (f.leaves)
        text(v, end, "leaves the system", IM_COL32(170, 210, 255, 255));
    if (f.passes && !f.hits) { // the nearest approach to a different object
        dvec3 p = centre + f.passAt;
        circleLine(app, v, p, 9 * pixel() / v.pixels(1, glm::distance(p, v.eye)), {1, .8f, .3f, .9f},
                   dvec3(v.right), dvec3(v.up));
        text(v, p,
             "passes " + nameOf(f.passes) + " at " + distanceText(f.passDistance) + " after " +
                 spanText(f.passTime),
             IM_COL32(255, 215, 120, 255));
    }
}

// The names of the objects, a mark for the selected object, and a text for the object below the mouse.
void BuildScene::drawNames(const View &v) {
    std::vector<const SystemView::Shown *> list;
    for (auto &b : view.bodies) list.push_back(&b);
    std::stable_sort(list.begin(), list.end(), [&](auto *a, auto *b) {
        bool x = a->t->id == selected, y = b->t->id == selected;
        return x != y ? x : a->t->mass > b->t->mass;
    });
    for (auto *b : list) {
        bool mine = b->t->id == selected;
        if ((b->t->minor && !mine) || (b->pixels > 300 && !mine)) continue;
        vec3 c = glm::mix(view.colour(*b), vec3(1), .3f) * 255.f;
        app.label(v, b->r, b->t->name, IM_COL32(int(c.x), int(c.y), int(c.z), mine ? 255 : 205),
                  b->pixels > 5 ? -b->pixels / app.r.renderScale - 9 : 0);
    }
    for (auto &c : view.clouds)
        app.label(v, c.r, c.name, IM_COL32(225, 200, 165, c.id == selected ? 255 : 190),
                  -v.pixels(c.size, glm::distance(c.r, v.eye)) / app.r.renderScale - 9);
    auto mark = [&](const SystemView::Shown &b, ImU32 colour) {
        vec2 s;
        if (!v.project(b.r, s) || b.pixels > v.h) return;
        float q = 1 / app.r.renderScale, R = b.pixels * q + 7;
        auto *d = ImGui::GetBackgroundDrawList();
        for (int i = 0; i < 4; ++i) // four short arcs
            d->PathArcTo({s.x * q, s.y * q}, R, i * 1.5708f + .45f, i * 1.5708f + 1.12f),
                d->PathStroke(colour, 2.f);
    };
    if (const auto *b = view.find(selected)) mark(*b, IM_COL32(110, 190, 255, 210));
    if (over >= 0 && over < int(view.bodies.size())) {
        const auto &b = view.bodies[over];
        mark(b, IM_COL32(255, 255, 255, 160));
        ImGui::BeginTooltip();
        ImGui::Text("%s", b.t->name.c_str());
        ImGui::TextDisabled("%s, %s", typeName(*b.t), massText(b.t->mass).c_str());
        ImGui::EndTooltip();
    }
}

// The buttons at the top right: light, gravity and magnetic fields.
void BuildScene::drawOverlays(const View &v) {
    auto &r = app.r;
    const Sandbox &w = line.sim;
    if (app.ov.radiation) {
        std::set<int> done; // two stars that are near to each other have one common zone
        for (auto &b : view.bodies) {
            if (b.t->light < 1e-7 || b.t->kind == Kind::BlackHole) continue;
            Home h = w.around(b.r + dvec3(std::sqrt(b.t->light) * k::au_km, 0, 0));
            double inner, outer;
            if (h.index < 0 || !done.insert(h.index).second || !zoneAround(w, h, inner, outer)) continue;
            const auto *host = h.members == 1 ? view.find(w.s.things[h.index].id) : nullptr;
            dvec3 c = host ? host->r : h.r - h.v * (w.s.t - line.now);
            // The lines between the edges are so wide that they touch each other. They fill the zone.
            float wide =
                std::clamp(v.pixels((outer - inner) / 22, glm::distance(c, v.eye)) * 1.25f, 2.f, 40.f);
            for (int i = 0; i <= 22; ++i)
                circleLine(app, v, c, inner + (outer - inner) * i / 22,
                           {.2f, .8f, .35f, i % 22 ? .055f : .7f}, {1, 0, 0}, {0, 1, 0},
                           i % 22 ? wide : 1.7f);
            circleLine(app, v, c, outer * 1.61, {.45f, .7f, 1, .6f});
            app.label(v, c + dvec3(0, (inner + outer) / 2, 0), "habitable zone",
                      IM_COL32(120, 255, 145, 230));
            app.label(v, c + dvec3(0, outer * 1.61, 0), "snow line", IM_COL32(140, 185, 255, 230));
        }
    }
    if (app.ov.gravity) {
        std::vector<Weight> list;
        for (auto &b : view.bodies) list.push_back({b.r, kmG * b.t->mass, b.t->radius});
        gravityNet(app, v, target, cam.dist * 1.25, list);
        // For the selected object: its zone of influence, and the distance at which tides break a moon.
        const auto *b = view.find(selected);
        dvec3 c, u;
        double m;
        if (b && b->t->mass > 1e20) {
            if (view.centre(w, *b, line.now, c, u, m)) {
                Elements e = elementsFromState(kmG * w.opt.gravity * (m + b->t->mass), b->r - c, b->v - u);
                double hill = e.a * (1 - e.e) * std::cbrt(b->t->mass / (3 * m));
                if (v.pixels(hill, glm::distance(b->r, v.eye)) > 8 && hill > b->t->radius) {
                    circleLine(app, v, b->r, hill, {.95f, .85f, .35f, .7f});
                    app.label(v, b->r + dvec3(0, hill, 0),
                              "Hill sphere of " + b->t->name + ": it can hold moons",
                              IM_COL32(255, 225, 120, 230));
                }
            }
            Thing moon = makeLaunch(2, .01, "");
            double roche = rocheLimit(moon, b->t->mass);
            if (v.pixels(roche, glm::distance(b->r, v.eye)) > 12 && roche > b->t->radius) {
                circleLine(app, v, b->r, roche, {1, .4f, .3f, .8f});
                app.label(v, b->r - dvec3(0, roche, 0), "Roche limit: tides break a moon",
                          IM_COL32(255, 140, 120, 235));
            }
        }
    }
    if (app.ov.magnetic)
        for (auto &b : view.bodies) {
            const Thing &t = *b.t;
            // A field needs a liquid part that conducts electricity, and rotation.
            bool dynamo = t.kind != Kind::BlackHole && !t.minor && glm::length(t.spin) > 0 &&
                          (t.kind != Kind::Planet || t.mass > .3 * k::Mearth);
            if (!dynamo || (t.id != selected && t.kind != Kind::NeutronStar)) continue;
            Thing q = t;
            q.turn = b.turn;
            dmat3 R = orientation(q);
            double tilt =
                t.kind == Kind::NeutronStar ? .6 : .17; // the magnetic axis is not the axis of rotation
            dvec3 ax = R * dvec3(sin(tilt), 0, cos(tilt)), e1 = R * dvec3(cos(tilt), 0, -sin(tilt)),
                  e2 = glm::cross(ax, e1);
            for (int a = 0; a < 12; ++a)
                for (double L : {1.7, 2.7, 4.2, 6.5}) { // field line of a dipole: r = L sin^2
                    double t0 = std::asin(std::sqrt(1 / L)), f = a * k::pi / 6;
                    vec3 last;
                    for (int i = 0; i <= 44; ++i) {
                        double h = t0 + (k::pi - 2 * t0) * i / 44, d = L * sin(h) * sin(h) * b.radius;
                        vec3 x = v.rel(b.r + (e1 * cos(f) + e2 * sin(f)) * (d * sin(h)) + ax * (d * cos(h)));
                        vec4 c(glm::mix(vec3(.3f, .55f, 1), vec3(1, .4f, .35f), i / 44.f), .5f);
                        if (i) r.line(last, x, c, c, 1.5f);
                        last = x;
                    }
                }
            if (t.kind == Kind::NeutronStar) // a pulsar: two beams of radio waves from the magnetic poles
                for (int side : {-1, 1})
                    for (int i = 0; i < 40; ++i) {
                        Rng g{uint64_t(i) * 31 + 7};
                        dvec3 d = glm::normalize(ax * double(side) + g.direction() * .09);
                        r.line(v.rel(b.r + d * b.radius), v.rel(b.r + d * b.radius * 60.),
                               {.6f, .8f, 1, .13f}, {.6f, .8f, 1, 0}, 2);
                    }
            app.label(v, b.r + ax * b.radius * 2.1, "magnetic axis", IM_COL32(150, 185, 255, 230));
            r.line(v.rel(b.r - ax * b.radius * 2.), v.rel(b.r + ax * b.radius * 2.), {1, .4f, .3f, .9f},
                   {.3f, .5f, 1, .9f}, 2);
        }
}

void BuildScene::draw(const View &v) {
    view.measure(v);
    view.draw(v, line.sim, line.now);
    if (tool) {
        drawGrid(v);
        if (aim.on || showCursor) drawAim(v);
    }
    drawOverlays(v);
    drawNames(v);
    app.r.flush();
}

void BuildScene::overlayNote() {
    if (app.ov.radiation)
        ui::note("Green: in the habitable zone, a planet can have liquid water. Blue: snow line.");
    if (app.ov.gravity)
        ui::note(
            "The net goes down where gravity is strong. Select an object to see its Hill sphere (yellow) "
            "and its Roche limit (red).");
    if (app.ov.magnetic)
        ui::note("Field lines of the selected object. Neutron stars also have two radio beams.");
}

// ------------------------------------------------------------------ The missions

void BuildScene::readProgress() {
    best.assign(missions().size(), 0);
    std::ifstream f(folder / "missions.txt");
    for (std::string s; std::getline(f, s);) { // one line for each mission: name, stars
        size_t comma = s.rfind(',');
        for (size_t i = 0; i < best.size() && comma != std::string::npos; ++i)
            if (s.substr(0, comma) == missions()[i].name)
                best[i] = std::clamp(atoi(s.c_str() + comma + 1), 0, 3);
    }
}

void BuildScene::writeProgress() const {
    std::error_code e;
    fs::create_directories(folder, e);
    std::ofstream f(folder / "missions.txt");
    for (size_t i = 0; i < best.size(); ++i)
        if (best[i]) f << missions()[i].name << "," << best[i] << "\n";
}

void BuildScene::checkMission() {
    if (mission < 0 || won || goal >= 0 || app.wall - checked < .15) return;
    checked = app.wall;
    const Mission &m = missions()[mission];
    if (!m.check(line.sim, progress)) return;
    won = true;
    stars = starsFor(m, line.launches());
    if (stars > best[mission]) {
        best[mission] = stars;
        writeProgress();
    }
}

// Three stars. n of them are full.
static std::string starText(int n) {
    std::string s;
    for (int i = 0; i < 3; ++i) s += i < n ? "\u2605" : "\u2606";
    return s;
}

// The present mission, in the middle at the top of the picture
void BuildScene::banner() {
    if (mission < 0) return;
    const Mission &m = missions()[mission];
    ImVec2 S = ImGui::GetIO().DisplaySize;
    float q = ImGui::GetFontSize() / 16.5f, y = ImGui::GetWindowPos().y;
    ImGui::SetNextWindowPos({S.x / 2 - 15 * q, y}, 0, {.5f, 0});
    ImGui::SetNextWindowSize({std::min(620 * q, S.x - 680 * q), 0});
    if (won) ImGui::PushStyleColor(ImGuiCol_Border, {1, .8f, .3f, .9f});
    ImGui::Begin("mission", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::PushFont(ui::bold, 0);
    if (won)
        ImGui::TextColored({1, .85f, .35f, 1}, "Mission complete: %s  %s", m.name, starText(stars).c_str());
    else
        ImGui::Text("Mission %d: %s", mission + 1, m.name);
    ImGui::PopFont();
    ui::remember("Mission", won ? std::to_string(stars) + " stars" : "open");
    if (won) {
        ImGui::Text("You used %d %s. Three stars need %d or less.", line.launches(),
                    line.launches() == 1 ? "launch" : "launches", m.par);
        if (mission + 1 < int(missions().size())) {
            if (ImGui::Button("Next mission")) {
                startMission(mission + 1);
                ImGui::End();
                ImGui::PopStyleColor();
                return;
            }
            ImGui::SameLine();
        }
        if (ImGui::Button("Try again")) {
            startMission(mission);
            ImGui::End();
            ImGui::PopStyleColor();
            return;
        }
    } else {
        ImGui::TextWrapped("%s", m.task);
        if (!progress.empty()) ImGui::TextColored({.55f, .85f, 1, 1}, "%s", progress.c_str());
        if (hint) ui::note(m.hint);
        if (ImGui::Button(hint ? "Hide the hint" : "Hint")) hint = !hint;
        ImGui::SameLine();
        if (ImGui::Button("Start again")) restart();
        ImGui::SameLine();
        ImGui::TextDisabled("Launches: %d", line.launches());
    }
    ImGui::End();
    if (won) ImGui::PopStyleColor();
}

// The last events, at the bottom left of the picture
void BuildScene::feed() {
    ImVec2 S = ImGui::GetIO().DisplaySize;
    float h = ImGui::GetTextLineHeightWithSpacing(), y = S.y - 124 * ImGui::GetFontSize() / 16.5f;
    auto *d = ImGui::GetBackgroundDrawList();
    int n = 0;
    for (size_t i = messages.size(); i-- > 0 && n < 6; ++n) {
        const Line &l = messages[i];
        float a = float(std::clamp((11 - (app.wall - l.shown)) / 2, 0., 1.));
        ImVec4 c = l.type == Event::Nova                                ? ImVec4(1, .8f, .45f, a)
                   : l.type == Event::Hit || l.type == Event::Shatter   ? ImVec4(1, .66f, .5f, a)
                   : l.type == Event::Moon                              ? ImVec4(.6f, 1, .7f, a)
                   : l.type == Event::Waves || l.type == Event::Swallow ? ImVec4(.75f, .7f, 1, a)
                                                                        : ImVec4(.85f, .9f, 1, a);
        d->AddText({17, y + 1 - n * h}, IM_COL32(0, 0, 0, int(220 * a)), l.text.c_str());
        d->AddText({16, y - n * h}, ImGui::ColorConvertFloat4ToU32(c), l.text.c_str());
    }
}

// ------------------------------------------------------------------ The menu

void BuildScene::launchMenu() {
    const auto &all = launchTypes();
    const LaunchType &l = all[type];
    if (ImGui::Checkbox("Launch tool", &tool)) aim = {};
    ImGui::SetItemTooltip("Key N. Off: the left mouse button also turns the camera");
    ImGui::SameLine();
    if (ImGui::Checkbox("Launch on release", &quick)) aim = {};
    ImGui::SetItemTooltip("On: the object starts when you release the mouse button.\n"
                          "Off: the object waits. You can change all numbers, then press \"Launch now\"");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##type", l.name, ImGuiComboFlags_HeightLarge)) {
        for (size_t i = 0; i < all.size(); ++i) {
            if (ImGui::Selectable(all[i].name, int(i) == type)) {
                type = int(i);
                if (aim.on) moveAim(aim.r);
            }
            ImGui::SetItemTooltip("%s", all[i].info);
        }
        ImGui::EndCombo();
    }
    char b[64];
    snprintf(b, sizeof b, "%%.3g %s", l.unitName);
    if (ui::slide("Mass", &amount[type], l.least, l.most, b, true) && aim.on) moveAim(aim.r);
    if (l.ring)
        ui::note(l.info);
    else {
        Thing t = makeLaunch(type, amount[type], "x");
        double volume = 4 / 3. * k::pi * std::pow(t.radius * 1000, 3);
        ui::row("Type", "%s", typeName(t));
        ui::row("Radius", "%s", distanceText(t.radius).c_str());
        if (t.kind != Kind::BlackHole)
            ui::row("Mean density", "%s kg/m\u00b3", number(t.mass / volume).c_str());
        if (t.light > 1e-6) ui::row("Light", "%s Suns, %.0f K", number(t.light).c_str(), t.temperature);
    }
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##name", ("Name: " + objectName()).c_str(), title, sizeof title);
    int side = facing;
    ImGui::RadioButton("Flat plane", &side, 0);
    ImGui::SetItemTooltip("The mouse moves on the plane of the orbits");
    ImGui::SameLine();
    ImGui::RadioButton("Plane faces the camera", &side, 1);
    facing = side;
    double part = lift / std::max(cam.dist, 1e-9);
    if (ui::slide("Height above the plane (part of the camera distance)", &part, -1, 1, "%.2f"))
        lift = part * cam.dist, raised = false;
    if (std::abs(lift) > 0 && ImGui::Button("Height = 0")) lift = 0;
    if (aim.on)
        aimMenu();
    else if (tool)
        ui::note(
            "Click in space: the object goes on a circular orbit. Press and pull: the arrow is its speed.");
    if (!aim.on && ImGui::Button("Place it with numbers")) {
        quick = false;
        tool = true;
        // The object starts on the left side of the picture, because the menu is on the right side.
        double d = cam.dist * .4;
        dvec3 left = glm::cross(dvec3(0, 0, 1), target - cam.eye());
        left = glm::length(left) > 1e-6 * cam.dist ? glm::normalize(left) : dvec3(1, 0, 0);
        beginAim(target + left * d + dvec3(0, 0, lift));
    }
    if (line.canUndo()) ImGui::SameLine();
    undoButton();
    if (int later = line.laterActions()) {
        snprintf(b, sizeof b, "A launch now removes %d later %s.", later, later == 1 ? "action" : "actions");
        ImGui::PushStyleColor(ImGuiCol_Text, {1, .75f, .4f, 1});
        ImGui::TextWrapped("%s", b);
        ImGui::PopStyleColor();
    }
}

// The button "Undo". It appears only after an action of the player.
void BuildScene::undoButton() {
    if (!line.canUndo()) return;
    if (ImGui::Button("Undo")) back = true;
    ImGui::SetItemTooltip("Ctrl + Z: go back to the time of the last action, and remove it");
}

// The numbers of an object that waits for its launch
void BuildScene::aimMenu() {
    const LaunchType &l = launchTypes()[type];
    bool orbit = aim.home.index >= 0;
    ui::title("Before the launch", "scene-build");
    dvec3 c = orbit ? aim.home.r : dvec3(0), x = aim.r - c, still = orbit ? aim.home.v : dvec3(0);
    double d = glm::length(x);
    if (orbit) ui::row("Around", "%s", centreName(base, aim.home).c_str());
    // The distance. The range of the slider follows the present distance, but not while the player moves it:
    // the range would then run away from the mouse.
    static double middle_ = 0;
    if (!ImGui::IsAnyItemActive()) middle_ = d;
    double least = orbit ? base.s.things[aim.home.index].radius * 1.02 : 1;
    double unit = middle_ > .02 * k::au_km ? k::au_km : middle_ > 1e5 ? 1000 : 1, place_ = d / unit;
    const std::string in = unit > 1000 ? " (au)" : unit > 1 ? " (thousand km)" : " (km)";
    const char *digits = unit > 1 ? "%.5g" : "%.0f";
    if (ui::slide(("Distance" + in).c_str(), &place_, std::max(least, middle_ * .2) / unit,
                  middle_ * 5 / unit, digits, true) &&
        d > 0) {
        moveAim(c + x * (place_ * unit / d));
        return; // the other numbers belong to the old place. The next picture shows the new ones
    }
    if (l.ring) {
        double wide = aim.outer / unit;
        if (ui::slide(("Outer edge" + in).c_str(), &wide, d * 1.01 / unit, d * 6 / unit, digits, true))
            aim.outer = wide * unit;
    } else {
        // Speed, as a part of the circular speed, and its direction
        dvec3 u = aim.v - still, out = d > 0 ? x / d : dvec3(1, 0, 0), up = glm::cross(out, aim.forward);
        double fast = glm::length(u), part = aim.circle > 0 ? fast / aim.circle : 0;
        dvec3 w = fast > 0 ? u / fast : aim.forward;
        double angle = std::atan2(glm::dot(w, out), glm::dot(w, aim.forward)) * 180 / k::pi,
               climb = std::asin(std::clamp(glm::dot(w, up), -1., 1.)) * 180 / k::pi;
        bool change = ui::slide(orbit ? "Speed (circular orbit = 1)" : "Speed (part of the usual speed)",
                                &part, 0, 3, "%.3f");
        change |= ui::slide("Direction (0 = along the orbit, 90 = away)", &angle, -180, 180, "%.0f\u00b0",
                            false, "maths-kepler");
        change |= ui::slide("Angle above the plane", &climb, -90, 90, "%.0f\u00b0");
        if (change) {
            double a = angle * k::pi / 180, b = climb * k::pi / 180;
            aim.v = still + (aim.forward * (cos(a) * cos(b)) + out * (sin(a) * cos(b)) + up * sin(b)) *
                                std::min(std::max(part, 1e-6) * aim.circle, .25 * k::c_km);
            aimed();
            u = aim.v - still;
            fast = glm::length(u);
        }
        double m = amount[type] * l.unit;
        ui::row("Speed", "%s", speedText(fast).c_str());
        ui::row("Momentum", "%s kg m/s", number(m * fast * 1000).c_str());
        ui::row("Kinetic energy", "%s J", number(.5 * m * fast * fast * 1e6).c_str());
        const Forecast &f = fore.f;
        if (f.hits) {
            const Thing *t = base.find(f.hits);
            ui::row("Forecast", "%s %s", f.breaks ? "it breaks near" : "it hits",
                    t ? t->name.c_str() : "an object");
            ui::row("After", "%s", spanText(f.hitTime).c_str());
        } else if (f.orbits) {
            ui::row("Forecast", "one turn in %s", spanText(f.period).c_str());
            ui::row("Nearest, farthest", "%s, %s", distanceText(f.nearest).c_str(),
                    distanceText(f.farthest).c_str());
        } else if (orbit)
            ui::row("Forecast", "it flies away");
    }
    if (ImGui::Button("Launch now", {140 * ImGui::GetFontSize() / 16.5f, 0})) launch();
    ImGui::SetItemTooltip("Enter");
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) aim = {};
}

void BuildScene::systemMenu() {
    static const char *names[] = {"Your own system", "Real systems", "Watch what happens"};
    int column = 0;
    for (int g = 0; g < 3; ++g) {
        ImGui::TextDisabled("%s", names[g]);
        column = 0;
        for (size_t i = 0; i < setups().size(); ++i) {
            const Setup &s = setups()[i];
            if (s.group != g) continue;
            if (column++ % 2) ImGui::SameLine();
            bool on = mission < 0 && setup == int(i);
            if (on) ImGui::PushStyleColor(ImGuiCol_Button, {.2f, .45f, .85f, 1});
            float w = (ImGui::GetContentRegionMax().x - ImGui::GetStyle().WindowPadding.x - 8) / 2;
            if (ImGui::Button(s.name, {w, 0})) open(int(i), -1);
            if (on) ImGui::PopStyleColor();
            ImGui::SetItemTooltip("%s", s.info);
        }
    }
}

void BuildScene::missionMenu() {
    int sum = 0;
    for (int b : best) sum += b;
    ImGui::TextDisabled("%d of %d stars", sum, int(best.size()) * 3);
    for (size_t i = 0; i < missions().size(); ++i) {
        const Mission &m = missions()[i];
        ImGui::PushID(int(i));
        ImGui::TextColored(best[i] ? ImVec4(1, .82f, .35f, 1) : ImVec4(.4f, .45f, .55f, 1), "%s",
                           starText(best[i]).c_str());
        ImGui::SameLine();
        if (ImGui::Selectable(m.name, mission == int(i))) startMission(int(i));
        ImGui::SetItemTooltip("%s", m.task);
        ImGui::PopID();
    }
    if (mission >= 0 && ImGui::Button("Leave the mission")) {
        mission = -1; // the system stays
        about = setups()[setup].info;
    }
}

// The data of the selected object, and what the player can do with it
void BuildScene::objectMenu() {
    const auto *b = view.find(selected);
    if (const auto *c = b ? nullptr : view.cloud(selected)) { // the debris of a broken object
        ImGui::PushFont(ui::bold, 0);
        ImGui::TextUnformatted(c->name.c_str());
        ImGui::PopFont();
        ui::row("Pieces", "%d", c->count);
        ui::row("Mass", "%s", massText(c->mass).c_str());
        ui::row("Size", "%s", distanceText(2 * c->size).c_str());
        uint32_t id = c->id;
        if (ImGui::Button("Go to it")) setFocus(id, true);
        ImGui::SameLine();
        if (ImGui::Button("Follow")) setFocus(id, false);
        return;
    }
    if (!b) {
        ui::note("Click an object to select it. A second click makes the camera follow it.");
        return;
    }
    const Thing &t = *b->t;
    uint32_t id = t.id;
    ImGui::PushFont(ui::bold, 0);
    ImGui::TextUnformatted(t.name.c_str());
    ImGui::PopFont();
    double volume = 4 / 3. * k::pi * std::pow(t.radius * 1000, 3), I = inertia(t);
    ui::row("Type", "%s", typeName(t));
    ui::row("Mass", "%s kg", number(t.mass).c_str());
    ui::row("", "%s", massText(t.mass).c_str());
    ui::row(t.kind == Kind::BlackHole ? "Event horizon" : "Radius", "%s", distanceText(t.radius).c_str());
    if (t.kind != Kind::BlackHole) ui::row("Mean density", "%s kg/m\u00b3", number(t.mass / volume).c_str());
    if (t.kind == Kind::Planet) {
        if (!b->dark) ui::row("Temperature", "%.0f K (light of the stars)", b->warm);
        if (b->heat > 0) ui::row("After the impact", "%.0f K", b->heat);
        // The composition, the largest part first. Two parts fit in one line of the menu.
        double sum = t.mix.iron + t.mix.rock + t.mix.water + t.mix.gas;
        std::vector<std::pair<double, const char *>> parts{
            {t.mix.iron, "iron"}, {t.mix.rock, "rock"}, {t.mix.water, "water"}, {t.mix.gas, "gas"}};
        std::stable_sort(parts.begin(), parts.end(), [](auto &a, auto &b) { return a.first > b.first; });
        std::string mix[2];
        for (size_t i = 0; i < parts.size(); ++i)
            if (parts[i].first / sum > .005) {
                char p[48];
                snprintf(p, sizeof p, "%s%.0f %% %s", i % 2 ? ", " : "", parts[i].first / sum * 100,
                         parts[i].second);
                mix[i / 2] += p;
            }
        ui::row("Made of", "%s", mix[0].c_str());
        if (!mix[1].empty()) ui::row("", "%s", mix[1].c_str());
    } else if (t.light > 0)
        ui::row("Light", "%s Suns, %.0f K", number(t.light).c_str(), t.temperature);
    if (t.kind == Kind::BlackHole && t.feed > 0)
        ui::row("Mass that falls in", "%s kg/s", number(t.feed).c_str());
    if (I > 0 && glm::length(t.spin) > 0)
        ui::row("One rotation", "%s", spanText(2 * k::pi * I / glm::length(t.spin)).c_str());
    ui::row("Impacts", "%d", t.hits);
    // The orbit
    dvec3 c(0), u(0);
    double m = 0;
    bool orbit = view.centre(line.sim, *b, line.now, c, u, m);
    double speed = glm::length(b->v - u);
    if (orbit) {
        Elements e = elementsFromState(kmG * line.sim.opt.gravity * (m + t.mass), b->r - c, b->v - u);
        ui::row("Distance", "%s", distanceText(glm::distance(b->r, c)).c_str());
        ui::row("Nearest, farthest", "%s, %s", distanceText(e.a * (1 - e.e)).c_str(),
                distanceText(e.a * (1 + e.e)).c_str());
        ui::row("Eccentricity", "%.4f", e.e);
        // An object that falls straight to the centre has no orbit plane.
        if (std::isfinite(e.i)) ui::row("Tilt of the orbit", "%.2f\u00b0", e.i * 180 / k::pi);
        ui::row("One turn", "%s",
                spanText(2 * k::pi * std::sqrt(e.a * e.a * e.a / (kmG * line.sim.opt.gravity * (m + t.mass))))
                    .c_str());
        ui::row("Turns", "%.2f", t.turned / (2 * k::pi));
    }
    ui::row("Speed", "%s", speedText(speed).c_str());
    ui::row("Momentum", "%s kg m/s", number(t.mass * speed * 1000).c_str());
    ui::row("Kinetic energy", "%s J", number(.5 * t.mass * speed * speed * 1e6).c_str());

    if (ImGui::Button("Go to it")) setFocus(id, true);
    ImGui::SameLine();
    if (ImGui::Button("Follow")) setFocus(id, false);
    ImGui::SetItemTooltip("Key C");
    if (onlyLaunch()) {
        ui::note("In a mission, you can only launch objects.");
        undoButton();
        return;
    }
    ImGui::SameLine();
    if (ImGui::Button("Remove")) act("Remove " + t.name, [id](Sandbox &w) { w.remove(id); });
    if ((t.kind == Kind::Star && t.mass > 8 * k::Msun) || t.kind == Kind::WhiteDwarf) {
        ImGui::SameLine();
        if (ImGui::Button("Explode")) act(t.name + " explodes", [id](Sandbox &w) { w.explode(id); });
    }
    // The buttons for the speed change the motion relative to the centre of the orbit.
    ImGui::TextDisabled("Speed");
    auto push = [&](const char *name, double f) {
        if (ImGui::Button(name))
            act(std::string(name) + ": " + t.name, [id, f](Sandbox &w) {
                for (size_t i = 0; i < w.s.things.size(); ++i)
                    if (w.s.things[i].id == id) {
                        Home h = w.home(i);
                        dvec3 still = h.index < 0 ? dvec3(0) : h.v;
                        w.s.things[i].v = still + (w.s.things[i].v - still) * f;
                    }
            });
    };
    push("-10 %", .9);
    ImGui::SameLine();
    push("+10 %", 1.1);
    ImGui::SameLine();
    push("Stop", 0);
    ImGui::SameLine();
    push("Reverse", -1);
    undoButton();
    if (line.canUndo() && orbit) ImGui::SameLine();
    if (orbit && ImGui::Button("Make the orbit a circle"))
        act("Circular orbit: " + t.name, [id](Sandbox &w) {
            for (size_t i = 0; i < w.s.things.size(); ++i) {
                Thing &q = w.s.things[i];
                if (q.id != id) continue;
                Home h = w.home(i);
                if (h.index < 0) return;
                dvec3 x = q.r - h.r, L = glm::cross(x, q.v - h.v);
                double d = glm::length(x), v = std::sqrt(kmG * w.opt.gravity * (h.mass + q.mass) / d);
                if (glm::length(L) < 1e-9 * d * v) L = turnAxis(w, h.index); // it stands still
                q.v = h.v + circleWay(glm::normalize(L), x) * v;
            }
        });
    // The mass. The change is one action at the moment when the player releases the slider.
    static uint32_t edited = 0;
    static double wanted = 1;
    if (edited != id || !ImGui::IsAnyItemActive()) edited = id, wanted = 1;
    ui::slide("Change the mass (now = 1)", &wanted, .01, 100, "x %.3g", true);
    if (ImGui::IsItemDeactivatedAfterEdit() && wanted != 1) {
        double f = wanted;
        act("New mass: " + t.name, [id, f](Sandbox &w) { w.changeMass(id, f); });
        wanted = 1;
    }
}

void BuildScene::listMenu() {
    std::vector<const SystemView::Shown *> list;
    for (auto &b : view.bodies) list.push_back(&b);
    std::stable_sort(list.begin(), list.end(), [](auto *a, auto *b) { return a->t->mass > b->t->mass; });
    size_t pieces = line.sim.s.pieces.size();
    ImGui::TextDisabled("%d %s, %d %s of debris", int(list.size()), list.size() == 1 ? "object" : "objects",
                        int(pieces), pieces == 1 ? "piece" : "pieces");
    if (ImGui::BeginTable("objects", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        // The numbers get the width that they need. The name gets the rest.
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Mass", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Distance", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableHeadersRow();
        for (size_t i = 0; i < list.size() && i < 40; ++i) {
            const auto &b = *list[i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::PushID(int(b.t->id));
            if (ImGui::Selectable(b.t->name.c_str(), b.t->id == selected,
                                  ImGuiSelectableFlags_SpanAllColumns |
                                      ImGuiSelectableFlags_AllowDoubleClick)) {
                selected = b.t->id;
                if (ImGui::IsMouseDoubleClicked(0)) setFocus(b.t->id, true);
            }
            ImGui::SetItemTooltip("%s", b.t->name.c_str()); // a long name does not fit into the column
            ImGui::PopID();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(massText(b.t->mass).c_str());
            ImGui::TableNextColumn();
            dvec3 c, u;
            double m;
            if (view.centre(line.sim, b, line.now, c, u, m))
                ImGui::TextUnformatted(distanceText(glm::distance(b.r, c)).c_str());
        }
        ImGui::EndTable();
    }
    for (auto &c : view.clouds) {
        ImGui::PushID(int(c.id));
        if (ImGui::Selectable(c.name.c_str(), c.id == selected)) selected = c.id;
        ImGui::PopID();
    }
    if (ImGui::Button("Centre of mass")) focus = 0, setFocus(0, false);
    ImGui::SetItemTooltip("The camera looks at the centre of the complete system");
    ImGui::SameLine();
    if (ImGui::Button("See everything")) {
        double far_ = 0;
        for (auto &b : view.bodies)
            if (!b.t->minor) far_ = std::max(far_, glm::distance(b.r, target));
        if (far_ > 0) cam.wantDist = far_ * 2.6;
    }
}

void BuildScene::logMenu() {
    // All events up to now. A click goes to the time of the event.
    const auto &all = line.sim.s.events;
    int n = 0;
    for (size_t i = all.size(); i-- > 0 && n < 30;) {
        const Event &e = all[i];
        if (e.time > line.now) continue;
        ++n;
        ImGui::PushID(int(i));
        ImGui::TextDisabled("%s", timeText(e.time).c_str());
        if (ImGui::IsItemClicked()) seek(std::max(0., e.time - 2 * std::max(e.span, 0.)));
        ImGui::SetItemTooltip("Click: go to this time");
        ImGui::TextWrapped("%s", e.text.c_str());
        ImGui::PopID();
    }
    if (!n) ui::note("Nothing happened yet.");
}

void BuildScene::physicsMenu() {
    if (onlyLaunch()) ui::note("In a mission, you cannot change the laws of physics.");
    ImGui::BeginDisabled(onlyLaunch());
    static double g = 1;
    if (!ImGui::IsAnyItemActive()) g = line.sim.opt.gravity;
    ui::slide("Strength of gravity (real = 1)", &g, 0, 5, "%.2f", false, "maths-gravity");
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        double x = g;
        act("Gravity x " + number(x), [x](Sandbox &w) { w.opt.gravity = x; });
    }
    auto option = [&](const char *name, const char *tip, bool Sandbox::Options::*field) {
        bool on = line.sim.opt.*field;
        if (ImGui::Checkbox(name, &on))
            act(std::string(name) + (on ? ": on" : ": off"), [=](Sandbox &w) { w.opt.*field = on; });
        ImGui::SetItemTooltip("%s", tip);
    };
    option("Relativity", "Orbits near heavy objects turn slowly. Dense objects send out gravitational waves",
           &Sandbox::Options::relativity);
    option("Tides", "A heavy object can break a different object that comes too near",
           &Sandbox::Options::tides);
    option("Gravity of the debris", "Debris attracts debris, thus new moons can grow",
           &Sandbox::Options::discs);
    ImGui::EndDisabled();
    ImGui::Checkbox("Slow motion at impacts", &slowMotion);
    ImGui::Checkbox("Finish slow discs automatically", &finishAlone);
    ImGui::SetItemTooltip("If a disc of debris needs too much calculation, the program uses its final state");
    ImGui::BeginDisabled(onlyLaunch());
    if (line.sim.hasDiscs() && ImGui::Button("Finish the discs now"))
        act("Finish the discs", [](Sandbox &w) { w.finishDiscs(); });
    if (!line.sim.s.pieces.empty() && ImGui::Button("Remove the debris"))
        act("Remove the debris", [](Sandbox &w) {
            for (auto &p : w.s.pieces) w.s.lostMass += p.mass, w.s.lostMomentum += p.mass * p.v;
            w.s.pieces.clear();
        });
    ImGui::EndDisabled();
    // The laws of conservation. The sum over all pairs needs some time, thus only two times in a second.
    if (app.wall - measured > .5 || measured < 0) {
        measured = app.wall;
        energy = line.sim.energy() * 1e6;
        heat = line.sim.s.heat * 1e6;
        momentum = glm::length(line.sim.momentum()) * 1000;
        spin = glm::length(line.sim.angularMomentum()) * 1e6;
        mass = line.sim.totalMass();
    }
    ui::row("Total mass", "%s", massText(mass).c_str());
    ui::row("Energy", "%s J", number(energy, 5).c_str());
    ui::row("Heat of impacts", "%s J", number(heat).c_str());
    ui::row("Momentum", "%s kg m/s", number(momentum).c_str());
    ui::row("Angular momentum", "%s kg m\u00b2/s", number(spin, 5).c_str());
    ui::note("An impact changes energy of motion into heat. The angular momentum does not change.");
}

void BuildScene::fileMenu() {
    ImGui::SetNextItemWidth(-90 * ui::unit());
    ImGui::InputText("##file", fileName, sizeof fileName);
    // Only characters that each file system accepts. In UTF-8, all bytes of a letter such as "é" are >= 128.
    std::u8string clean;
    for (unsigned char c : std::string(fileName))
        if (c >= 128 || isalnum(c) || strchr(" -_", c)) clean += char8_t(c);
    const fs::path file = folder / (clean + u8".csv");
    std::error_code e;
    bool old = !clean.empty() && fs::exists(file, e);
    ImGui::SameLine();
    // The text after "###" is the internal name of the button. It stays the same when the visible text
    // changes.
    if (ImGui::Button(old ? "Replace###save" : "Save###save")) {
        fs::create_directories(folder, e);
        // The file also gets the speed of the clock and the view of the camera.
        const auto *b = view.find(focus);
        FileView v{rate, cam.dist * 2 * std::tan(cam.fov / 2) * 16 / 9, b ? b->t->name : ""};
        fileNote = clean.empty()                                  ? "Write a name first"
                   : saveSystem(line.at(line.now), utf8(file), v) ? "Saved: " + utf8(file.filename())
                                                                  : "The program cannot write this file";
    }
    if (!fileNote.empty()) ui::note(fileNote.c_str());
    if (fs::exists(folder, e))
        for (auto &f : fs::directory_iterator(folder, e)) {
            if (f.path().extension() != ".csv") continue;
            std::string n = utf8(f.path().stem());
            if (!ImGui::Button(("Load " + n).c_str())) continue;
            Sandbox w;
            FileView v;
            if (loadSystem(utf8(f.path()), w, &v)) {
                if (v.width <= 0) { // a file without a view: show all objects around their centre of mass
                    dvec3 centre(0);
                    double mass = 0, far_ = 1000;
                    for (auto &t : w.s.things) centre += t.mass * t.r, mass += t.mass;
                    if (mass > 0) centre /= mass;
                    for (auto &t : w.s.things)
                        far_ = std::max(far_, glm::distance(t.r, centre) + 6 * t.radius);
                    v = {rate, far_ * 3, ""};
                }
                loaded = w;
                fileView = v;
                openSystem(loaded, fileView);
                fileNote = "Loaded: " + n;
            } else
                fileNote = "This file is not correct: " + n;
            break;
        }
}

void BuildScene::panel() {
    banner();
    feed();
    // The pages of the menu
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {6, 5});
    bool tabs = ImGui::BeginTabBar("pages");
    ImGui::PopStyleVar();
    if (!tabs) return;
    auto page = [&](const char *name) {
        bool now_ = wantTab && !strcmp(wantTab, name);
        if (now_) wantTab = nullptr;
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {6, 5});
        bool open = ImGui::BeginTabItem(name, nullptr, now_ ? ImGuiTabItemFlags_SetSelected : 0);
        ImGui::PopStyleVar();
        return open;
    };
    if (page("Launch")) {
        launchMenu();
        ImGui::EndTabItem();
    }
    if (page("Object")) {
        objectMenu();
        ui::title("All objects");
        listMenu();
        ImGui::EndTabItem();
    }
    if (page("Systems")) {
        systemMenu();
        ui::title("Save and load");
        fileMenu();
        ImGui::EndTabItem();
    }
    if (page("Missions")) {
        missionMenu();
        ImGui::EndTabItem();
    }
    if (page("More")) {
        ui::title("Physics", "maths-gravity");
        physicsMenu();
        ui::title("View");
        double s = view.smallest, f = view.fill;
        if (ui::slide("Smallest size of an object (pixels)", &s, .5, 12, "%.1f")) view.smallest = float(s);
        if (ui::slide("Light on the night side", &f, 0, .5, "%.2f")) view.fill = float(f);
        ImGui::Checkbox("Trails", &view.trails);
        ImGui::SameLine();
        ImGui::Checkbox("Present orbits", &view.orbits);
        if (!view.lit())
            ui::note("This system has no star. A lamp gives light, thus you can see the objects.");
        ui::title("Log");
        logMenu();
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
}

// The main program makes the scene with this function when the player opens it for the first time.
ScenePtr makeBuild(App &a) { return std::make_unique<BuildScene>(a); }
} // namespace qc
