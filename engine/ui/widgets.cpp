#include "widgets.h"
#include "wiki.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace qc::ui {
// The text before "##" is the visible name. Dear ImGui uses the whole text to tell two controls apart.
static const char *visible(const char *label) {
    const char *h = strstr(label, "##");
    return h ? h : label + strlen(label);
}

// The name that Dear ImGui gives to the control itself. The visible text stands inside the name, thus two
// controls with different texts never share their state, and the robot of the tests finds a control by its
// text. "Speed##rate" becomes "##Speed".
static std::string itemName(const char *label) {
    const char *end = visible(label);
    return end == label ? std::string(label) : "##" + std::string(label, end);
}

static void labelLeft(const char *label, float &width) {
    const char *end = visible(label);
    if (end != label) {
        ImGui::TextUnformatted(label, end);
        ImGui::SameLine();
    }
    width = ImGui::GetContentRegionAvail().x;
}

// The wiki draws the marker, because it also knows the summary of the article behind it.
void help(const char *text, const char *wiki) { wikiMark(text, wiki); }

bool toggle(const char *label, bool *value, const char *info, const char *wiki) {
    const std::string id = itemName(label);
    const float h = ImGui::GetFrameHeight() * .78f, w = h * 1.85f;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float pad = (ImGui::GetFrameHeight() - h) * .5f;
    bool changed = ImGui::InvisibleButton(id.c_str(), {w, ImGui::GetFrameHeight()});
    if (changed) *value = !*value;
    // The ball moves smoothly. ImGui keeps one number for each control between the frames.
    ImGuiStorage *s = ImGui::GetStateStorage();
    const ImGuiID key = ImGui::GetID((id + "anim").c_str());
    float f = s->GetFloat(key, *value ? 1.f : 0.f);
    f += (*value ? 1.f - f : -f) * std::min(1.f, ImGui::GetIO().DeltaTime * 14);
    s->SetFloat(key, f);
    ImDrawList *d = ImGui::GetWindowDrawList();
    const ImVec2 a(at.x, at.y + pad), b(at.x + w, at.y + pad + h);
    const ImU32 off = ImGui::IsItemHovered() ? col::hover : col::raised;
    d->AddRectFilled(a, b, mix(off, col::accent, f), h * .5f);
    const float r = h * .5f - 2 * unit();
    d->AddCircleFilled({a.x + h * .5f + (w - h) * f, (a.y + b.y) * .5f}, r, IM_COL32(255, 255, 255, 235));
    ImGui::SameLine(0, 8 * unit());
    const char *end = visible(label);
    if (end != label) ImGui::TextUnformatted(label, end);
    help(info, wiki);
    if (record && end != label) record->push_back({std::string(label, end), *value ? "on" : "off"});
    return changed;
}

// Draws the track of a slider and returns the rectangle of the control.
static bool bar(const char *id, double *value, double least, double most, const char *format, bool log,
                const char *unit_) {
    const float h = ImGui::GetFrameHeight();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::SetNextItemWidth(w);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, 0);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, 0);
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, 0);
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, 0);
    ImGui::PushStyleColor(ImGuiCol_Text, 0);
    const bool changed =
        ImGui::SliderScalar(id, ImGuiDataType_Double, value, &least, &most, "",
                            ImGuiSliderFlags_AlwaysClamp | (log ? ImGuiSliderFlags_Logarithmic : 0));
    ImGui::PopStyleColor(6);
    double f = log && least > 0 ? std::log(*value / least) / std::log(most / least)
                                : (*value - least) / (most - least);
    f = std::clamp(f, 0., 1.);
    ImDrawList *d = ImGui::GetWindowDrawList();
    const ImVec2 a(at.x, at.y), b(at.x + w, at.y + h);
    const float round = h * .28f;
    d->AddRectFilled(a, b, ImGui::IsItemHovered() || ImGui::IsItemActive() ? col::hover : col::raised, round);
    if (f > 0.001) {
        d->PushClipRect(a, {a.x + w * float(f), b.y}, true);
        d->AddRectFilled(a, b, fade(col::accent, ImGui::IsItemActive() ? .95f : .72f), round);
        d->PopClipRect();
    }
    char text[96];
    snprintf(text, sizeof text, format, *value);
    if (unit_ && *unit_) {
        strncat(text, " ", sizeof text - strlen(text) - 1);
        strncat(text, unit_, sizeof text - strlen(text) - 1);
    }
    const ImVec2 size = ImGui::CalcTextSize(text);
    d->AddText({b.x - size.x - 8 * ui::unit(), a.y + (h - size.y) * .5f}, col::text, text);
    if (record) record->push_back({id + (id[0] == '#' ? 2 : 0), text});
    return changed;
}

bool slider(const char *label, double *value, double least, double most, const char *format, bool log,
            const char *unit_, const char *info, const char *wiki) {
    const char *end = visible(label);
    if (end != label) {
        ImGui::TextUnformatted(label, end);
        help(info, wiki);
    }
    const bool changed = bar(itemName(label).c_str(), value, least, most, format, log, unit_);
    if (record && end != label && !record->empty()) record->back().first = std::string(label, end);
    return changed;
}

bool sliderInt(const char *label, int *value, int least, int most, const char *info, const char *wiki) {
    double v = *value;
    const bool changed = slider(label, &v, least, most, "%.0f", false, "", info, wiki);
    if (changed) *value = int(std::lround(v));
    return changed;
}

bool segmented(const char *id, int *value, const std::vector<std::string> &names) {
    if (names.empty()) return false;
    const char *end = visible(id);
    if (end != id) ImGui::TextUnformatted(id, end);
    const float h = ImGui::GetFrameHeight(), w = ImGui::GetContentRegionAvail().x;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImDrawList *d = ImGui::GetWindowDrawList();
    d->AddRectFilled(at, {at.x + w, at.y + h}, col::raised, h * .28f);
    const float part = w / names.size();
    bool changed = false;
    for (size_t i = 0; i < names.size(); ++i) {
        ImGui::SetCursorScreenPos({at.x + part * i, at.y});
        // Each part carries its own text, thus a test can click one of them by its name.
        if (ImGui::InvisibleButton(("##" + names[i]).c_str(), {part, h})) {
            *value = int(i);
            changed = true;
        }
        const bool on = *value == int(i), over = ImGui::IsItemHovered();
        const ImVec2 a(at.x + part * i + 2, at.y + 2), b(a.x + part - 4, at.y + h - 2);
        if (on)
            d->AddRectFilled(a, b, col::accent, h * .24f);
        else if (over)
            d->AddRectFilled(a, b, col::hover, h * .24f);
        const ImVec2 size = ImGui::CalcTextSize(names[i].c_str());
        d->PushClipRect(a, b, true);
        d->AddText({(a.x + b.x - size.x) * .5f, (a.y + b.y - size.y) * .5f}, on ? IM_COL32_WHITE : col::soft,
                   names[i].c_str());
        d->PopClipRect();
    }
    ImGui::SetCursorScreenPos({at.x, at.y + h});
    ImGui::Dummy({w, 0});
    if (record && *value < int(names.size()))
        record->push_back({end != id ? std::string(id, end) : id, names[*value]});
    return changed;
}

bool dropdown(const char *label, int *value, const std::vector<std::string> &names, const char *info,
              const char *wiki) {
    const char *end = visible(label);
    if (end != label) {
        ImGui::TextUnformatted(label, end);
        help(info, wiki);
    }
    ImGui::SetNextItemWidth(-1);
    bool changed = false;
    const char *now = *value >= 0 && *value < int(names.size()) ? names[*value].c_str() : "";
    if (ImGui::BeginCombo(itemName(label).c_str(), now)) {
        for (size_t i = 0; i < names.size(); ++i)
            if (ImGui::Selectable(names[i].c_str(), *value == int(i))) {
                *value = int(i);
                changed = true;
            }
        ImGui::EndCombo();
    }
    if (record) record->push_back({end != label ? std::string(label, end) : label, now});
    return changed;
}

bool iconButton(const char *icon, const char *info, bool on, ImU32 colour) {
    const float h = ImGui::GetFrameHeight();
    const std::string id = "##" + std::string(info && *info ? info : icon);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool hit = ImGui::InvisibleButton(id.c_str(), {h, h});
    const bool over = ImGui::IsItemHovered();
    ImDrawList *d = ImGui::GetWindowDrawList();
    if (on || over)
        d->AddRectFilled(at, {at.x + h, at.y + h}, on ? colour ? colour : col::accent : col::hover, h * .25f);
    const ImVec2 size = ImGui::CalcTextSize(icon);
    d->AddText({at.x + (h - size.x) * .5f, at.y + (h - size.y) * .5f}, on ? IM_COL32_WHITE : col::text, icon);
    if (info && *info) ImGui::SetItemTooltip("%s", info);
    return hit;
}

bool search(const char *id, std::string &text, const char *hint, float width) {
    char buffer[128];
    snprintf(buffer, sizeof buffer, "%s", text.c_str());
    const float h = ImGui::GetFrameHeight();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::SetNextItemWidth(width);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {h * .95f, ImGui::GetStyle().FramePadding.y});
    if (ImGui::InputTextWithHint(itemName(id).c_str(), hint, buffer, sizeof buffer)) text = buffer;
    ImGui::PopStyleVar();
    ImGui::GetWindowDrawList()->AddText({at.x + h * .3f, at.y + ImGui::GetStyle().FramePadding.y},
                                        text.empty() ? col::faint : col::soft,
                                        fonts.icons ? ICON_SEARCH : "/");
    return !text.empty();
}

void chip(const char *text, ImU32 colour) {
    const ImVec2 size = ImGui::CalcTextSize(text);
    const float pad = 6 * unit(), h = size.y + 4 * unit();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::Dummy({size.x + 2 * pad, h});
    ImDrawList *d = ImGui::GetWindowDrawList();
    d->AddRectFilled(at, {at.x + size.x + 2 * pad, at.y + h}, fade(colour, .22f), h * .5f);
    d->AddText({at.x + pad, at.y + 2 * unit()}, colour, text);
}

void field(const char *name, const char *value, ImU32 colour) {
    ImGui::TextDisabled("%s", name);
    const float want = ImGui::CalcTextSize(value).x;
    ImGui::SameLine(std::max(110 * unit(), ImGui::GetContentRegionAvail().x - want));
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    ImGui::TextUnformatted(value);
    ImGui::PopStyleColor();
    if (record) record->push_back({name, value});
}

void heading(const char *text, const char *icon) {
    ImGui::Dummy({0, 3 * unit()});
    if (icon && fonts.icons) {
        ImGui::PushStyleColor(ImGuiCol_Text, col::faint);
        ImGui::TextUnformatted(icon);
        ImGui::PopStyleColor();
        ImGui::SameLine(0, 7 * unit());
    }
    if (fonts.strong) ImGui::PushFont(fonts.strong, 0);
    ImGui::TextUnformatted(text);
    if (fonts.strong) ImGui::PopFont();
    ImGui::Separator();
}

void cardBegin(const char *id, float height) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::ColorConvertU32ToFloat4(col::panel));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 7 * unit());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {9 * unit(), 8 * unit()});
    ImGui::BeginChild(id, {0, height}, ImGuiChildFlags_AutoResizeY * (height == 0) | ImGuiChildFlags_Borders);
}

void cardEnd() {
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

void sparkline(const char *id, const std::vector<float> &values, ImU32 colour, float width, float height) {
    if (height <= 0) height = ImGui::GetFrameHeight();
    if (width <= 0) width = ImGui::GetContentRegionAvail().x;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushID(id);
    ImGui::InvisibleButton("##s", {width, height});
    ImGui::PopID();
    if (values.size() < 2) return;
    float lo = values[0], hi = values[0];
    for (float v : values) lo = std::min(lo, v), hi = std::max(hi, v);
    if (hi - lo < 1e-9f) hi = lo + 1;
    ImDrawList *d = ImGui::GetWindowDrawList();
    std::vector<ImVec2> p(values.size());
    for (size_t i = 0; i < values.size(); ++i)
        p[i] = {at.x + width * i / (values.size() - 1),
                at.y + height * (1 - (values[i] - lo) / (hi - lo)) * .92f + height * .04f};
    // The area below the line, then the line itself
    for (size_t i = 1; i < p.size(); ++i)
        d->AddQuadFilled(p[i - 1], p[i], {p[i].x, at.y + height}, {p[i - 1].x, at.y + height},
                         fade(colour, .13f));
    d->AddPolyline(p.data(), int(p.size()), colour, 0, 1.7f * unit());
}

// ---------------------------------------------------------------- messages
namespace {
struct Toast {
    std::string text;
    int kind;
    double left;
};

std::vector<Toast> toasts;
} // namespace

void toast(const std::string &text, int kind) { toasts.push_back({text, kind, 4.2}); }

void drawToasts(float screenW, float screenH, double dt) {
    if (toasts.empty()) return;
    const ImU32 colour[] = {col::accent, col::good, col::warn, col::bad};
    const char *icon[] = {ICON_INFO, ICON_CHECK, ICON_WARNING, ICON_ERROR};
    ImDrawList *d = ImGui::GetForegroundDrawList();
    float y = screenH - 18 * unit();
    for (size_t i = toasts.size(); i-- > 0;) {
        Toast &t = toasts[i];
        t.left -= dt;
        const float fadeIn =
            float(std::clamp((4.2 - t.left) * 6, 0., 1.)) * float(std::clamp(t.left * 3, 0., 1.));
        const ImVec2 size = ImGui::CalcTextSize(t.text.c_str());
        const float h = size.y + 18 * unit(), w = size.x + 54 * unit();
        const ImVec2 a(screenW - w - 18 * unit(), y - h), b(screenW - 18 * unit(), y);
        d->AddRectFilled(a, b, fade(col::raised, .97f * fadeIn), 8 * unit());
        d->AddRect(a, b, fade(colour[t.kind & 3], .5f * fadeIn), 8 * unit());
        d->AddRectFilled(a, {a.x + 3 * unit(), b.y}, fade(colour[t.kind & 3], fadeIn), 8 * unit());
        if (fonts.icons)
            d->AddText({a.x + 15 * unit(), a.y + 9 * unit()}, fade(colour[t.kind & 3], fadeIn),
                       icon[t.kind & 3]);
        d->AddText({a.x + 38 * unit(), a.y + 9 * unit()}, fade(col::text, fadeIn), t.text.c_str());
        y -= h + 8 * unit();
    }
    std::erase_if(toasts, [](const Toast &t) { return t.left <= 0; });
}

void keyCap(const char *text) {
    const ImVec2 size = ImGui::CalcTextSize(text);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float pad = 5 * unit(), h = size.y + 4 * unit();
    ImGui::Dummy({size.x + 2 * pad, h});
    ImDrawList *d = ImGui::GetWindowDrawList();
    d->AddRectFilled(at, {at.x + size.x + 2 * pad, at.y + h}, col::raised, 4 * unit());
    d->AddRect(at, {at.x + size.x + 2 * pad, at.y + h}, col::line, 4 * unit());
    d->AddText({at.x + pad, at.y + 2 * unit()}, col::soft, text);
}
} // namespace qc::ui
