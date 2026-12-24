// Simple controls for menus: headlines, sliders with their name above them, and lines with a name and a
// value.
#pragma once
#include "wiki.h"
#include "imgui.h"
#include <cstdarg>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace qc {
namespace ui {
// All fixed sizes in the menus are for a display scale of 100 %. Multiply them by this number: at 150 %, the
// letters are 1.5 times as large, and also the buttons need 1.5 times as much space.
inline float unit() { return ImGui::GetFontSize() / 16.5f; }

// The font for headlines. The theme sets it.
inline ImFont *bold = nullptr;

// A headline with a line below it. With the id of an article of the wiki it also draws a "(?)": the popup
// shows the summary, and one click opens the article.
inline void title(const char *t, const char *wiki = "") {
    ImGui::Dummy({0, 4});
    if (bold) ImGui::PushFont(bold, 0);
    ImGui::TextUnformatted(t);
    if (bold) ImGui::PopFont();
    if (*wiki) wikiMark("", wiki);
    ImGui::Separator();
}

// Draws the name of a slider, and returns the text that Dear ImGui needs to identify the slider.
inline std::string sliderName(const char *n, const char *wiki = "") {
    ImGui::TextDisabled("%s", n);
    if (*wiki) wikiMark("", wiki);
    ImGui::SetNextItemWidth(-1);
    return std::string("##") + n;
}

// A slider with its name above it. `log` gives a logarithmic scale. Ctrl + click lets the user type a value.
// "AlwaysClamp" keeps a typed value inside of the limits.
inline bool slide(const char *n, double *v, double lo, double hi, const char *f = "%.3g", bool log = false,
                  const char *wiki = "") {
    return ImGui::SliderScalar(sliderName(n, wiki).c_str(), ImGuiDataType_Double, v, &lo, &hi, f,
                               ImGuiSliderFlags_AlwaysClamp | (log ? ImGuiSliderFlags_Logarithmic : 0));
}

// The same slider for whole numbers.
inline bool slideI(const char *n, int *v, int lo, int hi, const char *wiki = "") {
    return ImGui::SliderInt(sliderName(n, wiki).c_str(), v, lo, hi, "%d", ImGuiSliderFlags_AlwaysClamp);
}

// For tests: if this pointer is not null, each row also adds its name and its value here. See app/robot.h.
inline std::vector<std::pair<std::string, std::string>> *record = nullptr;

// Gives the robot a value that is not in a normal line of the menu.
inline void remember(const char *name, const std::string &value) {
    if (record) record->push_back({name, value});
}

// One line with a name and a value.
inline void row(const char *k, const char *f, ...) {
    ImGui::TextDisabled("%s", k);
    ImGui::SameLine(140 * unit());
    va_list a;
    va_start(a, f);
    if (record) {
        char b[256];
        va_list c; // the list can be read only one time, thus this needs a copy
        va_copy(c, a);
        vsnprintf(b, sizeof b, f, c);
        va_end(c);
        record->push_back({k, b});
    }
    ImGui::TextV(f, a);
    va_end(a);
}

// Explanatory text.
inline void note(const char *t) {
    ImGui::PushStyleColor(ImGuiCol_Text, {.62f, .69f, .8f, 1});
    ImGui::TextWrapped("%s", t);
    ImGui::PopStyleColor();
}
} // namespace ui
} // namespace qc
