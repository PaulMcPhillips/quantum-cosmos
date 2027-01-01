// A space is a part of the world with its own physics, its own unit of length and its own clock. Examples: a
// box of molecules, one atom, a planetary system, two galaxies. No computer can calculate all scales in one
// simulation: one second of a planet has 10^15 steps of a molecule. Thus a world is a tree of spaces. A small
// space has a place in a larger one, and the camera can go from one to the other.
//
// A space has three parts:
//   - the plan: everything that a file saves (settings, objects, changes at certain times)
//   - the simulation: it starts from the plan, and it can always start again
//   - the picture
// It has no menus. The function describe() tells a program which settings, measurements and actions exist.
#pragma once
#include "../core/text.h"
#include "../physics/cosmic.h"
#include "engine.h"
#include "properties.h"
#include <memory>

namespace qc {
// An object that one space gives to a different space, for example a planet from the Forge.
struct CustomBody {
    std::string name, kind;
    int id = 0; // the scene gives each object a number of its own, because two objects can have the same name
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

// ---------------------------------------------------------------- the plan
// Something that the user puts into a space, for example a planet or 40 water molecules.
struct Object {
    uint32_t id = 0;
    std::string type, name;
    Values values; // the state at the start
    bool shown = true;

    // These functions return the variable with this name. If it does not exist yet, they make it.
    double &number(const char *id, double usual) { return get<double>(id, usual); }

    bool &flag(const char *id, bool usual) { return get<bool>(id, usual); }

    std::string &text(const char *id, const std::string &usual) { return get<std::string>(id, usual); }

    dvec3 &point(const char *id, dvec3 usual) { return get<dvec3>(id, usual); }

private:
    template <class T>
    T &get(const char *id, const T &usual) {
        auto [at, fresh] = values.try_emplace(id, usual);
        if (!std::holds_alternative<T>(at->second)) { // a file has the wrong type
            if constexpr (std::is_same_v<T, double>) at->second = asNumber(at->second);
            if constexpr (std::is_same_v<T, bool>) at->second = asSwitch(at->second);
            if constexpr (std::is_same_v<T, std::string>) at->second = asText(at->second);
            if constexpr (std::is_same_v<T, dvec3>) at->second = asPoint(at->second);
        }
        return std::get<T>(at->second);
    }
};

// A change at a certain time: a setting gets a new value, or an action happens.
struct Change {
    double time = 0;     // in the unit of the clock of the space
    uint32_t object = 0; // 0 = the space itself
    std::string item;    // Properties::Item::id
    Value value;         // not used for an action
};

// Everything that a file saves about a space.
struct Plan {
    uint32_t id = 0, parent = 0; // the larger space. 0 = none
    uint32_t host = 0;           // the object of the larger space that carries this space. 0 = a fixed place
    dvec3 place{0};              // in the larger space (relative to the host), in its unit
    std::string type, name;
    Values values; // only the settings that are different from the usual ones
    std::vector<Object> objects;
    std::vector<Change> changes; // in the order of time
    double rate = 0;             // speed of the clock. 0 = the usual speed
    std::string note;            // a text of the user

    Object *find(uint32_t object);
    const Object *find(uint32_t object) const;
};

// One type of object that the user can put into a space. The editor shows these types in its library.
struct ObjectType {
    std::string id, name, info;
    Values usual;           // its settings at the start
    std::string group = ""; // headline in the library
};

// Where an object is now. The editor puts its marks and its handles there.
struct Spot {
    dvec3 place{0}, speed{0}; // units of the space, and units for each unit of time
    double radius = 0;
    bool moves = false; // `speed` has a meaning
};

// ---------------------------------------------------------------- the space
class Space {
public:
    explicit Space(Engine &e) : engine(e) {}

    virtual ~Space() = default;
    Space(const Space &) = delete;
    Space &operator=(const Space &) = delete;

    Engine &engine;
    Plan plan;
    Camera cam;
    bool playing = true, ready = false;
    double rate = 1;         // units of its clock in one second of real time
    // The speed of the clock comes from the zoom level, see paceByZoom(). It is on at the start,
    // because a single speed can never suit a scene that reaches from a planet to a galaxy. Any command
    // of the user that sets a speed turns it off.
    bool followZoom = true;

    // ---- How much the picture calms things that move by themselves
    //
    // Some scenes show the world at the size at which heat itself moves matter. A protein at body heat
    // is struck by water molecules about ten thousand billion times in a second, and every strike moves
    // it; a worm beats its body twice a second and the clock of that scene runs hours in one second. All
    // of that is true, and all of it is hard to watch. These settings do not change the physics: they
    // change how much of it reaches the eye.
    enum Motion {
        MotionFull,   // every step, at the speed the slider says
        MotionSlow,   // a twelfth of that speed, thus one shake lasts long enough to follow
        MotionSteady, // the same slow speed, and the picture shows the mean shape, not one moment
        MotionStages  // runs at full speed and stops at each stage, which the player then leaves
    };
    int motion = MotionFull;
    int stage = 0;        // the stage that the player has reached
    bool atStage = false; // true while the scene waits at a stage

    // The part of the set speed that the picture really uses.
    double motionScale() const { return motion == MotionSlow || motion == MotionSteady ? 1 / 12. : 1; }

    double shownRate() const { return rate * motionScale(); }

    // How much of the old mean a still picture keeps. 0 means no mean at all.
    float steadyKeep() const { return motion == MotionSteady ? .93f : 0.f; }

    // The stages of this scene, for MotionStages. A scene without stages gives none.
    virtual int stageCount() const { return 0; }

    virtual const char *stageName(int) const { return ""; }

    virtual bool stageDone(int) const { return false; } // has the scene reached this stage?

    // Stops the scene at the next stage. A scene with stages calls this at the end of its update.
    void holdAtStage();

    // Adds the control and its explanation to the menu. `why` is one short line that stands in the
    // menu itself, and `because` the longer reason that the help shows; the wiki holds the whole story.
    // Every scene that uses this offers the same four settings, thus a player who learns the control in
    // one scene knows it in all of them.
    void describeMotion(Properties &p, const char *why, const char *because,
                        const char *wiki = "maths-thermal");

    // ---- What it is
    virtual const char *name() const = 0;
    virtual const char *scale() const = 0; // its typical length as a text
    virtual const char *info() const = 0;
    virtual double metre() const = 0; // the length of its unit in metres

    virtual double second() const { return 1; } // the length of the unit of its clock in seconds

    virtual double reach() const { return cam.maxDist * .3; } // radius of the interesting part, in its unit

    // ---- The simulation
    virtual void choose(int) {} // starts the experiment with this number

    virtual void start() {}

    virtual void restart() { start(); }

    virtual void update(double dt) = 0; // dt = real time since the last picture, s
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

    // The time in seconds that the structures at the present zoom need for a clear change: one orbit, one
    // turn of a galaxy. A result of 0 means that the space has no such time, and the speed of its clock
    // then never follows the zoom. See engine/physics/pacing.h.
    virtual double viewPeriod() const { return 0; }

    // Sets `rate` from viewPeriod(), when the user asked the clock to follow the zoom. The program calls
    // it once for each picture, before update(). It does nothing in a space that gives no viewPeriod().
    void paceByZoom();

    virtual bool busy() const { return false; } // it still calculates the state for the selected time

    // True while something that belongs to the picture still grows in the background, for example the weather
    // of a planet. The space works as normal in this time, thus the program tells nothing to the user. Only a
    // test waits for it, because the picture of a test must be complete.
    virtual bool growing() const { return false; }

    // ---- The picture
    virtual void draw(const View &v) = 0;

    virtual float nearPlane() const { return float(cam.dist * .02); }

    virtual vec3 background() const { return {.006f, .008f, .014f}; }

    // ---- The mouse. All positions are in pixels of the picture.
    virtual void click(const View &, vec2) {}

    // True for a space that shows a flat page. It has no third dimension, thus a grid and a ruler have no
    // meaning.
    virtual bool flat() const { return false; }

    // The wheel of the mouse. A space that shows a page scrolls it and returns true. Then the camera does not
    // move. `zoomKey` = the user holds Ctrl.
    virtual bool wheel(const View &, vec2, double /*turns*/, bool /*zoomKey*/) { return false; }

    // The mouse as a tool of the space. If press() returns true for the left button, the camera does not
    // turn. The space then gets pull() for each picture until the user releases the button.
    virtual bool press(const View &, vec2) { return false; }

    virtual void pull(const View &, vec2) {}

    virtual void release(const View &, vec2) {}

    virtual void hover(const View &, vec2, bool /*inside*/) {} // false: the mouse is on a menu

    // The key Esc: the space stops its current tool. The result is false when no tool is in use.
    virtual bool cancel() { return false; }

    // ---- The description for editors, files, formulas and charts
    virtual void describe(Properties &) {}

    virtual void describe(Object &, Properties &) {} // of one object

    virtual std::vector<ObjectType> objectTypes() const { return {}; }

    virtual bool spot(uint32_t /*object*/, Spot &) const { return false; } // false: the object has no place

    virtual uint32_t pick(const View &, vec2) const { return 0; } // the object at this place of the picture

    // Something in the plan changed while the simulation runs. The result is true when the space did the
    // change without a new start.
    virtual bool changed(uint32_t /*object*/, const std::string & /*item*/) { return false; }

    // ---- Changes at certain times (Plan::changes)
    void settingsAt(double t);   // gives each setting the value that it has at the time t
    void changesUntil(double t); // does all changes up to the time t that did not happen yet
    double nextChange() const;   // time of the next change, or 1e300
    void run(const Change &c);   // does this change now
    Values usual;                // the settings of a new space, before the user changes them

private:
    size_t done = 0; // number of changes that happened already
};

using SpacePtr = std::unique_ptr<Space>;
} // namespace qc
