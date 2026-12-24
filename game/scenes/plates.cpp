#include "plates.h"
#include "game/scene.h"

namespace qc {
namespace {
// The part of the menu for the Earth: clock, key moments and pictures.
void earthPanel(Tectonics &plates, bool mine, const mat3 &rotation, bool &changed) {
    Engine &engine = plates.engine;
    auto begin = [&](int number) {
        if (!plates.on) {
            plates.open("Earth", rotation);
            engine.ov.plates = changed = true;
        }
        plates.moment(number);
    };
    if (!mine) {
        ui::note(
            "The shell of the Earth has 52 plates. They move 10 to 100 mm each year, as fast as "
            "fingernails or hair grow. The geological clock goes 1000 million years back and 250 million "
            "years into the future.");
        if (ImGui::Button("Start the geological clock", {-1, 0})) begin(5);
    }
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##Go to a time", "Go to a time (million years)")) {
        auto &list = Tectonics::moments();
        for (int i = 0; i < int(list.size()); ++i) {
            char b[96];
            snprintf(b, 96, "%+.0f  %s", list[i].time, list[i].name);
            if (ImGui::Selectable(b)) begin(i);
        }
        ImGui::EndCombo();
    }
    if (mine) {
        const double t = plates.shown();
        ui::row("Period", "%s", periodName(t));
        ui::note(Tectonics::story(t));
        // Follow one city through the time
        const std::vector<std::string> cities = plates.cities();
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##Follow a city",
                              plates.follow ? cities[plates.follow - 1].c_str() : "Follow a city")) {
            if (ImGui::Selectable("None")) plates.follow = 0;
            for (int i = 0; i < int(cities.size()); ++i)
                if (ImGui::Selectable(cities[i].c_str())) plates.follow = i + 1;
            ImGui::EndCombo();
        }
        if (plates.follow) {
            const auto c = plates.city();
            if (c.exists) {
                ui::row("Latitude", "%.0f\u00b0 %s, today %.0f\u00b0 %s", std::abs(c.latitude),
                        c.latitude < 0 ? "S" : "N", std::abs(c.today), c.today < 0 ? "S" : "N");
                ui::row("Speed", "%.0f mm per year", c.speed);
            } else
                ui::note("The ground below this city does not exist at this time.");
        }
    }
    ImGui::Checkbox("Plate colours", &engine.ov.plateColours);
    ImGui::SameLine();
    ImGui::Checkbox("Age of the sea floor", &engine.ov.seaFloor);
    if (engine.ov.seaFloor)
        ui::note(
            "Red = new, yellow = 45, green = 75, blue = 180 million years old. Grey = this sea floor sank "
            "into the mantle, thus nobody knows its age.");
    if (mine)
        ImGui::Checkbox("Light from the side of the camera", &plates.sideLight);
    else {
        if (ImGui::Checkbox("Hold the globe still", &plates.still) && plates.still) plates.hold(rotation);
        ImGui::SetItemTooltip(
            "The calendar continues, but the globe does not turn. Use this for a high speed.");
        if (ImGui::Button("Earthquakes from 2004 to 2012", {-1, 0})) plates.earthquakes(rotation);
    }
}

// The part of the menu for the other rocky worlds: can their plates move?
void otherPanel(Tectonics &plates, const RockyWorld &w, bool mine, const mat3 &rotation, bool &changed) {
    static std::string last; // the values of the sliders are for this planet
    if (last != w.name) {
        last = w.name;
        plates.heat = 1;
        plates.water = w.water;
    }
    PlateBudget b = plateBudget(w.heat * plates.heat, w.surface, w.mantle, w.depth, w.gravity, plates.water);
    ui::row("Heat from inside", "%.0f mW/m\u00b2", w.heat * plates.heat * 1000);
    ui::row("Shell thickness", "%.0f km", b.plateThickness);
    ui::row("Pull / friction", "%.2f", b.ratio);
    ui::note(b.ratio > 1
                 ? "The pull of a sinking plate is larger than the friction. Thus plates can move."
                 : "The shell is too thick or too dry. The friction is larger than the pull, thus the "
                   "shell stays in one piece. Add heat or water to change this.");
    ui::slide("Heat from the inside (1 = real)", &plates.heat, 1, 15, "%.1f", true);
    ui::slide("Water in the rock (1 = Earth)", &plates.water, 0, 1, "%.2f");
    ImGui::BeginDisabled(b.ratio <= 1);
    if (ImGui::Button(mine ? "Start again" : "Start the plates", {-1, 0})) {
        plates.restart(w.name, rotation);
        plates.engine.ov.plates = changed = true;
    }
    ImGui::EndDisabled();
    ImGui::Checkbox("Plate colours", &plates.engine.ov.plateColours);
    if (mine) ImGui::Checkbox("Light from the side of the camera", &plates.sideLight);
}
} // namespace

bool platePanel(Tectonics &plates, const std::string &name, const mat3 &rotation) {
    ui::title("Plate tectonics", "maths-plates");
    if (!plates.ready()) {
        ui::note(plates.reading()
                     ? "The program reads the plate data..."
                     : "The plate data are not complete. Run: python tools/fetch_data.py tectonics");
        return false;
    }
    const bool home = name == "Earth", mine = plates.on && plates.body == name;
    bool changed = false;
    if (mine && ImGui::Button("Back to the calendar", {-1, 0})) {
        plates.on = false;
        return true;
    }
    if (home)
        earthPanel(plates, mine, rotation, changed);
    else
        otherPanel(plates, *Tectonics::world(name), mine, rotation, changed);
    if (!mine) return changed;

    // The force model
    const double t = plates.shown();
    ui::title(home ? "Future: force model" : "Force model");
    auto [a, b] = plates.future().around(std::max(t, 0.));
    if (a && (t > 0 || !home)) {
        int count = 0;
        for (auto &p : a->plates) count += p.cover > .0005f;
        ui::row("Plates", "%d", count);
        ui::row("Mean speed", "%.0f mm per year", a->speed);
        // The first frame has no value, because no time has passed yet
        ui::row("New sea floor", "%.1f km\u00b2 per year", a->time > 0 ? a->created : b->created);
        if (home) {
            ui::row("Dry land", "%.0f %% of the globe", a->dry * 100);
            ui::row("Highest area", "%.0f m", a->highest);
        }
    }
    bool again = false; // the user changed a value: calculate the film again
    ui::slide("Weight of the sinking plates (1 = real)", &plates.pull, .3, 3, "%.2f");
    again |= ImGui::IsItemDeactivatedAfterEdit();
    ui::slide("Stiffness of the mantle (1 = real)", &plates.drag, .3, 5, "%.2f", true);
    again |= ImGui::IsItemDeactivatedAfterEdit();
    again |= ImGui::Checkbox("Plates can break and join", &plates.changes);
    if (ImGui::Button("Another future", {-1, 0})) {
        ++plates.seed;
        again = true;
    }
    ImGui::SetItemTooltip(
        "Small events decide where a plate breaks. This button uses different small events.");
    if (again) plates.startFilm();
    if (t > 0) { // the last events
        auto story = plates.future().events();
        int shownEvents = 0;
        for (size_t i = story.size(); i-- > 0 && shownEvents < 5;)
            if (story[i].time <= t) {
                ImGui::TextDisabled("+%.0f", story[i].time);
                ImGui::SameLine(44 * ui::unit());
                ImGui::TextWrapped("%s", story[i].text.c_str());
                ++shownEvents;
            }
    } else if (home)
        ui::note("Move the time slider past today to see the calculated future.");
    return changed;
}
} // namespace qc
