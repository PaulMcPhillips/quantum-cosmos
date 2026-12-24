// A robot that uses the program like a person: it moves the mouse, presses buttons and turns the wheel. Thus
// a test can check all menus without a person. The steps come from a text or a file, for example:
//   click Forge; click Put it in orbit; wait 30; print; shot orbit.png
//
// click NAME       presses a button, a menu line or a check box. If necessary, it scrolls the menu first
// set NAME VALUE   types a value into a slider
// see NAME         an error if no visible button has this name
// at X Y           clicks a place in the picture
// press X Y, move X Y, release     hold the mouse button and move the mouse
// wheel V, key K, wait FRAMES      turn the wheel, press a key, let the time run. A key can be "Ctrl+Z"
// hold Shift, free Shift           hold a key down, let it go (Shift or Ctrl)
// ready            waits until the scene has no more work in the background
// print            writes the time and the values of the menu
// shot FILE        saves a picture
#pragma once
#include <deque>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace qc {
class Robot {
public:
    ~Robot();
    void load(const std::string &text); // the name of a file, or the steps

    bool active() const { return running; }

    // Does the next action. Call it one time for each frame, before ImGui::NewFrame().
    // The result is false after the last step.
    bool update(bool busy);
    std::string picture;                 // the main loop must save this frame in this file
    std::function<std::string()> status; // text for "print"
    int errors = 0, count = 0;

private:
    struct Step {
        std::string verb, text;
        double x = 0, y = 0;
    };

    bool act(Step &s, bool busy); // the result is true when the step is complete
    void fail(const Step &s, const char *why);
    std::deque<Step> steps;
    int phase = 0; // frames since the start of the present step
    bool running = false;
    std::vector<std::pair<std::string, std::string>> rows; // names and values in the menu
};
} // namespace qc
