// The panel that sets how much work a picture is worth.
//
// Every simulation here can be made finer, and every finer step costs time. This panel shows the
// frame rate, says what the program chose, and lets the user choose instead. It belongs to the
// engine, thus the game and the editor show the same one.
#pragma once
#include "engine/world/engine.h"

namespace qc::ui {

// Draws the controls for `q`. `fps` is the frame rate of the last frame. Returns true if the user
// changed something, which a caller may use to throw away a map or a cache.
bool qualityPanel(Quality &q, double fps);

// One line for a bar or a status line: "Quality 3 of 4, 58 fps". Never longer than 32 characters.
std::string qualityLine(const Quality &q, double fps);

} // namespace qc::ui
