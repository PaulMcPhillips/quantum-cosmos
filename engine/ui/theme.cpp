#include "theme.h"
#include "menu.h"
#include <algorithm>
#include <filesystem>
#include <initializer_list>

namespace qc::ui {
Fonts fonts;

ImU32 mix(ImU32 a, ImU32 b, float t) {
    ImU32 r = 0;
    for (int s = 0; s < 32; s += 8) {
        const float x = float(a >> s & 255), y = float(b >> s & 255);
        r |= ImU32(std::clamp(x + (y - x) * t, 0.f, 255.f)) << s;
    }
    return r;
}

// The first of these files that exists in the font folder of Windows, or "".
static std::string fontFile(std::initializer_list<const char *> names) {
    for (const char *n : names) {
        std::string f = std::string("C:/Windows/Fonts/") + n;
        if (std::filesystem::exists(f)) return f;
    }
    return "";
}

// Adds the characters of a different font to the last font. Dear ImGui looks for each character in the first
// font first. Thus only the missing characters come from the other font.
static void merge(const std::string &file, float size, float down) {
    if (file.empty()) return;
    ImFontConfig c;
    c.MergeMode = true;
    c.GlyphOffset = {0, down};
    ImGui::GetIO().Fonts->AddFontFromFileTTF(file.c_str(), size, &c);
}

void applyTheme(float scale) {
    ImGuiIO &io = ImGui::GetIO();
    const std::string text = fontFile({"segoeui.ttf", "arial.ttf"}),
                      strong = fontFile({"seguisb.ttf", "arialbd.ttf"}),
                      code = fontFile({"CascadiaMono.ttf", "consola.ttf"}),
                      symbols = fontFile({"seguisym.ttf"}),
                      icons = fontFile({"SegoeIcons.ttf", "segmdl2.ttf"});
    fonts.icons = !icons.empty();
    auto load = [&](const std::string &file, float size) -> ImFont * {
        if (file.empty()) return nullptr;
        ImFont *f = io.Fonts->AddFontFromFileTTF(file.c_str(), size * scale);
        // The icons are first: some of their numbers also exist in the symbol font with a different picture.
        merge(icons, (size - 1.5f) * scale, 3.2f * scale);
        merge(symbols, (size - .5f) * scale, 0);
        return f;
    };
    fonts.text = load(text, 16.5f);
    if (!fonts.text) fonts.text = io.Fonts->AddFontDefault();
    fonts.strong = load(strong, 16.5f);
    fonts.code = load(code, 14.5f);
    if (!fonts.strong) fonts.strong = fonts.text;
    if (!fonts.code) fonts.code = fonts.text;
    bold = fonts.strong; // for ui::title()

    auto &s = ImGui::GetStyle();
    s = ImGuiStyle();
    s.WindowRounding = 10;
    s.ChildRounding = 8;
    s.FrameRounding = 6;
    s.GrabRounding = 6;
    s.PopupRounding = 8;
    s.ScrollbarRounding = 8;
    s.TabRounding = 6;
    s.WindowBorderSize = 1;
    s.PopupBorderSize = 1;
    s.FramePadding = {9, 5};
    s.ItemSpacing = {8, 6};
    s.ItemInnerSpacing = {7, 5};
    s.WindowPadding = {14, 12};
    s.ScrollbarSize = 11;
    s.GrabMinSize = 12;
    s.TabBarOverlineSize = 0;
    s.DockingSeparatorSize = 3;
    s.WindowMenuButtonPosition = ImGuiDir_None;
    s.SeparatorTextBorderSize = 1;
    s.HoverStationaryDelay = .12f;
    s.DisabledAlpha = .42f;
    auto set = [&](ImGuiCol i, ImU32 c) { s.Colors[i] = ImGui::ColorConvertU32ToFloat4(c); };
    set(ImGuiCol_Text, col::text);
    set(ImGuiCol_TextDisabled, col::soft);
    set(ImGuiCol_WindowBg, col::panel);
    set(ImGuiCol_ChildBg, 0);
    set(ImGuiCol_PopupBg, IM_COL32(24, 28, 39, 250));
    set(ImGuiCol_Border, col::line);
    set(ImGuiCol_FrameBg, col::raised);
    set(ImGuiCol_FrameBgHovered, col::hover);
    set(ImGuiCol_FrameBgActive, IM_COL32(46, 56, 80, 255));
    set(ImGuiCol_TitleBg, col::back);
    set(ImGuiCol_TitleBgActive, col::back);
    set(ImGuiCol_TitleBgCollapsed, col::back);
    set(ImGuiCol_MenuBarBg, col::back);
    set(ImGuiCol_ScrollbarBg, 0);
    set(ImGuiCol_ScrollbarGrab, IM_COL32(255, 255, 255, 34));
    set(ImGuiCol_ScrollbarGrabHovered, IM_COL32(255, 255, 255, 60));
    set(ImGuiCol_ScrollbarGrabActive, IM_COL32(255, 255, 255, 90));
    set(ImGuiCol_CheckMark, col::accent);
    set(ImGuiCol_SliderGrab, col::accent);
    set(ImGuiCol_SliderGrabActive, IM_COL32(130, 178, 255, 255));
    set(ImGuiCol_Button, col::raised);
    set(ImGuiCol_ButtonHovered, col::hover);
    set(ImGuiCol_ButtonActive, IM_COL32(58, 104, 190, 255));
    set(ImGuiCol_Header, IM_COL32(76, 141, 255, 62));
    set(ImGuiCol_HeaderHovered, IM_COL32(76, 141, 255, 44));
    set(ImGuiCol_HeaderActive, IM_COL32(76, 141, 255, 90));
    set(ImGuiCol_Separator, col::line);
    set(ImGuiCol_SeparatorHovered, IM_COL32(76, 141, 255, 150));
    set(ImGuiCol_SeparatorActive, col::accent);
    set(ImGuiCol_ResizeGrip, 0);
    set(ImGuiCol_ResizeGripHovered, IM_COL32(76, 141, 255, 110));
    set(ImGuiCol_ResizeGripActive, col::accent);
    set(ImGuiCol_Tab, 0);
    set(ImGuiCol_TabHovered, col::hover);
    set(ImGuiCol_TabSelected, col::panel);
    set(ImGuiCol_TabSelectedOverline, col::accent);
    set(ImGuiCol_TabDimmed, 0);
    set(ImGuiCol_TabDimmedSelected, col::panel);
    set(ImGuiCol_TabDimmedSelectedOverline, 0);
    set(ImGuiCol_DockingPreview, IM_COL32(76, 141, 255, 110));
    set(ImGuiCol_DockingEmptyBg, col::back);
    set(ImGuiCol_PlotLines, col::accent);
    set(ImGuiCol_PlotLinesHovered, col::text);
    set(ImGuiCol_PlotHistogram, col::accent);
    set(ImGuiCol_TableHeaderBg, IM_COL32(26, 31, 43, 255));
    set(ImGuiCol_TableBorderStrong, col::line);
    set(ImGuiCol_TableBorderLight, IM_COL32(255, 255, 255, 12));
    set(ImGuiCol_TableRowBgAlt, IM_COL32(255, 255, 255, 7));
    set(ImGuiCol_TextSelectedBg, IM_COL32(76, 141, 255, 100));
    set(ImGuiCol_DragDropTarget, col::accent);
    set(ImGuiCol_NavCursor, col::accent);
    set(ImGuiCol_ModalWindowDimBg, IM_COL32(4, 6, 10, 160));
    s.ScaleAllSizes(scale);
}
} // namespace qc::ui
