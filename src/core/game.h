// The rules of the mini-game "Build a system". This file has no graphics code. Thus the tests can play the
// complete game without a window.
//   1. The objects that the player can launch
//   2. The systems that the player can start from
//   3. The timeline: it records the game, goes back in time and removes the last action
//   4. The forecast: the path of an object before its launch
//   5. The missions
//   6. Files: save a system and load it again
#pragma once
#include "recorder.h"
#include "sandbox.h"
#include <functional>

namespace qc {
// ---------------------------------------------------------------- 1. Objects
struct LaunchType {
    const char *name, *info;
    Kind kind;
    double usual, least, most; // the mass and its limits, in units
    double unit;               // kg
    const char *unitName;
    Layers mix;
    bool ring = false; // not one object, but many small bodies on orbits around the centre
};

const std::vector<LaunchType> &launchTypes();
// Makes an object of this type. `amount` is the mass in units of the type.
Thing makeLaunch(int type, double amount, const std::string &name);

// ---------------------------------------------------------------- 2. Start systems
struct Setup {
    enum Group { Build, Real, Watch, Hidden }; // `Hidden`: only for the missions, not in the menu

    Group group;
    const char *name, *info;
    double rate;       // speed of the clock: simulated seconds in one second
    double view;       // width of the picture in km
    const char *focus; // name of the object in the centre of the picture. "" = centre of mass
    void (*build)(Sandbox &);
    // An event that the program starts later, for example the explosion of a star
    double later = 0;
    const char *laterName = "";
    void (*event)(Sandbox &) = nullptr;
};

const std::vector<Setup> &setups();
int findSetup(const std::string &name); // number in the list, or -1
Sandbox startSystem(const Setup &s);    // the system at the time 0. Its centre of mass does not move.

// ---------------------------------------------------------------- 3. Timeline
// The simulation only goes forward. To go back, the timeline loads a saved state and calculates the steps
// again. The result is exactly the same, bit for bit, because each action of the player happens at the same
// time and in the same sequence as before.
class Timeline {
public:
    struct Action {
        double time; // s
        std::string name;
        std::function<void(Sandbox &)> run;
        bool planned = false; // part of the start system. "Undo" does not remove it
        bool launch = false;  // the missions count the launches
        // The program did this, not the player. "Undo" removes it together with the last action of the player
        bool automatic = false;
    };

    Sandbox sim;
    double now = 0; // time of the picture. sim.before.t <= now <= sim.s.t
    std::vector<Action> actions;
    size_t done = 0; // number of actions that already happened in the present state

    void begin(const Setup &s);
    void begin(Sandbox start);
    // Calculates until the time `until`, but not longer than `seconds` of real time. The result is false if
    // the time was not sufficient. Then call the function again in the next frame.
    bool run(double until, double seconds);
    bool seek(double t, double seconds); // the same, but it can also go back
    // Does something with the system at the time `now`. If there are later actions, they become invalid.
    void act(const std::string &name, std::function<void(Sandbox &)> run, bool launch = false);
    void automatic(const std::string &name, std::function<void(Sandbox &)> run); // the same for the program
    // Removes the last action of the player and goes to its time. The result is this time, or -1 if there is
    // no action. If the calculation needs more than `seconds` of real time, `now` is earlier than the result.
    // Then call seek() with the result in the next frames.
    double undo(double seconds = 1e300);
    int launches() const;
    bool canUndo() const;       // is there an action of the player?
    int laterActions() const;   // number of actions of the player after `now`
    Sandbox at(double t) const; // a copy of the system exactly at this time (before.t <= t <= s.t)
    // run() calls this function after each step. The scene uses it to record the trails of the objects.
    std::function<void(const Sandbox &)> onStep;
    // act(), automatic() and undo() call this function: everything after the time t will be different now.
    std::function<void(double t)> onChange;

private:
    struct Frame {
        Sandbox::State state;
        Sandbox::Options opt;
        size_t done;
    };

    void insert(Action a);
    void stopAt(double t);
    void save();
    Recorder<Frame> frames;
    // The time to go back depends on the number of steps, not on the simulated time: one collision can need
    // more steps than 1000 years without an event. Thus the timeline saves a state after each `every` steps.
    int every = 4, steps = 0;
};

// ---------------------------------------------------------------- 4. Forecast
struct Forecast {
    uint32_t host = 0;        // the object in the centre of the path. 0 = the path is relative to space
    std::vector<dvec3> path;  // places relative to the host (or to its group) in km
    std::vector<double> time; // and the times after the launch in s
    bool orbits = false, leaves = false;          // it stays with the host / it leaves the system for ever
    double nearest = 0, farthest = 0, period = 0; // of the first orbit: km, km, s
    uint32_t hits = 0;                            // the object that it will hit. 0 = none
    bool breaks = false;                          // the tides of `hits` break it
    double hitTime = 0;                           // s after the launch
    // The nearest approach to a different object: which object, when, how near, and its place at this time
    uint32_t passes = 0;
    double passTime = 0, passDistance = 0;
    dvec3 passAt{0};
};

// Calculates a forecast in small parts. A long path needs too much time for one frame of the picture. Thus
// the path grows from frame to frame while the player does not move the mouse.
class Forecaster {
public:
    Forecast f;
    void begin(const Sandbox &now, const Thing &t); // t: the new object. It is not in the system yet
    bool grow(double seconds);                      // true: the path is complete

private:
    void sample(double x);
    Sandbox c;                    // a small copy of the system without debris
    uint32_t id = 0;              // the new object in this copy
    std::vector<uint32_t> centre; // the host and the heavy objects near to it
    double start = 0, limit = 0, far = 0, score = 0;
    bool complete = true;
};

Forecast forecast(const Sandbox &now, const Thing &t, double seconds); // the same in one call
// The habitable zone around a star or around a group of stars. false = there is no light.
bool zoneAround(const Sandbox &w, const Home &h, double &inner, double &outer);

// ---------------------------------------------------------------- 5. Missions
struct Mission {
    const char *name, *task, *hint, *setup;
    int par; // number of launches for three stars
    // Returns true when the mission is complete. `text` tells how far the player is.
    bool (*check)(const Sandbox &w, std::string &text);
};

const std::vector<Mission> &missions();
int starsFor(const Mission &m, int launches); // 1 to 3

// ---------------------------------------------------------------- 6. Files
inline constexpr int mostThings = 200; // the player cannot launch more objects than this

struct FileView {      // what the player saw when the file was saved
    double clock = 0;  // simulated seconds in one second. 0 = not known
    double width = 0;  // width of the picture, km
    std::string focus; // name of the object in the centre. "" = centre of mass
};

bool saveSystem(const Sandbox &w, const std::string &file, const FileView &v = {});
// false: the file is not correct, and w and v did not change
bool loadSystem(const std::string &file, Sandbox &w, FileView *v = nullptr);
} // namespace qc
