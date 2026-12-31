#include "wiki.h"
#include "../core/wikitext.h"
#include "menu.h"
#include "theme.h"
#include "widgets.h"
#include "imgui.h"
#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <vector>

namespace qc::ui {

using qc::wiki::Article;
using qc::wiki::Span;

namespace {

// ---- the state of the reader -----------------------------------------------------------------------

bool open = false;              // the window of the game is open
std::string current;            // the article on the screen
std::string query;              // the text in the search field
std::vector<std::string> back;  // the articles before this one
std::vector<std::string> ahead; // the articles after a step back
bool scrollUp = false;          // the next frame starts the page at the top

// Removes the spaces at both ends of a text.
std::string trim(const std::string &s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    const size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

ImFont *fontOf(int style) {
    ImFont *f = style == 1 ? fonts.strong : style == 2 ? fonts.code : fonts.text;
    return f ? f : fonts.text;
}

// Draws a line of text with styles and links. It breaks the line at the width `wrap` by itself, because
// Dear ImGui cannot wrap a line that holds more than one font.
void rich(const std::vector<Span> &spans, float wrap, float indent, ImU32 colour) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float lineH = ImGui::GetTextLineHeight() * 1.32f;
    const bool active = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    float x = indent, y = 0;
    for (const Span &s : spans) {
        ImFont *f = fontOf(s.style);
        if (f) ImGui::PushFont(f, 0);
        // Each word goes on the line, or on the next line when the line is full.
        for (size_t i = 0; i < s.text.size();) {
            size_t space = s.text.find(' ', i);
            const size_t end = space == std::string::npos ? s.text.size() : space + 1;
            const char *a = s.text.c_str() + i, *b = s.text.c_str() + end;
            const float w = ImGui::CalcTextSize(a, b).x;
            if (x > indent && x + w > wrap) {
                x = indent;
                y += lineH;
            }
            const ImVec2 at{start.x + x, start.y + y};
            ImU32 c = s.link.empty() ? colour : col::accent;
            if (!s.link.empty()) {
                const ImVec2 to{at.x + w, at.y + lineH};
                if (active && ImGui::IsMouseHoveringRect(at, to)) {
                    c = col::text;
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) wikiShow(s.link);
                }
                dl->AddLine({at.x, at.y + lineH * .82f}, {at.x + w - 3, at.y + lineH * .82f}, fade(c, .5f),
                            1);
            }
            dl->AddText(at, c, a, b);
            x += w;
            i = end;
        }
        if (f) ImGui::PopFont();
    }
    ImGui::Dummy({wrap, y + lineH});
}

void rich(const std::string &line, float wrap, float indent = 0, ImU32 colour = col::text) {
    rich(qc::wiki::spansOf(line), wrap, indent, colour);
}

// ---- the body of an article ------------------------------------------------------------------------

// Draws a box with a formula or with code. All characters have the same width.
void block(const std::vector<std::string> &lines, float wrap) {
    const float u = unit();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    ImGui::PushFont(fonts.code ? fonts.code : fonts.text, 0);
    const float lineH = ImGui::GetTextLineHeight() * 1.3f;
    const float height = lineH * float(lines.size()) + 10 * u;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(start, {start.x + wrap, start.y + height}, col::raised, 6 * u);
    dl->AddRect(start, {start.x + wrap, start.y + height}, col::line, 6 * u);
    for (size_t i = 0; i < lines.size(); ++i)
        dl->AddText({start.x + 10 * u, start.y + 5 * u + lineH * float(i)}, col::violet, lines[i].c_str());
    ImGui::PopFont();
    ImGui::Dummy({wrap, height + 4 * u});
}

// Draws a box for an important sentence.
void callout(const std::string &text, float wrap) {
    const float u = unit();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    ImGui::Dummy({0, 4 * u});
    ImGui::Indent(12 * u);
    const ImVec2 inner = ImGui::GetCursorScreenPos();
    rich(text, wrap - 22 * u, 0, col::soft);
    ImGui::Unindent(12 * u);
    const float height = ImGui::GetCursorScreenPos().y - inner.y;
    ImGui::GetWindowDrawList()->AddRectFilled(
        {start.x, inner.y - 3 * u}, {start.x + 3 * u, inner.y + height - 4 * u}, col::accent, 2 * u);
    ImGui::Dummy({0, 2 * u});
}

// Draws a table from the lines "| a | b |".
void table(const std::vector<std::string> &rows, float wrap) {
    std::vector<std::vector<std::string>> cells;
    for (const std::string &r : rows) {
        std::vector<std::string> one;
        // A cell may hold a bar of its own, written as "\\|". It becomes a mark that no text has, and the
        // mark becomes a bar again after the cutting.
        std::string hidden = r;
        for (size_t i = hidden.find("\\|"); i != std::string::npos; i = hidden.find("\\|", i + 1))
            hidden.replace(i, 2, 1, '\x01');
        std::stringstream in(hidden);
        std::string c;
        while (std::getline(in, c, '|')) {
            c = trim(c);
            for (char &ch : c)
                if (ch == '\x01') ch = '|';
            one.push_back(c);
        }
        if (!one.empty() && one.front().empty()) one.erase(one.begin());
        if (!one.empty() && one.back().empty()) one.pop_back();
        // A line of the form |---|---| only divides the head from the body.
        if (!one.empty() && one[0].find_first_not_of("-: ") == std::string::npos) continue;
        if (!one.empty()) cells.push_back(one);
    }
    if (cells.empty()) return;
    const int columns = int(cells[0].size());
    if (ImGui::BeginTable("wikitable", columns, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders, {wrap, 0})) {
        for (size_t r = 0; r < cells.size(); ++r) {
            ImGui::TableNextRow();
            for (int c = 0; c < columns; ++c) {
                ImGui::TableSetColumnIndex(c);
                const std::string text = c < int(cells[r].size()) ? cells[r][c] : "";
                const float w = ImGui::GetContentRegionAvail().x;
                rich(text, std::max(w, 40.f), 0, r == 0 ? col::soft : col::text);
            }
        }
        ImGui::EndTable();
    }
    ImGui::Dummy({0, 4 * unit()});
}

// Draws the complete body of an article.
//
// A paragraph may stand on several lines in the file. The lines of one paragraph belong together, thus the
// function collects them and draws them as one block of text. An empty line, a headline, a list, a table or
// a formula ends the paragraph.
void body(const Article &a, float wrap) {
    const float u = unit();
    std::stringstream in(a.body);
    std::string line;
    std::vector<std::string> hold; // the lines of a table or of a formula
    int mode = 0;                  // 0 normal, 1 inside a formula, 2 inside a table
    std::string text;              // the paragraph or the list item that is not drawn yet
    int kind = 0;                  // 0 a paragraph, 1 a point of a list, 2 a numbered point, 3 a box
    std::string number;            // "1." for a numbered point
    // Draws the text that was collected, with its bullet or its number.
    auto para = [&] {
        if (text.empty()) return;
        if (kind == 0)
            rich(text, wrap);
        else if (kind == 3)
            callout(text, wrap);
        else if (kind == 1) {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddCircleFilled(
                {at.x + 5 * u, at.y + ImGui::GetTextLineHeight() * .6f}, 2.5f * u, col::faint);
            rich(text, wrap - 16 * u, 16 * u);
        } else {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::PushFont(fonts.strong ? fonts.strong : fonts.text, 0);
            ImGui::GetWindowDrawList()->AddText({at.x, at.y}, col::faint, number.c_str());
            ImGui::PopFont();
            rich(text, wrap - 20 * u, 20 * u);
        }
        text.clear();
        kind = 0;
    };
    // Draws a table or a formula that was collected.
    auto flush = [&] {
        para();
        if (mode == 1) block(hold, wrap);
        if (mode == 2) table(hold, wrap);
        hold.clear();
        mode = 0;
    };
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string t = trim(line);
        // A line that begins with a space belongs to the paragraph or to the point above it.
        const bool goesOn = !line.empty() && (line[0] == ' ' || line[0] == '\t') && !text.empty();
        if (t.rfind("```", 0) == 0) { // the start or the end of a formula
            const bool inside = mode == 1;
            flush();
            mode = inside ? 0 : 1;
            continue;
        }
        if (mode == 1) {
            hold.push_back(line);
            continue;
        }
        if (!t.empty() && t[0] == '|') { // a line of a table
            if (mode != 2) flush();
            mode = 2;
            hold.push_back(t);
            continue;
        }
        if (mode == 2) flush();
        if (t.empty()) { // an empty line ends the paragraph
            para();
            ImGui::Dummy({0, 5 * u});
            continue;
        }
        if (goesOn) { // the next line of the same paragraph or point
            text += " " + t;
            continue;
        }
        if (t.rfind("### ", 0) == 0) {
            para();
            ImGui::Dummy({0, 4 * u});
            ImGui::PushFont(fonts.strong ? fonts.strong : fonts.text, 0);
            ImGui::TextUnformatted(t.c_str() + 4);
            ImGui::PopFont();
            continue;
        }
        if (t.rfind("## ", 0) == 0) {
            para();
            ImGui::Dummy({0, 8 * u});
            ImGui::PushFont(fonts.strong ? fonts.strong : fonts.text, 19 * u);
            ImGui::TextUnformatted(t.c_str() + 3);
            ImGui::PopFont();
            ImGui::Separator();
            ImGui::Dummy({0, 2 * u});
            continue;
        }
        // An important sentence, in a box. It may go on in the next lines of the file, with or without the
        // sign at their start.
        if (t.rfind("> ", 0) == 0) {
            if (kind == 3 && !text.empty()) {
                text += " " + t.substr(2);
                continue;
            }
            para();
            kind = 3;
            text = t.substr(2);
            continue;
        }
        if (t.rfind("- ", 0) == 0) { // a point of a list
            para();
            kind = 1;
            text = t.substr(2);
            continue;
        }
        if (t.size() > 2 && std::isdigit((unsigned char)t[0]) && t[1] == '.') { // a numbered list
            para();
            kind = 2;
            number = t.substr(0, 2);
            text = trim(t.substr(2));
            continue;
        }
        if (kind == 1 || kind == 2) para(); // a normal line after a point ends the list
        text += text.empty() ? t : " " + t;
    }
    flush();
}

} // namespace

// ---- the public functions --------------------------------------------------------------------------

void wikiShow(const std::string &id) {
    open = true;
    if (!qc::wiki::find(id)) return;
    if (!current.empty() && current != id) {
        back.push_back(current);
        ahead.clear();
    }
    current = id;
    scrollUp = true;
}

bool *wikiShown() { return &open; }

void wikiDraw() {
    const std::vector<Article> &list = qc::wiki::all();
    const float u = unit();
    if (list.empty()) {
        ui::note("The folder `wiki` is missing. The articles are text files; the program needs the folder "
                 "`wiki` beside the program or beside the current folder.");
        return;
    }
    if (current.empty()) current = list.front().id;
    // A narrow panel cannot hold the list and the article beside each other. Then one button changes
    // between them.
    const float room = ImGui::GetContentRegionAvail().x;
    const bool narrow = room < 540 * u;
    static bool contents = false;
    if (!narrow || contents) {
        ImGui::BeginChild("wikilist", {narrow ? 0 : 230 * u, 0},
                          narrow ? 0 : ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX);
        if (narrow && ImGui::Button("Back to the article")) contents = false;
        ui::search("##wikifind", query, "Search the wiki");
        std::string section;
        bool openSection = true;
        for (const Article &a : list) {
            if (!qc::wiki::matches(a, query)) continue;
            if (a.section != section) {
                section = a.section;
                openSection = ImGui::CollapsingHeader(section.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
            }
            if (!openSection) continue;
            if (ImGui::Selectable(a.title.c_str(), a.id == current)) {
                wikiShow(a.id);
                contents = false;
            }
            if (ImGui::IsItemHovered() && !a.summary.empty()) ImGui::SetTooltip("%s", a.summary.c_str());
        }
        ImGui::EndChild();
        if (narrow) return;
        ImGui::SameLine();
    }
    // ---- the article
    ImGui::BeginChild("wikipage", {0, 0});
    const Article *a = qc::wiki::find(current);
    if (narrow) {
        if (ImGui::Button("Contents")) contents = true;
        ImGui::SameLine();
    }
    ImGui::BeginDisabled(back.empty());
    if (ImGui::Button("Back") && !back.empty()) {
        ahead.push_back(current);
        current = back.back();
        back.pop_back();
        scrollUp = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(ahead.empty());
    if (ImGui::Button("Forward") && !ahead.empty()) {
        back.push_back(current);
        current = ahead.back();
        ahead.pop_back();
        scrollUp = true;
    }
    ImGui::EndDisabled();
    if (a) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", a->section.c_str());
    }
    ImGui::Separator();
    ImGui::BeginChild("wikitext", {0, 0});
    if (scrollUp) {
        ImGui::SetScrollY(0);
        scrollUp = false;
    }
    if (!a) {
        ui::note("Select an article in the list.");
    } else {
        const float wrap = std::max(ImGui::GetContentRegionAvail().x - 8 * u, 120.f);
        ImGui::PushFont(fonts.strong ? fonts.strong : fonts.text, 24 * u);
        ImGui::TextUnformatted(a->title.c_str());
        ImGui::PopFont();
        if (!a->summary.empty()) {
            ImGui::Dummy({0, 2 * u});
            rich(a->summary, wrap, 0, col::soft);
        }
        ImGui::Dummy({0, 6 * u});
        body(*a, wrap);
        // The articles that belong to this one. They are buttons, thus a test can use them.
        if (!a->see.empty()) {
            ImGui::Dummy({0, 10 * u});
            ImGui::Separator();
            ImGui::TextDisabled("Read next");
            for (const std::string &id : a->see) {
                const Article *other = qc::wiki::find(id);
                if (!other) continue;
                if (ImGui::Button(other->title.c_str())) wikiShow(id);
                if (ImGui::IsItemHovered() && !other->summary.empty())
                    ImGui::SetTooltip("%s", other->summary.c_str());
                ImGui::SameLine();
            }
            ImGui::NewLine();
        }
        ImGui::Dummy({0, 20 * u});
    }
    ImGui::EndChild();
    ImGui::EndChild();
}

void wikiWindow(float scale) {
    if (!open) return;
    ImGui::SetNextWindowSize({900 * scale, 620 * scale}, ImGuiCond_FirstUseEver);
    // The window stands over the picture of a scene. A nearly solid background keeps the text readable.
    ImGui::SetNextWindowBgAlpha(.97f);
    if (ImGui::Begin("Wiki", &open)) wikiDraw();
    ImGui::End();
}

void wikiMark(const char *help, const char *id) {
    const bool hasArticle = id && *id && qc::wiki::find(id);
    if ((!help || !*help) && !hasArticle) return;
    ImGui::SameLine(0, 4 * unit());
    ImGui::TextDisabled("(?)");
    const bool hovered = ImGui::IsItemHovered();
    if (hovered && ImGui::BeginTooltip()) {
        ImGui::PushTextWrapPos(380 * unit());
        if (help && *help) ImGui::TextUnformatted(help);
        if (hasArticle) {
            const Article *a = qc::wiki::find(id);
            if (help && *help) ImGui::Separator();
            ImGui::PushFont(fonts.strong ? fonts.strong : fonts.text, 0);
            ImGui::TextUnformatted(a->title.c_str());
            ImGui::PopFont();
            if (!a->summary.empty()) ImGui::TextUnformatted(a->summary.c_str());
            ImGui::PushStyleColor(ImGuiCol_Text, col::accent);
            ImGui::TextUnformatted("Click to read the whole article");
            ImGui::PopStyleColor();
        }
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    if (hasArticle && hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) wikiShow(id);
    }
}

void wikiLink(const char *id, const char *text) {
    const Article *a = qc::wiki::find(id);
    const std::string label = text && *text ? text : a ? a->title : id;
    ImGui::PushStyleColor(ImGuiCol_Text, col::accent);
    ImGui::TextUnformatted(label.c_str());
    ImGui::PopStyleColor();
    const ImVec2 from = ImGui::GetItemRectMin(), to = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddLine({from.x, to.y - 1}, {to.x, to.y - 1}, fade(col::accent, .5f), 1);
    if (ImGui::IsItemHovered()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (a && !a->summary.empty()) ImGui::SetTooltip("%s", a->summary.c_str());
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) wikiShow(id);
    }
}

} // namespace qc::ui
