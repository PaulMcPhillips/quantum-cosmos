// Modern controls for the menus of the game and of the editor.
//
// Dear ImGui gives the basic controls (button, slider, text field). The functions here draw a few controls
// that it does not have, with the colours of theme.h: a switch that slides, a slider with a filled track, a
// row of buttons where one is on, a search field, small labels ("chips"), cards and messages that go away by
// themselves. They all draw with ImDrawList, the list of shapes of the current window.
#pragma once
#include "icons.h"
#include "menu.h"
#include "theme.h"
#include <string>
#include <vector>

namespace qc::ui {
// A switch that slides from left to right. The result is true when the user changed it.
bool toggle(const char *label, bool *value, const char *help = nullptr, const char *wiki = "");

// A slider with a filled track and the value inside it. `log` gives a logarithmic scale.
bool slider(const char *label, double *value, double least, double most, const char *format = "%.3g",
            bool log = false, const char *unit = "", const char *help = nullptr, const char *wiki = "");

bool sliderInt(const char *label, int *value, int least, int most, const char *help = nullptr,
               const char *wiki = "");

// A row of buttons. One of them is on. The result is true when the user changed the choice.
bool segmented(const char *id, int *value, const std::vector<std::string> &names);

// A choice with a drop-down list, for more than four names.
bool dropdown(const char *label, int *value, const std::vector<std::string> &names,
              const char *help = nullptr, const char *wiki = "");

// A square button with one symbol from icons.h. `on` gives it the colour of the accent.
bool iconButton(const char *icon, const char *help, bool on = false, ImU32 colour = 0);

// A text field with a magnifying glass. The result is true while the field is not empty.
bool search(const char *id, std::string &text, const char *hint = "Search", float width = -1);

// A small round label, for example the kind of an object.
void chip(const char *text, ImU32 colour);

// A line with a name on the left and a value on the right.
void field(const char *name, const char *value, ImU32 colour = col::text);

// A headline inside a panel, with a line below it.
void heading(const char *text, const char *icon = nullptr);

// A box with a background, for a group of controls.
void cardBegin(const char *id, float height = 0);
void cardEnd();

// A small picture of a line of numbers, about 40 x 14 pixels.
void sparkline(const char *id, const std::vector<float> &values, ImU32 colour, float width = -1,
               float height = 0);

// A message in the lower right corner that goes away after some seconds.
void toast(const std::string &text, int kind = 0); // 0 note, 1 good, 2 warning, 3 error
void drawToasts(float screenW, float screenH, double dt);

// The text of a key, for example "Ctrl+S", in a box.
void keyCap(const char *text);

// Help text after a name, as a small circle with "?" that shows the text when the mouse is on it. With
// the id of an article of the wiki, the popup also shows its summary, and a click opens the article.
void help(const char *text, const char *wiki = "");
} // namespace qc::ui
