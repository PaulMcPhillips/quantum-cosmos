// Draws the names that the spaces collected in Engine::labels.
#pragma once
#include "../world/engine.h"
#include "imgui.h"

namespace qc::ui {
// `corner` = place of the picture on the screen. `pixel` = pixels of the screen for one pixel of the picture.
void drawLabels(ImDrawList *list, const std::vector<Label> &labels, ImVec2 corner, float pixel);
} // namespace qc::ui
