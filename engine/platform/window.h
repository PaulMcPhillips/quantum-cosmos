// The window of a program: OpenGL, mouse and keyboard, and the controls of Dear ImGui. The game and the
// editor use the same class. The main loop of a program looks like this:
//   Window win;
//   if (!win.open({.title = "My program"})) return 1;
//   while (!win.closing()) {
//       if (!win.beginFrame()) continue; // the window is minimised
//       ... draw the picture into win.target, then the menus ...
//       win.endFrame();
//   }
#pragma once
#include "../render/gl.h"
#include <string>
#include <vector>

struct GLFWwindow;

namespace qc {
class Window {
public:
    struct Options {
        const char *title = "Program";
        int w = 1600, h = 900;
        // No window on the screen: the program draws into a texture. Tests and saved pictures use this.
        bool hidden = false;
        double scale = 0; // size of the menus. 0 = as the display scale of Windows
    };

    bool open(const Options &o); // false: it did not work, and the function printed the reason
    ~Window();
    bool closing() const;        // the user closes the window
    void close(bool yes = true); // asks the main loop to stop, or continues after closing() was true

    // Reads the mouse and the keyboard. false: the window has no area now. Then skip this frame.
    bool beginFrame();
    // Tells Dear ImGui that a new frame starts. A robot can move the mouse before this call.
    void beginMenus();
    // Draws the menus above the picture and shows the result.
    void endFrame();

    int w = 0, h = 0;              // size of the picture in pixels
    float scale = 1;               // size of the menus
    // Seconds since the last frame. `dt` is .1 at most, thus a pause does not make a simulation jump. `took`
    // is the true time. `fps` is the frame rate, smoothed.
    double dt = 1 / 60., took = 1 / 60., fps = 60;
    GLuint target = 0;             // the frame buffer for the finished picture
    int errors = 0;                // errors that OpenGL reported
    bool hidden = false;

    bool isFull() const;
    void fullScreen(); // changes to the full screen, or back
    void title(const std::string &text);
    // Shows two lines of text in an empty window while the program loads something.
    void message(const std::string &title, const char *text);
    bool save(const std::string &file) const; // saves the last finished picture as a PNG file (only hidden)
    double brightness(int x, int y, int w,
                      int h) const;   // mean brightness of a part of it, 0 to 1 (only hidden)
    std::vector<std::string> dropped; // files that the user pulled from the Explorer onto the window

private:
    GLFWwindow *win = nullptr;
    GLuint texture = 0;
    double last = 0;
    bool menus = false;
    int x = 100, y = 100, oldW = 1280, oldH = 720; // place of the window before the full screen
};

// Shows a text in a message box, for errors before the window exists.
void messageBox(const char *title, const char *text);
} // namespace qc
