// A robot that uses the program like a person: it moves the mouse, presses buttons and turns the wheel. Thus
// a test can check all menus without a person. The steps come from a text or a file, for example:
//   click Forge; click Put it in orbit; wait 30; print; shot orbit.png
//
// click NAME       presses a button, a menu line or a check box. If necessary, it scrolls the menu first
// set NAME VALUE   types a value into a slider
// type NAME = TEXT      replaces the text in a text box and presses Enter
// see NAME         an error if no visible button has this name
// unseen NAME      an error if a visible button has this name
// until NAME       waits until a button with this name is visible, for example "Next mission"
// expect ROW: TEXT          an error if the menu line "ROW" does not contain this text. The row "status" is
//                           the name of the scene, the time and the speed of the clock
// above ROW: 5, below ROW: 5       an error if the number in this menu line is not larger, or not smaller
// at X Y           clicks a place in the picture
// press X Y, move X Y, release     hold the mouse button and move the mouse
// wheel V, key K, wait FRAMES      turn the wheel, press a key, let the time run. A key can be "Ctrl+Z"
// hold Shift, free Shift           hold a key down, let it go (Shift or Ctrl)
// ready            waits until the scene has calculated its state and all maps are loaded
// settle           waits as ready does, and also until the weather of the planet and the snow are on the
//                  screen
// light X Y W H: 0.2, dark X Y W H: 0.2      an error if the mean brightness (0 to 1) of this part of the
//                  picture is too low, or too high. This finds objects that the program does not draw
// print            writes the time and the values of the menu
// names            writes the names of all buttons, also of those that need scrolling
// shot FILE        saves a picture
//
// The robot also reports two problems without a step for them: a value "nan" or "inf" in the menu, and two
// items with the same name.
#pragma once
#include <deque>
#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace qc {
class Robot {
public:
    ~Robot();
    void load(const std::string &text); // the name of a file, or the steps

    bool active() const { return running; }

    // Does the next action. Call it one time for each frame, before ImGui::NewFrame(). The result is false
    // after the last step. `busy` = the scene still calculates or loads. `growing` = the weather or the snow
    // is not on the screen yet.
    bool update(bool busy, bool growing = false);
    std::string picture;                 // the main loop must save this frame in this file
    std::function<std::string()> status; // text for "print"
    std::function<double(int x, int y, int w, int h)> brightness; // mean brightness of a part of the picture
    int errors = 0, count = 0;

private:
    struct Step {
        std::string verb, text;
        std::string typed; // the characters for "set" and "type"
        double x = 0, y = 0;
    };

    bool act(Step &s, bool busy, bool growing); // the result is true when the step is complete
    void fail(const Step &s, const char *why);
    std::deque<Step> steps;
    int phase = 0; // frames since the start of the present step
    bool running = false;
    std::vector<std::pair<std::string, std::string>> rows; // names and values in the menu
    std::set<std::string> bad; // problems of the menu that the robot has already reported
};
} // namespace qc
