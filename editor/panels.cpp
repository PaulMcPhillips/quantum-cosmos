// The panels of the editor: the world tree, the inspector, the library, the time line, the charts and the
// console. Each function draws one window.
#include "editor.h"
#include "engine/core/wikitext.h"
#include "engine/ui/wiki.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>

namespace fs = std::filesystem;

namespace qc {
// Does the text `text` hold the text `part`? Upper and lower case are the same.
static bool holds(const std::string &text, const std::string &part) {
    if (part.empty()) return true;
    auto it = std::search(text.begin(), text.end(), part.begin(), part.end(),
                          [](char a, char b) { return tolower(uint8_t(a)) == tolower(uint8_t(b)); });
    return it != text.end();
}

// ---------------------------------------------------------------- the world tree
void Editor::hierarchyPanel() {
    ImGui::Begin("World");
    ui::search("##find", search, "Search a space or an object");
    ImGui::Dummy({0, 4 * ui::unit()});
    // What a click in a context menu asks for. Copy and Remove change the lists that the two loops below
    // read, thus the work must wait until the loops have ended.
    std::function<void()> later;
    for (auto &sp : world.spaces) {
        Space &s = *sp;
        if (s.plan.parent) continue; // the tree shows a space inside its parent
        ImGui::PushID(int(s.plan.id));
        const bool open_ = s.plan.id == world.active;
        int flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth |
                    ImGuiTreeNodeFlags_DefaultOpen;
        if (open_ && !object) flags |= ImGuiTreeNodeFlags_Selected;
        const bool show = ImGui::TreeNodeEx("##space", flags, "%s  %s", ICON_LAYERS, s.plan.name.c_str());
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
            world.active = s.plan.id;
            object = 0;
            if (!s.ready) {
                s.start();
                s.ready = true;
            }
        }
        if (ImGui::BeginPopupContextItem("menu")) {
            if (ImGui::MenuItem("Start again")) {
                world.active = s.plan.id;
                later = [this] { restart(); };
            }
            if (ImGui::MenuItem("Remove", nullptr, false, world.spaces.size() > 1)) {
                world.active = s.plan.id;
                object = 0;
                later = [this] { deleteSelected(); };
            }
            ImGui::EndPopup();
        }
        if (show) {
            // The objects of this space
            for (auto &o : s.plan.objects) {
                if (!holds(o.name, search)) continue;
                ImGui::PushID(int(o.id));
                const bool mine = s.plan.id == world.active && o.id == object;
                if (ImGui::Selectable(("     " + o.name).c_str(), mine)) {
                    world.active = s.plan.id;
                    object = o.id;
                }
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) focusOnSelection();
                if (ImGui::BeginPopupContextItem("objmenu")) {
                    world.active = s.plan.id;
                    object = o.id;
                    if (ImGui::MenuItem("Show it in the view", "F")) focusOnSelection();
                    if (ImGui::MenuItem("Copy", "Ctrl+D")) later = [this] { duplicateObject(); };
                    if (ImGui::MenuItem("Remove", "Del")) later = [this] { deleteSelected(); };
                    ImGui::EndPopup();
                }
                ImGui::PopID();
            }
            if (s.plan.objects.empty()) ImGui::TextDisabled("  no objects");
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (later) later();
    ImGui::Dummy({0, 6 * ui::unit()});
    if (ImGui::Button(ICON_ADD "  Add a space", {-1, 0})) ImGui::OpenPopup("addspace");
    if (ImGui::BeginPopup("addspace")) {
        std::string group;
        for (auto &t : spaceTypes()) {
            if (t.group != group) {
                group = t.group;
                ImGui::SeparatorText(group.c_str());
            }
            if (ImGui::MenuItem(t.name.c_str())) addSpace(t.id);
            ImGui::SetItemTooltip("%s", t.info.c_str());
        }
        ImGui::EndPopup();
    }
    ImGui::End();
}

// ---------------------------------------------------------------- the inspector
void Editor::inspectorPanel() {
    ImGui::Begin("Inspector");
    Space *s = space();
    if (!s) {
        ImGui::TextDisabled("No space.");
        ImGui::End();
        return;
    }
    Object *o = nullptr;
    for (auto &q : s->plan.objects)
        if (q.id == object) o = &q;
    if (o) {
        ui::heading(o->name.c_str(), ICON_PLACE);
        char name[96];
        snprintf(name, sizeof name, "%s", o->name.c_str());
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputText("##name", name, sizeof name)) {
            o->name = name;
            world.dirty = true;
        }
        Properties p;
        s->describe(*o, p);
        const ui::InspectResult r = ui::inspect(p);
        if (r) {
            world.dirty = true;
            if (!r.changed.empty()) {
                record(r.changed, r.value, o->id);
                if (s->now() <= s->tMin() + 1e-12) s->start();
            }
        }
        ImGui::Dummy({0, 8 * ui::unit()});
        if (ImGui::Button(ICON_TARGET "  Show it in the view", {-1, 0})) focusOnSelection();
        if (ImGui::Button(ICON_DELETE "  Remove", {-1, 0})) deleteSelected();
    } else {
        ui::heading(s->plan.name.c_str(), ICON_LAYERS);
        ImGui::TextDisabled("%s", s->name());
        ImGui::SameLine();
        ui::chip(s->scale(), ui::col::violet);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(ui::col::soft));
        ImGui::TextWrapped("%s", s->info());
        ImGui::PopStyleColor();
        ImGui::Dummy({0, 6 * ui::unit()});
        char name[96];
        snprintf(name, sizeof name, "%s", s->plan.name.c_str());
        ImGui::TextDisabled("Name");
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputText("##spacename", name, sizeof name)) {
            s->plan.name = name;
            world.dirty = true;
        }
        ImGui::Dummy({0, 6 * ui::unit()});
        Properties p;
        s->describe(p);
        const ui::InspectResult r = ui::inspect(p);
        if (r) {
            world.dirty = true;
            if (!r.changed.empty()) record(r.changed, r.value, 0);
        }
        if (p.items.empty()) ImGui::TextDisabled("This space has no settings yet.");
    }
    ImGui::End();
}

// ---------------------------------------------------------------- the library
void Editor::libraryPanel() {
    ImGui::Begin("Library");
    Space *s = space();
    ui::search("##libfind", objectSearch, "Search");
    ImGui::Dummy({0, 4 * ui::unit()});
    if (ImGui::BeginTabBar("libtabs")) {
        if (ImGui::BeginTabItem("Objects")) {
            if (!s)
                ImGui::TextDisabled("No space.");
            else {
                const auto types = s->objectTypes();
                if (types.empty())
                    ImGui::TextWrapped(
                        "The space \"%s\" has no objects that you can add. Its experiments are "
                        "in the inspector.",
                        s->name());
                std::string group;
                for (auto &t : types) {
                    if (!holds(t.name, objectSearch) && !holds(t.info, objectSearch)) continue;
                    if (t.group != group) {
                        group = t.group;
                        ImGui::SeparatorText(group.c_str());
                    }
                    ImGui::PushID(t.id.c_str());
                    if (ImGui::Selectable(t.name.c_str(), false, 0, {0, ImGui::GetFrameHeight()}))
                        addObject(t);
                    if (ImGui::IsItemHovered() && !t.info.empty()) ImGui::SetTooltip("%s", t.info.c_str());
                    ImGui::PopID();
                }
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Spaces")) {
            std::string group;
            for (auto &t : spaceTypes()) {
                if (!holds(t.name, objectSearch) && !holds(t.info, objectSearch)) continue;
                if (t.group != group) {
                    group = t.group;
                    ImGui::SeparatorText(group.c_str());
                }
                ImGui::PushID(t.id.c_str());
                if (ImGui::Selectable(t.name.c_str(), false, 0, {0, ImGui::GetFrameHeight()})) addSpace(t.id);
                ImGui::SetItemTooltip("%s", t.info.c_str());
                ImGui::PopID();
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

// ---------------------------------------------------------------- the time line
void Editor::timelinePanel() {
    ImGui::Begin("Time line");
    Space *s = space();
    if (!s) {
        ImGui::TextDisabled("No space.");
        ImGui::End();
        return;
    }
    const double lo = s->tMin(), hi = std::max(s->tMax(), lo + 1e-9);
    double t = s->now();
    // The slider of the time. A logarithmic scale shows the first part of a long history.
    ImGui::TextDisabled("%s  of  %s", s->timeText(t).c_str(), s->timeText(hi).c_str());
    ImGui::SameLine();
    if (s->busy()) {
        ImGui::SameLine(0, 14 * ui::unit());
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ui::col::warn), "calculating...");
    }
    ImGui::SetNextItemWidth(-1);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    if (ImGui::SliderScalar("##time", ImGuiDataType_Double, &t, &lo, &hi, "",
                            ImGuiSliderFlags_AlwaysClamp |
                                (s->timeCurve() > 0 ? ImGuiSliderFlags_Logarithmic : 0)))
        s->seek(t);
    // The marks of the changes
    ImDrawList *d = ImGui::GetWindowDrawList();
    const float h = ImGui::GetFrameHeight();
    for (auto &c : s->plan.changes) {
        const float x = at.x + width * float((c.time - lo) / (hi - lo));
        d->AddTriangleFilled({x - 4 * ui::unit(), at.y}, {x + 4 * ui::unit(), at.y}, {x, at.y + h * .5f},
                             ui::col::violet);
    }
    ImGui::Dummy({0, 4 * ui::unit()});
    // The list of the changes
    if (s->plan.changes.empty())
        ImGui::TextWrapped("No changes yet. Move the clock to a time and change a setting: the editor writes "
                           "the change here, and the simulation repeats it after a new start.");
    else if (ImGui::BeginTable("changes", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Time");
        ImGui::TableSetupColumn("Object");
        ImGui::TableSetupColumn("Setting");
        ImGui::TableSetupColumn("Value");
        ImGui::TableHeadersRow();
        int remove = -1;
        for (size_t i = 0; i < s->plan.changes.size(); ++i) {
            const Change &c = s->plan.changes[i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::PushID(int(i));
            if (ImGui::Selectable(s->timeText(c.time).c_str(), false, ImGuiSelectableFlags_SpanAllColumns))
                s->seek(c.time);
            if (ImGui::BeginPopupContextItem("cmenu")) {
                if (ImGui::MenuItem("Remove this change")) remove = int(i);
                ImGui::EndPopup();
            }
            ImGui::TableNextColumn();
            const Object *o = s->plan.find(c.object);
            ImGui::TextDisabled("%s", c.object ? (o ? o->name.c_str() : "?") : "the space");
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(c.item.c_str());
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", asText(c.value).c_str());
            ImGui::PopID();
        }
        ImGui::EndTable();
        if (remove >= 0) {
            world.mark("Remove a change");
            s->plan.changes.erase(s->plan.changes.begin() + remove);
            s->restart();
        }
    }
    ImGui::End();
}

// ---------------------------------------------------------------- the charts
// Writes the measurements of the active space into the series.
void Editor::collect(double dt) {
    Space *s = space();
    if (!s) return;
    static double last = 0;
    if (engine.wall - last < .12) return; // 8 values in a second are sufficient for a chart
    last = engine.wall;
    Properties p;
    s->describe(p);
    for (auto &item : p.items) {
        if (item.kind != Properties::Measure) continue;
        Series *q = nullptr;
        for (auto &e : series)
            if (e.id == item.id) q = &e;
        if (!q) {
            static const ImU32 wheel[] = {ui::col::accent, ui::col::good, ui::col::warn,
                                          ui::col::violet, ui::col::bad,  IM_COL32(94, 212, 220, 255)};
            series.push_back(
                {item.id, item.name, item.about.unit, {}, {}, series.size() < 2, wheel[series.size() % 6]});
            q = &series.back();
        }
        const float now = float(s->now());
        if (!q->time.empty() && now < q->time.back()) { // the clock went back
            q->time.clear();
            q->value.clear();
        }
        q->time.push_back(now);
        q->value.push_back(float(item.number()));
        if (q->time.size() > 3000) {
            q->time.erase(q->time.begin(), q->time.begin() + 1000);
            q->value.erase(q->value.begin(), q->value.begin() + 1000);
        }
    }
    (void)dt;
}

void Editor::chartPanel() {
    ImGui::Begin("Charts");
    Space *s = space();
    if (!s || series.empty()) {
        ImGui::TextDisabled("The measurements of the space appear here while it runs.");
        ImGui::End();
        return;
    }
    // The list of the measurements on the left side
    ImGui::BeginChild("list", {190 * ui::unit(), 0});
    for (auto &q : series) {
        ImGui::PushID(q.id.c_str());
        ImGui::ColorButton("##c", ImGui::ColorConvertU32ToFloat4(q.colour),
                           ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop,
                           {12 * ui::unit(), 12 * ui::unit()});
        ImGui::SameLine();
        ImGui::Checkbox(q.name.c_str(), &q.shown);
        ImGui::PopID();
    }
    ImGui::Dummy({0, 6 * ui::unit()});
    if (ImGui::Button(ICON_EXPORT "  Save as CSV", {-1, 0})) {
        const std::string path = (fs::path(worldFolder()) / "measurements.csv").string();
        std::ofstream f(path);
        f << "time";
        for (auto &q : series) f << "," << q.name << (q.unit[0] ? std::string(" (") + q.unit + ")" : "");
        f << "\n";
        const size_t rows = series.empty() ? 0 : series.front().time.size();
        for (size_t i = 0; i < rows; ++i) {
            f << series.front().time[i];
            for (auto &q : series) f << "," << (i < q.value.size() ? q.value[i] : 0.f);
            f << "\n";
        }
        say(f ? "Saved " + path : "The file does not save.", f ? 1 : 3);
    }
    ImGui::EndChild();
    ImGui::SameLine();
    // The chart itself
    ImGui::BeginChild("plot", {0, 0});
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 size = ImGui::GetContentRegionAvail();
    ImDrawList *d = ImGui::GetWindowDrawList();
    d->AddRectFilled(at, {at.x + size.x, at.y + size.y}, ui::col::back, 6 * ui::unit());
    const float pad = 34 * ui::unit();
    const ImVec2 a(at.x + pad, at.y + 10 * ui::unit()),
        b(at.x + size.x - 10 * ui::unit(), at.y + size.y - pad * .6f);
    for (int i = 0; i <= 4; ++i) { // the lines of the grid
        const float y = a.y + (b.y - a.y) * i / 4;
        d->AddLine({a.x, y}, {b.x, y}, ui::col::line);
    }
    float most = 0, lowest = 1e30f;
    for (auto &q : series)
        if (q.shown)
            for (float v : q.value) most = std::max(most, v), lowest = std::min(lowest, v);
    if (lowest > most) lowest = 0;
    if (most - lowest < 1e-9f) most = lowest + 1;
    for (auto &q : series) {
        if (!q.shown || q.value.size() < 2) continue;
        const float t0 = q.time.front(), t1 = std::max(q.time.back(), t0 + 1e-9f);
        std::vector<ImVec2> line(q.value.size());
        for (size_t i = 0; i < q.value.size(); ++i)
            line[i] = {a.x + (b.x - a.x) * (q.time[i] - t0) / (t1 - t0),
                       b.y - (b.y - a.y) * (q.value[i] - lowest) / (most - lowest)};
        d->AddPolyline(line.data(), int(line.size()), q.colour, 0, 1.8f * ui::unit());
    }
    char text[64];
    snprintf(text, sizeof text, "%.4g", most);
    d->AddText({at.x + 4 * ui::unit(), a.y - 2}, ui::col::faint, text);
    snprintf(text, sizeof text, "%.4g", lowest);
    d->AddText({at.x + 4 * ui::unit(), b.y - 12 * ui::unit()}, ui::col::faint, text);
    d->AddText({a.x, b.y + 4 * ui::unit()}, ui::col::faint, s->timeText(s->now()).c_str());
    ImGui::EndChild();
    ImGui::End();
}

// ---------------------------------------------------------------- the console
void Editor::consolePanel() {
    ImGui::Begin("Console");
    if (ImGui::Button(ICON_DELETE "  Empty")) notes.clear();
    ImGui::SameLine();
    ImGui::TextDisabled("%d lines", int(notes.size()));
    ImGui::Separator();
    ImGui::BeginChild("lines");
    const ImU32 colour[] = {ui::col::soft, ui::col::good, ui::col::warn, ui::col::bad};
    for (auto &n : notes) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(ui::col::faint));
        ImGui::Text("%6.1f s", n.time);
        ImGui::PopStyleColor();
        ImGui::SameLine(70 * ui::unit());
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(colour[n.kind & 3]));
        ImGui::TextWrapped("%s", n.text.c_str());
        ImGui::PopStyleColor();
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4) ImGui::SetScrollHereY(1);
    ImGui::EndChild();
    ImGui::End();
}

// ---------------------------------------------------------------- the command palette
void Editor::palette() {
    if (!paletteOpen) return;
    ImGui::OpenPopup("palette");
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x * .5f, vp->WorkPos.y + vp->WorkSize.y * .25f},
                            ImGuiCond_Always, {.5f, 0});
    ImGui::SetNextWindowSize({520 * ui::unit(), 0});
    if (ImGui::BeginPopup("palette")) {
        struct Command {
            std::string name;
            std::function<void()> run;
        };

        std::vector<Command> all = {
            {"Play or pause", [this] { playing = !playing; }},
            {"One step",
             [this] {
                 step = true;
                 playing = false;
             }},
            {"Back to the start", [this] { restart(); }},
            {"Save the world", [this] { saveFile(false); }},
            {"Show the selected object", [this] { focusOnSelection(); }},
            {"Copy the object", [this] { duplicateObject(); }},
            {"Remove the selection", [this] { deleteSelected(); }},
            {"Undo", [this] { world.undo(); }},
            {"Redo", [this] { world.redo(); }},
            {"Handles on or off", [this] { showHandles = !showHandles; }},
            {"Grid on or off", [this] { showGrid = !showGrid; }},
            {"Names on or off", [this] { engine.ov.labels = !engine.ov.labels; }},
            {"Keys and mouse", [this] { helpOpen = true; }},
        };
        for (auto &t : spaceTypes()) {
            const std::string id = t.id;
            all.push_back({"New world: " + t.name, [this, id] { newWorld(id); }});
            all.push_back({"Add the space: " + t.name, [this, id] { addSpace(id); }});
        }
        ImGui::SetNextItemWidth(-1);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::InputTextWithHint("##cmd", "Type a command", paletteText, sizeof paletteText);
        ImGui::Separator();
        int shown = 0;
        for (auto &c : all) {
            if (!holds(c.name, paletteText) || shown >= 9) continue;
            ++shown;
            if (ImGui::Selectable(c.name.c_str()) || (shown == 1 && ImGui::IsKeyPressed(ImGuiKey_Enter))) {
                c.run();
                paletteOpen = false;
                paletteText[0] = 0;
                ImGui::CloseCurrentPopup();
                break;
            }
        }
        if (!shown) ImGui::TextDisabled("No command with this name.");
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            paletteOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    } else
        paletteOpen = false;
}

// ---------------------------------------------------------------- help
// The wiki: all articles about the program, the physics and the editor. The articles are text files in
// the folder `wiki`; see engine/ui/wiki.h.
void Editor::wikiPanel() {
    if (ImGui::Begin("Wiki")) {
        if (Space *s = space()) {
            const std::string id = wiki::articleOf(s->plan.type);
            if (wiki::find(id)) {
                ImGui::TextDisabled("This space:");
                ImGui::SameLine();
                ui::wikiLink(id.c_str(), s->name());
                ImGui::Separator();
            }
        }
        ui::wikiDraw();
    }
    ImGui::End();
}

void Editor::help() {
    if (helpOpen) {
        ImGui::SetNextWindowSize({540 * ui::unit(), 0}, ImGuiCond_Appearing);
        if (ImGui::Begin("Keys and mouse", &helpOpen)) {
            struct Row {
                const char *key, *what;
            };

            static const Row rows[] = {{"Left mouse button", "Select an object, or pull a handle"},
                                       {"Right mouse button", "Turn the camera"},
                                       {"Wheel", "Nearer or farther"},
                                       {"F", "Show the selected object"},
                                       {"Space", "Play or pause"},
                                       {"N", "One step"},
                                       {"Ctrl+R", "Back to the start"},
                                       {"Ctrl+S", "Save"},
                                       {"Ctrl+O", "Open"},
                                       {"Ctrl+Z / Ctrl+Y", "Undo / Redo"},
                                       {"Ctrl+D", "Copy the object"},
                                       {"Del", "Remove the selection"},
                                       {"Ctrl+K", "Find a command"},
                                       {"F5", "Read the shaders again"},
                                       {"F1", "This window"},
                                       {"F2", "The wiki"}};
            if (ImGui::BeginTable("keys", 2, ImGuiTableFlags_RowBg)) {
                for (auto &r : rows) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ui::keyCap(r.key);
                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(r.what);
                }
                ImGui::EndTable();
            }
        }
        ImGui::End();
    }
    if (aboutOpen) {
        ImGui::SetNextWindowSize({520 * ui::unit(), 0}, ImGuiCond_Appearing);
        if (ImGui::Begin("About the editor", &aboutOpen)) {
            ui::heading("Cosmos Editor");
            ImGui::TextWrapped(
                "The editor builds worlds from the elements of the engine: quantum waves, atoms, molecules, "
                "proteins, cells, tissues, embryos, planetary systems, stars and galaxies. Each space has "
                "its "
                "own physics and its own clock. The editor only shows what the space says about itself, thus "
                "a new kind of space gets its complete menu without any menu code.");
            ImGui::Dummy({0, 6 * ui::unit()});
            ui::field("Spaces in the library", std::to_string(spaceTypes().size()).c_str());
            ui::field("Files", "JSON, in Documents / Quantum Cosmos");
        }
        ImGui::End();
    }
}

// ---------------------------------------------------------------- the file dialog
// A simple list of the files in the folder of the worlds. The program uses no system dialog, thus it works in
// the same way on every computer and a test can use it.
std::string askFile(const char *id, bool save, bool &open) {
    std::string result;
    ImGui::OpenPopup(id);
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x * .5f, vp->WorkPos.y + vp->WorkSize.y * .5f},
                            ImGuiCond_Always, {.5f, .5f});
    ImGui::SetNextWindowSize({560 * ui::unit(), 420 * ui::unit()}, ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal(id, &open)) {
        ImGui::TextDisabled("%s", worldFolder().c_str());
        ImGui::Separator();
        static char name[128] = "world.world.json";
        ImGui::BeginChild("files", {0, -ImGui::GetFrameHeightWithSpacing() * 1.6f});
        std::error_code e;
        std::vector<fs::directory_entry> files;
        for (auto &f : fs::directory_iterator(worldFolder(), e))
            if (f.is_regular_file(e) && f.path().extension() == ".json") files.push_back(f);
        std::sort(files.begin(), files.end(),
                  [](const auto &a, const auto &b) { return a.path() < b.path(); });
        for (auto &f : files) {
            const std::string text = f.path().filename().string();
            if (ImGui::Selectable(text.c_str())) {
                snprintf(name, sizeof name, "%s", text.c_str());
                if (!save) {
                    result = f.path().string();
                    open = false;
                    ImGui::CloseCurrentPopup();
                }
            }
        }
        if (files.empty()) ImGui::TextDisabled("No worlds yet.");
        ImGui::EndChild();
        ImGui::SetNextItemWidth(-120 * ui::unit());
        ImGui::InputText("##name", name, sizeof name);
        ImGui::SameLine();
        if (ImGui::Button(save ? "Save" : "Open", {-1, 0})) {
            result = (fs::path(worldFolder()) / name).string();
            open = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    } else
        open = false;
    return result;
}
} // namespace qc
