#include "inspector.h"
#include "wiki.h"
#include "menu.h"
#include "widgets.h"
#include <algorithm>
#include <cstdio>

namespace qc::ui {
std::vector<std::string> groupsOf(const Properties &p) {
    std::vector<std::string> out;
    for (const auto &i : p.items)
        if (std::find(out.begin(), out.end(), i.group) == out.end()) out.push_back(i.group);
    return out;
}

// Writes a number with its format and its unit.
static std::string valueText(const Properties::Item &i) { return i.text(); }

bool inspectItem(Properties::Item &item, Value *newValue) {
    const std::string id = item.name + "##" + item.id;
    bool changed = false;
    switch (item.kind) {
    case Properties::Number:
    case Properties::Whole: {
        double v = asNumber(item.get());
        const bool whole = item.kind == Properties::Whole;
        // Without limits, a slider has no meaning: then the user types the number.
        if (item.about.least <= -1e299 || item.about.most >= 1e299) {
            float f = float(v);
            ImGui::TextUnformatted(item.name.c_str());
            help(item.about.help, item.about.wiki);
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputFloat(("##" + item.id).c_str(), &f, 0, 0, whole ? "%.0f" : item.about.format)) {
                v = f;
                changed = true;
            }
        } else if (whole) {
            int n = int(std::lround(v));
            if (sliderInt(id.c_str(), &n, int(item.about.least), int(item.about.most), item.about.help,
                          item.about.wiki)) {
                v = n;
                changed = true;
            }
        } else
            changed = slider(id.c_str(), &v, item.about.least, item.about.most, item.about.format,
                             item.about.log, item.about.unit, item.about.help, item.about.wiki);
        if (changed && item.set) {
            item.set(v);
            if (newValue) *newValue = v;
        }
        break;
    }
    case Properties::Switch: {
        bool v = asSwitch(item.get());
        if (toggle(id.c_str(), &v, item.about.help, item.about.wiki) && item.set) {
            item.set(v);
            changed = true;
            if (newValue) *newValue = v;
        }
        break;
    }
    case Properties::Choice: {
        int v = int(asNumber(item.get()));
        bool hit = false;
        // Short names fit side by side. Long names need a list.
        size_t longest = 0;
        for (auto &c : item.choices) longest = std::max(longest, c.size());
        if (item.choices.size() * (longest + 3) <= 34) {
            ImGui::TextUnformatted(item.name.c_str());
            help(item.about.help, item.about.wiki);
            hit = segmented(("##" + item.id).c_str(), &v, item.choices);
        } else
            hit = dropdown(id.c_str(), &v, item.choices, item.about.help, item.about.wiki);
        if (hit && item.set) {
            item.set(double(v));
            changed = true;
            if (newValue) *newValue = double(v);
        }
        break;
    }
    case Properties::Text: {
        std::string s = asText(item.get());
        char b[192];
        snprintf(b, sizeof b, "%s", s.c_str());
        ImGui::TextUnformatted(item.name.c_str());
        help(item.about.help, item.about.wiki);
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputText(("##" + item.id).c_str(), b, sizeof b) && item.set) {
            item.set(std::string(b));
            changed = true;
            if (newValue) *newValue = std::string(b);
        }
        break;
    }
    case Properties::Point: {
        dvec3 p = asPoint(item.get());
        float f[3] = {float(p.x), float(p.y), float(p.z)};
        ImGui::TextUnformatted(item.name.c_str());
        help(item.about.help, item.about.wiki);
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputFloat3(("##" + item.id).c_str(), f, item.about.format) && item.set) {
            item.set(dvec3(f[0], f[1], f[2]));
            changed = true;
            if (newValue) *newValue = dvec3(f[0], f[1], f[2]);
        }
        break;
    }
    case Properties::Colour: {
        dvec3 c = asPoint(item.get());
        float f[3] = {float(c.x), float(c.y), float(c.z)};
        ImGui::TextUnformatted(item.name.c_str());
        ImGui::SetNextItemWidth(-1);
        if (ImGui::ColorEdit3(("##" + item.id).c_str(), f, ImGuiColorEditFlags_Float) && item.set) {
            item.set(dvec3(f[0], f[1], f[2]));
            changed = true;
            if (newValue) *newValue = dvec3(f[0], f[1], f[2]);
        }
        break;
    }
    case Properties::Measure:
    case Properties::Fact: {
        const std::string v = valueText(item);
        // A long text needs its own line.
        if (v.size() > 26) {
            ImGui::TextDisabled("%s", item.name.c_str());
            ImGui::TextWrapped("%s", v.c_str());
            if (record) record->push_back({item.name, v});
        } else
            field(item.name.c_str(), v.c_str());
        break;
    }
    case Properties::Action:
        if (ImGui::Button(item.name.c_str(), {-1, 0}) && item.run) {
            item.run();
            changed = true;
        }
        if (item.about.help[0]) ImGui::SetItemTooltip("%s", item.about.help);
        if (item.about.wiki[0]) wikiMark("", item.about.wiki);
        break;
    }
    return changed;
}

InspectResult inspect(Properties &p, const char *only) {
    InspectResult out;
    std::string group = "\x01"; // a text that no group has
    bool open = true;
    for (auto &item : p.items) {
        if (only && *only && item.group != only) continue;
        if (item.group != group) {
            group = item.group;
            if (!(only && *only)) {
                // Each group can be closed. The first one is open.
                ImGui::PushStyleColor(ImGuiCol_Header, 0);
                ImGui::PushStyleColor(ImGuiCol_HeaderHovered, col::hover);
                ImGui::PushStyleColor(ImGuiCol_HeaderActive, col::hover);
                open =
                    group.empty() || ImGui::CollapsingHeader(group.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
                ImGui::PopStyleColor(3);
            }
        }
        if (!open) continue;
        ImGui::PushID(item.id.c_str());
        Value v;
        if (inspectItem(item, &v)) {
            if (item.kind == Properties::Action)
                out.ran = item.id;
            else {
                out.changed = item.id;
                out.value = v;
            }
        }
        ImGui::PopID();
        ImGui::Dummy({0, 2 * unit()});
    }
    return out;
}
} // namespace qc::ui
