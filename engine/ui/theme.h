// The look of all programs of the engine: colours, fonts and the shapes of the controls.
#pragma once
#include "imgui.h"
#include <cstdint>

namespace qc::ui {
// The colours of the theme. All controls take their colours from this table.
namespace col {
inline constexpr ImU32 back = IM_COL32(10, 12, 18, 255);   // behind all panels
inline constexpr ImU32 panel = IM_COL32(19, 22, 31, 255);  // a panel
inline constexpr ImU32 raised = IM_COL32(29, 34, 47, 255); // a control on a panel
inline constexpr ImU32 hover = IM_COL32(40, 47, 65, 255);  // the mouse is on it
inline constexpr ImU32 line = IM_COL32(255, 255, 255, 20); // thin lines between areas
inline constexpr ImU32 text = IM_COL32(230, 235, 245, 255);
inline constexpr ImU32 soft = IM_COL32(150, 162, 184, 255);  // less important text
inline constexpr ImU32 faint = IM_COL32(98, 110, 132, 255);  // hints
inline constexpr ImU32 accent = IM_COL32(76, 141, 255, 255); // the selected thing, the main button
inline constexpr ImU32 accentSoft = IM_COL32(76, 141, 255, 60);
inline constexpr ImU32 violet = IM_COL32(155, 126, 255, 255); // formulas and links between spaces
inline constexpr ImU32 good = IM_COL32(74, 208, 140, 255);
inline constexpr ImU32 warn = IM_COL32(255, 184, 76, 255);
inline constexpr ImU32 bad = IM_COL32(255, 107, 107, 255);
} // namespace col

// A colour with a different opacity
inline ImU32 fade(ImU32 c, float opacity) { return (c & 0x00ffffff) | ImU32(float(c >> 24) * opacity) << 24; }

// The colour between a and b
ImU32 mix(ImU32 a, ImU32 b, float t);

struct Fonts {
    ImFont *text = nullptr, *strong = nullptr; // normal and half bold
    ImFont *code = nullptr;                    // all characters have the same width: formulas and numbers
    bool icons = false;                        // the symbols from icons.h are available
};

extern Fonts fonts;

// Loads the fonts and sets all colours and sizes. `scale` = Window::scale.
void applyTheme(float scale);
} // namespace qc::ui
