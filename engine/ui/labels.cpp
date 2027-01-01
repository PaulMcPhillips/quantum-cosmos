#include "labels.h"
#include "menu.h"
#include "theme.h"
#include <algorithm>
#include <cfloat>
#include <cmath>

namespace qc::ui {
void drawLabels(ImDrawList *list, const std::vector<Label> &labels, ImVec2 corner, float pixel) {
    std::vector<ImVec4> boxes; // the areas that already have a name. Names must not cover each other
    for (auto &l : labels) {
        const ImVec2 z = ImGui::CalcTextSize(l.text.c_str());
        const ImVec2 at(corner.x + l.at.x * pixel + 9, corner.y + l.at.y * pixel - z.y / 2 + l.dy);
        const ImVec4 b(at.x, at.y, at.x + z.x, at.y + z.y);
        bool free = true;
        for (auto &o : boxes) free = free && !(b.x < o.z && b.z > o.x && b.y < o.w && b.w > o.y);
        if (!free) continue;
        boxes.push_back(b);
        list->AddText({at.x + 1, at.y + 1}, IM_COL32(0, 0, 0, 200), l.text.c_str()); // a dark shadow
        list->AddText(at, l.colour, l.text.c_str());
    }
}

// Draws one part of a text and returns the y below it. Dear ImGui can break the lines itself, but it cannot
// put each line in the middle. Thus this function finds the lines.
static float part(ImDrawList *list, ImFont *font, float size, const std::string &text, ImVec2 at, float width,
                  bool centre, Ink colour, Ink halo) {
    const char *p = text.c_str(), *end = p + text.size();
    const ImVec4 clip(list->GetClipRectMin().x, list->GetClipRectMin().y, list->GetClipRectMax().x,
                      list->GetClipRectMax().y);
    while (p < end) {
        const char *stop = font->CalcWordWrapPosition(size, p, end, width);
        if (stop == p) ++stop; // the width is too small for one letter
        const char *line = std::find(p, stop, '\n');
        if (at.y + size > clip.y && at.y < clip.w) { // only what the user can see
            const float w = font->CalcTextSizeA(size, FLT_MAX, 0, p, line).x;
            const ImVec2 q(std::floor(at.x + (centre ? (width - w) / 2 : 0)), std::floor(at.y));
            // A soft edge keeps it easy to read
            for (ImVec2 d : {ImVec2(1, 1), ImVec2(-1, -1), ImVec2(1, -1), ImVec2(-1, 1)})
                list->AddText(font, size, {q.x + d.x, q.y + d.y}, halo, p, line);
            list->AddText(font, size, q, colour, p, line);
        }
        at.y += size * 1.2f;
        p = line;
        if (p < end && *p == '\n')
            ++p;
        else
            while (p < end && *p == ' ') ++p; // the space at which the line ended
    }
    return at.y;
}

void drawTexts(ImDrawList *list, const std::vector<PageText> &texts, ImVec2 corner, float pixel) {
    ImFont *normal = ImGui::GetFont(), *strong = bold ? bold : fonts.strong ? fonts.strong : normal;
    for (auto &t : texts) {
        const float w = t.width * pixel, size = t.size * pixel;
        ImVec2 at(corner.x + t.at.x * pixel, corner.y + t.at.y * pixel);
        if (!t.head.empty()) at.y = part(list, strong, size * 1.14f, t.head, at, w, t.centre, t.ink, t.halo);
        if (!t.small.empty())
            at.y = part(list, normal, size * .92f, t.small, at, w, t.centre, t.soft, t.halo);
        if (!t.body.empty()) part(list, normal, size, t.body, at, w, t.centre, t.ink, t.halo);
    }
}
} // namespace qc::ui
