// The guided tour: a film from the quark to the galaxy.
//
// The tour opens one scene after the other, moves the camera slowly, and writes a caption. A ruler at the
// lower edge shows the size of the picture, from 10^-15 metres to 10^22 metres. The player presses one
// button and watches. Esc stops the tour.
#pragma once
#include "scene.h"

namespace qc {
class Tour {
public:
    // One stop of the tour. `near_` and `far_` are factors of the camera distance that the scene itself
    // chooses, thus the same numbers work at every scale.
    struct Stop {
        int scene;          // which scene opens
        int preset;         // the experiment, or -1 for the usual one
        double seconds;     // how long the stop lasts
        double near_, far_; // camera distance at the start and at the end of the stop
        double turn;        // how far the camera turns in this stop, radians
        double speed;       // factor for the clock of the scene, or 0 to keep it
        const char *focus;  // object in the middle, for the scene Universe
        const char *title;
        const char *text;
    };

    static const std::vector<Stop> &stops();

    bool running() const { return on; }

    int at() const { return step; }

    // `uiNow` says whether the menus are visible. The tour hides them, and menus() gives the answer
    // back when the tour ends.
    void start(App &app, bool uiNow, int from = 0);
    void finish(App &app); // ends the tour and gives the menus back

    bool menus() const { return hadUi; }

    void pause() { held = !held; }

    void skip(App &app, int by);
    // Call this one time in each frame while the tour runs. `scene` is the scene that is open now.
    void update(App &app, int scene, Space &s, double dt);
    // Draws the caption, the ruler and the list of the stops. It uses the foreground of Dear ImGui, thus it
    // needs no window.
    void draw(const Space &s, float w, float h, float scale);

private:
    void enter(App &app, Space &s);

    bool on = false;
    bool ready = false; // the scene of this stop is open, and the camera is set
    bool held = false;  // the player pressed the space bar
    bool hadUi = true;  // the menus were visible before the tour
    int step = 0;       // the number of the stop
    double t = 0;       // seconds in this stop
    double base = 0;    // the camera distance of the scene at the start of the stop
    double pointer = 0; // the size that the ruler shows now, metres
    double fade = 0;    // 0 to 1: the caption appears and disappears
};
} // namespace qc
