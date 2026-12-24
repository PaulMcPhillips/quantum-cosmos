// The editor "Cosmos Editor": it builds and runs simulations with all elements of the engine.
//
// The engine has the physics, the pictures and the plan of a world (see engine/world/world.h). The editor
// adds the panels: the list of spaces and objects, the 3D view with handles, the inspector, the library, the
// time line, the charts and the console. It writes no physics of its own.
#pragma once
#include "engine/platform/window.h"
#include "engine/ui/inspector.h"
#include "engine/ui/widgets.h"
#include "engine/world/world.h"
#include <deque>

namespace qc {
// One line of the console.
struct Note {
    double time; // real time since the start
    int kind;    // 0 note, 1 good, 2 warning, 3 error
    std::string text;
};

// A measurement over time, for the charts.
struct Series {
    std::string id, name, unit;
    std::vector<float> time, value;
    bool shown = false;
    ImU32 colour = 0;
};

struct Editor {
    Engine &engine;
    Window &win;
    World world;

    explicit Editor(Engine &e, Window &w) : engine(e), win(w), world(e) {}

    // ---- what the user has selected
    uint32_t object = 0;  // the selected object in the active space, or 0
    bool playing = false; // the simulation runs
    bool loop = false;    // it starts again at the end
    double speed = 1;     // factor for the speed of the clock
    bool step = false;    // calculate one step and stop again
    bool showHandles = true, showGrid = true, showNames = true;

    // ---- the panels
    std::string search, objectSearch;
    std::vector<Note> notes;
    std::vector<Series> series;
    std::string status = "Ready";
    bool paletteOpen = false, helpOpen = false, aboutOpen = false;
    char paletteText[96] = "";
    std::string lastFile;

    // ---- the picture of the viewport
    GLuint viewTex = 0, viewFbo = 0;
    int viewW = 0, viewH = 0;
    bool viewHovered = false;
    vec2 viewMouse{0}; // the mouse in the picture, in pixels
    ImVec2 viewPos{0, 0}, viewSize{0, 0};
    int dragAxis = -1; // the handle that the user pulls: 0 x, 1 y, 2 z, 3 speed
    dvec3 dragStart{0};
    double dragValue = 0;

    Space *space() { return world.now(); }

    void say(const std::string &text, int kind = 0);

    // ---- actions
    void newWorld(const std::string &type);
    void exampleWorld(); // a star and a planet in a new world of gravity
    void openFile(const std::string &path);
    void saveFile(bool askName);
    void addSpace(const std::string &type);
    void addObject(const ObjectType &t);
    void deleteSelected();
    void duplicateObject();
    void restart();
    void focusOnSelection();
    void record(const std::string &item, const Value &v, uint32_t object); // a change at the present time

    // ---- the panels (editor_panels.cpp)
    void hierarchyPanel();
    void inspectorPanel();
    void libraryPanel();
    void timelinePanel();
    void chartPanel();
    void consolePanel();
    void wikiPanel();
    void palette();
    void help();

    // ---- the 3D view (editor_view.cpp)
    void viewport();
    void drawHandles(const View &v);
    void collect(double dt); // writes the measurements for the charts
};

// The place for the files of the user, for example .../Documents/Quantum Cosmos.
std::string worldFolder();
// A simple dialog for a file name. It returns "" while the user did not choose a name.
std::string askFile(const char *id, bool save, bool &open);
} // namespace qc
