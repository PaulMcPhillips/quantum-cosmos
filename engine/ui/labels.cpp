#include "labels.h"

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
} // namespace qc::ui
