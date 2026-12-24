// The scene "Planet formation". It has two methods (see engine/physics/formation.h), and each method is one
// class:
// - DiscScene: the average growth, millions of years per minute. It shows swarms of rocks and the gas.
// - RockScene: the exact gravity between single rocks, up to 50 years per second.
#include "game/scene.h"
#include "engine/spaces/disc.h"
#include "engine/spaces/rocks.h"

namespace qc {
namespace {
// Gives a planet to the Forge: mass, distance from the star, and the elements that rock, ice and gas contain.
void examine(App &app, double massKg, double au, double ice, double gas) {
    const double rock = 1 - ice - gas;
    CustomBody b;
    b.massKg = massKg;
    b.au = au;
    b.name = "New planet";
    b.mix = {{"Fe", .32 * rock}, {"O", .30 * rock + .888 * ice}, {"Si", .17 * rock},
             {"Mg", .15 * rock}, {"H", .112 * ice + .74 * gas},  {"He", .25 * gas}};
    app.toForge = b;
    app.go(SceneForge);
}

// Two buttons to select the method. The main loop keeps both scenes and shows the selected one.
void methodButtons(App &app) {
    ui::title("Method", "maths-accretion");
    for (bool single : {false, true}) {
        if (ImGui::RadioButton(single ? "Single rocks: 50 years per second"
                                      : "Average growth: millions of years",
                               app.singleRocks == single) &&
            app.singleRocks != single) {
            app.singleRocks = single;
            app.go(SceneFormation);
        }
    }
}

// ============================================================ Method 1: millions of years

class DiscScene : public SceneOf<DiscSpace> {
public:
    using SceneOf::SceneOf;

    const char *keyHelp() const override {
        return "Click a planet: the camera follows it\nEsc: back to the star";
    }

    // The mass of all planets and their distance from the star. Both scales are logarithmic: at each line,
    // the value is 100 times (mass) or 10 times (distance) larger than at the line before.
    void diagram() {
        const float U = ui::unit(), left = 40 * U, foot = 20 * U;
        const ImVec2 o = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, 196 * U);
        ImGui::InvisibleButton("Diagram", size);
        const bool over = ImGui::IsItemHovered(), hit = ImGui::IsItemClicked();
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        ImDrawList *d = ImGui::GetWindowDrawList();
        const ImU32 text = ImGui::GetColorU32(ImGuiCol_TextDisabled), grid = IM_COL32(255, 255, 255, 20),
                    paper = IM_COL32(9, 12, 20, 255);
        const double x0 = std::log10(.05), x1 = std::log10(100.), y0 = -4.2, y1 = 4;
        auto X = [&](double au) {
            return o.x + left +
                   float((std::log10(std::clamp(au, .05, 100.)) - x0) / (x1 - x0)) * (size.x - left - 4 * U);
        };
        auto Y = [&](double m) {
            return o.y + size.y - foot -
                   float((std::clamp(std::log10(std::max(m, 1e-9)), y0, y1) - y0) / (y1 - y0)) *
                       (size.y - foot - 4 * U);
        };
        const ImVec2 low(o.x + left, o.y + size.y - foot), high(o.x + size.x, o.y);
        d->AddRectFilled({low.x, high.y}, {high.x, low.y}, paper, 4 * U);
        for (double au : {.1, 1., 10.}) {
            d->AddLine({X(au), low.y}, {X(au), high.y}, grid);
            char b[16];
            snprintf(b, 16, "%g au", au);
            d->AddText({X(au) - ImGui::CalcTextSize(b).x / 2, low.y + 3 * U}, text, b);
        }
        for (double m : {.01, 1., 100., 1e-4}) {
            d->AddLine({low.x, Y(m)}, {high.x, Y(m)}, grid);
            char b[16];
            snprintf(b, 16, m < 1e-3 ? "%.0e" : "%g", m);
            if (m >= 1e-3)
                d->AddText({low.x - ImGui::CalcTextSize(b).x - 5 * U, Y(m) - ImGui::GetFontSize() / 2}, text,
                           b);
        }
        // The mass of a planet that eats all rocks of its zone. Only gas and giant impacts can make it
        // heavier.
        ImVec2 before;
        for (int i = 0; i <= 60; ++i) {
            const double a = sim.inner * std::pow(sim.outer * .98 / sim.inner, i / 60.);
            const ImVec2 q(X(a), Y(sim.isolationMass(a)));
            if (i % 2) d->AddLine(before, q, text, 1.5f * U);
            before = q;
        }
        const char *limit = "rocks only";
        d->AddText({X(sim.outer) - ImGui::CalcTextSize(limit).x, before.y - 19 * U}, text, limit);

        // The planets of our solar system today: distance in au, mass in Earth masses
        struct Known {
            const char *name;
            double au, mass;
        };

        static const Known known[] = {{"Mercury", .387, .0553},  {"Venus", .723, .815},
                                      {"Earth", 1, 1},           {"Mars", 1.524, .107},
                                      {"Jupiter", 5.203, 317.8}, {"Saturn", 9.537, 95.2},
                                      {"Uranus", 19.19, 14.5},   {"Neptune", 30.07, 17.1}};
        std::string tip;
        float best = 14 * U;
        auto near = [&](ImVec2 q, float r) {
            const float x = std::hypot(q.x - mouse.x, q.y - mouse.y) - r;
            return over && x < best ? best = x, true : false;
        };
        for (auto &q : known) {
            const ImVec2 at(X(q.au), Y(q.mass));
            d->AddCircle(at, 4.5f * U, text, 0, 1.3f * U);
            if (near(at, 4))
                tip = std::string(q.name) + " (our solar system)\n" + massText(q.mass) + "\n" + number(q.au) +
                      " au";
        }
        uint32_t under = 0;
        for (auto &p : sim.s.planets) {
            const ImVec2 at(X(p.a), Y(p.mass()));
            const float r = float(1.7 + .72 * std::log10(std::max(1., p.mass() / 1e-4))) * U;
            d->AddCircleFilled(at, r + 1.5f * U,
                               paper); // a dark edge, thus points on top of each other stay visible
            d->AddCircleFilled(at, r, groupInk(group(p)));
            if (p.id == look) d->AddCircle(at, r + 3.5f * U, IM_COL32(255, 255, 255, 230), 0, 1.5f * U);
            if (near(at, r)) tip = summary(p) + "\nClick: the camera follows it", under = p.id;
        }
        if (over && tip.empty())
            tip = "Each point is a planet.\nThe dashed line shows the mass of a planet that has eaten all\n"
                  "rocks of its zone. Only gas and collisions can make it heavier.";
        if (over) ImGui::SetTooltip("%s", tip.c_str());
        if (hit && under) select(under);
        // The legend
        const char *names[] = {"rock", "ice", "gas giant", "our solar system"};
        for (int i = 0; i < 4; ++i) {
            if (i) ImGui::SameLine(0, 12 * U);
            const ImVec2 q = ImGui::GetCursorScreenPos();
            const ImVec2 c(q.x + 5 * U, q.y + ImGui::GetTextLineHeight() / 2 + 1);
            if (i < 3)
                d->AddCircleFilled(c, 4 * U, groupInk(i));
            else
                d->AddCircle(c, 4 * U, text, 0, 1.3f * U);
            ImGui::Dummy({11 * U, 0});
            ImGui::SameLine(0, 2 * U);
            ImGui::TextDisabled("%s", names[i]);
        }
    }

    // The heaviest planets, from the inside to the outside. A click selects a planet.
    void planetList() {
        std::vector<const Planet *> list;
        for (auto &p : sim.s.planets)
            if (p.mass() > .02) list.push_back(&p);
        std::sort(list.begin(), list.end(), [](auto *a, auto *b) { return a->mass() > b->mass(); });
        const size_t rows = 12;
        if (list.size() > rows) list.resize(rows);
        std::sort(list.begin(), list.end(), [](auto *a, auto *b) { return a->a < b->a; });
        if (!ImGui::BeginTable("planets", 3, ImGuiTableFlags_RowBg)) return;
        ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("Mass", ImGuiTableColumnFlags_WidthStretch, 1.25f);
        ImGui::TableSetupColumn("au", ImGuiTableColumnFlags_WidthStretch, .45f);
        ImGui::TableHeadersRow();
        for (auto *p : list) {
            ImGui::PushID(int(p->id));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const ImVec2 q = ImGui::GetCursorScreenPos();
            const float U = ui::unit();
            ImGui::GetWindowDrawList()->AddCircleFilled(
                {q.x + 5 * U, q.y + ImGui::GetTextLineHeight() / 2 + 1}, 4 * U, groupInk(group(*p)));
            ImGui::Indent(13 * U);
            if (ImGui::Selectable(kindOf(*p), p->id == look, ImGuiSelectableFlags_SpanAllColumns))
                select(p->id);
            ImGui::Unindent(13 * U);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(massText(p->mass()).c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", p->a);
            ImGui::PopID();
        }
        // Empty rows. The table always has the same height, thus the buttons below it do not move.
        for (size_t n = list.size(); n < rows; ++n) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted("");
        }
        ImGui::EndTable();
    }

    // The last collisions of planets
    void eventList() {
        ui::title("Last collisions", "maths-collisions");
        // An area with a fixed height and its own scroll bar. The mouse wheel still moves the complete menu.
        ImGui::BeginChild("collisions", {0, 10 * ImGui::GetTextLineHeightWithSpacing()}, 0,
                          ImGuiWindowFlags_NoScrollWithMouse);
        int n = 0;
        for (size_t i = sim.s.events.size(); i-- > 0;) {
            auto &e = sim.s.events[i];
            if (e.small < .03) continue;
            ++n;
            const std::string both = massText(e.large) + " and " + massText(e.small);
            std::string what;
            if (e.fate == Fate::Thrown)
                what = massText(e.small) + " left the system. " +
                       (e.large > 50 ? "A giant threw it out." : "A larger planet threw it out.");
            else if (e.fate == Fate::Graze)
                what = both + " touched each other and continued.";
            else {
                what = both + " became one planet.";
                if (e.moon > 1e-3) what += " The debris can become a moon with " + massText(e.moon) + ".";
            }
            ImGui::TextDisabled("%s", ageText(e.time).c_str());
            ImGui::TextWrapped("%s", what.c_str());
        }
        if (!n) ui::note("No collision of planets yet.");
        ImGui::EndChild();
    }

    // All data of the planet that the camera follows
    void selected(const Planet &p) {
        ui::title("Selected planet");
        const double m = p.mass(), year = std::sqrt(p.a * p.a * p.a / sim.starMass);
        ui::row("Kind", "%s", kindOf(p));
        ui::row("Mass", "%s", massText(m).c_str());
        ui::row("Radius", "%.2f x Earth", PlanetaryDisc::radius(p));
        ui::row("Distance", "%.2f au", p.a);
        ui::row("Year", year < 2 ? "%.0f days" : "%.1f years", year < 2 ? year * 365.25 : year);
        ui::row("Light of the star", "%.0f \u00b0C", groundTemperature(light() / (p.a * p.a)) - 273.15);
        ImGui::SetItemTooltip(
            "The temperature that a dark planet without air gets from the light of the star");
        if (const double T = heatOf(p); T > 600) ui::row("Own heat", "%.0f \u00b0C", T - 273.15);
        ui::row("Rock, ice, gas", "%.0f, %.0f, %.0f %%", 100 * p.rock / m, 100 * p.ice / m, 100 * p.gas / m);
        ui::row("Built from", "%d small planets", p.parts);
        if (p.hit > 0) ui::row("Last large hit", "%s", ageText(p.hit).c_str());
    }

    void panel() override {
        const Planet *p = planet(look);
        ui::title("Disc");
        const Phase now_ = phase();
        ui::row("Age", "%s", ageText(clock).c_str());
        ui::row("Phase", "%s", now_.name);
        ui::row("Gas left", "%.0f %%", 100 * sim.gasLeft());
        double rocks_ = 0;
        for (double m : sim.s.mass) rocks_ += m;
        ui::row("Rocks left", "%.1f Earth masses", rocks_);
        ui::row("Planets", "%d", sim.count(.05));
        ImGui::SetItemTooltip("Bodies with more than 0.05 Earth masses. Mercury has 0.055.");
        ui::row("Smaller bodies", "%d", int(sim.s.planets.size()) - sim.count(.05));
        ui::row("Each point is", "%s rocks", number(rocksPerPoint, 2).c_str());
        ImGui::SetItemTooltip(
            "The mean value. Near the star, one point is fewer rocks, because this small area\n"
            "needs more points for a good picture.");
        // The longest of the texts decides how much space this text gets. Thus the buttons below it stay at
        // their places when the phase changes.
        const float top = ImGui::GetCursorPosY(), line = ImGui::GetContentRegionAvail().x;
        float space = 0;
        for (auto &q : phases) space = std::max(space, ImGui::CalcTextSize(q.text, nullptr, false, line).y);
        ui::note(now_.text);
        if (const float rest = top + space - ImGui::GetCursorPosY(); rest > 0) ImGui::Dummy({0, rest});
        if (ImGui::Checkbox("The clock becomes faster with the age", &follow) && follow) rate = lastRate;
        ImGui::SetItemTooltip("On: 2 million years per minute at the start, and more when less happens.\n"
                              "The 4.6 billion years of our solar system then need about 4 minutes.\n"
                              "The speed slider below switches this off.");
        if (p) selected(*p);
        ui::title("Planets");
        ImGui::TextDisabled("Mass (Earth = 1) and distance from the star");
        diagram();
        planetList();
        if (ImGui::Button(look ? "Back to the star" : "Follow the largest planet", {-1, 0})) {
            uint32_t best = 0;
            double most = 0;
            for (auto &q : sim.s.planets)
                if (q.mass() > most) most = q.mass(), best = q.id;
            select(look ? 0 : best);
        }
        if (ImGui::Button(p ? "Examine this planet in the Forge" : "Examine the largest body in the Forge",
                          {-1, 0})) {
            for (auto &q : sim.s.planets)
                if (!planet(look) && (!p || q.mass() > p->mass())) p = &q;
            if (p) examine(app, p->mass() * k::Mearth, p->a, p->ice / p->mass(), p->gas / p->mass());
        }
        eventList();

        ui::title("New disc", "maths-accretion");
        const char *names[] = {"Like our Sun", "Heavy disc", "Light disc", "Red dwarf star",
                               "Moving planets"};
        const char *tips[] = {
            "The disc from which our solar system probably came, with a little more material",
            "Much more rock and ice: the gas giants are very heavy and throw other planets away",
            "Little material: many small planets and no gas giant",
            "A small star with a small disc: small planets on narrow orbits",
            "The gas moves the planets to the star. Many real systems have such \"hot Jupiters\""};
        const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2;
        for (int i = 0; i < 5; ++i) {
            if (i % 2) ImGui::SameLine();
            if (ImGui::Button(names[i], {half, 0})) choose(i);
            ImGui::SetItemTooltip("%s", tips[i]);
        }
        ImGui::SameLine();
        if (ImGui::Button("New random disc", {half, 0})) {
            ++seed;
            start();
        }
        ImGui::SetItemTooltip("The same disc with other random numbers");
        bool c = ui::slide("Rock and ice (1 = minimum for our planets)", &sim.solids, .2, 6, "%.2f", true);
        c |= ui::slide("Gas (1 = minimum for our planets)", &sim.gas, .1, 4, "%.2f", true);
        c |= ui::slide("Lifetime of the gas (million years)", &sim.lifetime, .5, 15, "%.1f", true);
        c |= ui::slide("Mass of the star (Sun = 1)", &sim.starMass, .1, 2.5, "%.2f");
        c |= ui::slide("Outer edge (au)", &sim.outer, 5, 60, "%.0f");
        c |= ui::slide("Fall of the density with distance", &sim.slope, .3, 2, "%.2f");
        ImGui::SetItemTooltip("The density of the disc is proportional to 1 / distance^x");
        c |= ui::slide("Diameter of the rocks (km)", &sim.rockSize, .2, 100, "%.1f", true);
        c |= ui::slide("Motion to the star (1 = full theory)", &sim.migration, 0, 1, "%.2f", false,
                       "maths-accretion");
        ImGui::SetItemTooltip("The gas takes energy from the orbits. The full theory of 2002 is too fast:\n"
                              "most planets would fall to the star. Research uses 0.01 to 0.1");
        c |= ImGui::Checkbox("Grazing hits", &sim.grazing);
        ImGui::SetItemTooltip("On: planets that only touch each other continue on their way.\n"
                              "Off: each hit makes one planet from two, as in older simulations");
        if (c) start();

        ui::title("Picture");
        ui::slide("Size of the planets", &show, .2, 5, "%.2f", true);
        ui::slide("Size of the rocks", &grain, .3, 4, "%.2f", true);
        ui::slide("Gas and dust", &fog, 0, 3, "%.2f");
        ui::slide("Speed of the orbits", &pace, 0, 5, "%.2f");
        if (pace > 0) ui::row("One orbit at 1 au", "%.0f s", 2 * k::pi / (spin(1) * pace));
        ui::note(
            "The growth has the correct speed, but the orbits in the picture are much slower than real "
            "ones. The planets and the rocks are larger than real ones, and the gas is more transparent.");
        methodButtons(app);
    }

    void overlayNote() override {
        if (app.ov.radiation)
            ui::note("Radiation: the colours show the temperature, from 45 K (blue) to 540 K (red). The "
                     "light of the star sets the snow line and the habitable zone.");
        if (app.ov.gravity)
            ui::note(
                "Gravity: the depth of the net shows the gravitational potential. The planets have 60 times "
                "their real weight here. The blue circles show the zone in which a planet makes other orbits "
                "unstable.");
        if (app.ov.magnetic)
            ui::note("Magnetic: the dipole field of the young star. It is so strong that it stops the gas "
                     "near the star.");
    }
};

// ============================================================ Method 2: single rocks

class RockScene : public SceneOf<RockSpace> {
public:
    using SceneOf::SceneOf;

    // The menu on the right side.
    void panel() override {
        const double ME = k::Mearth / k::Msun;
        ui::title("Disc");
        ui::row("Bodies", "%d", int(sim.s.p.size()));
        ui::row("Planets", "%d", sim.planets());
        ImGui::SetItemTooltip("Bodies with more than 0.05 Earth masses that grew from three or more bodies");
        bool c = ui::slideI("Number of bodies at the start", &count, 200, 3000);
        c |= ui::slide("Mass of the solids (Earth masses)", &sim.discMass, .5, 60, "%.1f", true);
        c |= ui::slide("Mass of the star (Sun = 1)", &sim.starMass, .1, 3, "%.2f");
        c |= ui::slide("Outer edge (au)", &sim.outer, 2, 15, "%.1f");
        if (c) start();
        if (ImGui::Button("New random disc", {-1, 0})) {
            ++seed;
            start();
        }
        ui::title("Speed-up", "maths-accretion");
        ui::slide("Collision size factor", &sim.sizeFactor, 1, 600, "%.0f", true, "maths-collisions");
        ui::note("Real planets need 10 to 100 million years to form. A larger collision size makes the same "
                 "process much faster. This method is usual in research. The value 1 is the real size.");
        ui::slide("Gas drag", &sim.gasDrag, 0, .2, "%.3f");
        ui::slide("Size of the bodies on the screen", &show, 1, 60, "%.0f", true);
        ui::title("Largest bodies");
        std::vector<int> id(sim.s.p.size());
        for (size_t i = 0; i < id.size(); ++i) id[i] = int(i);
        std::partial_sort(id.begin(), id.begin() + std::min<size_t>(8, id.size()), id.end(),
                          [&](int a, int b) { return sim.s.p[a].m > sim.s.p[b].m; });
        if (ImGui::BeginTable("p", 4, ImGuiTableFlags_RowBg)) {
            for (const char *h : {"Mass (E)", "au", "Ice", "Bodies"}) ImGui::TableSetupColumn(h);
            ImGui::TableHeadersRow();
            for (size_t i = 0; i < std::min<size_t>(8, id.size()); ++i) {
                auto &p = sim.s.p[id[i]];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%.3f", p.m / ME);
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", glm::length(p.r));
                ImGui::TableNextColumn();
                ImGui::Text("%.0f %%", p.ice * 100);
                ImGui::TableNextColumn();
                ImGui::Text("%d", p.count);
            }
            ImGui::EndTable();
        }
        if (ImGui::Button("Examine the largest body in the Forge", {-1, 0})) {
            int i = largest();
            if (i >= 0) {
                auto &p = sim.s.p[i];
                examine(app, p.m * k::Msun, glm::length(p.r), p.ice, 0);
            }
        }
        methodButtons(app);
    }

    void overlayNote() override {
        if (app.ov.radiation)
            ui::note("Radiation: the light of the star sets the snow line and the habitable zone.");
        if (app.ov.gravity)
            ui::note("Gravity: the depth of the net shows the gravitational potential. The planets are shown "
                     "with more depth.");
        if (app.ov.magnetic) ui::note("Magnetic: the dipole field of the young star.");
    }
};
} // namespace

// The main program makes the scene with this function.
ScenePtr makeFormation(App &a) {
    if (a.singleRocks) return std::make_unique<RockScene>(a);
    return std::make_unique<DiscScene>(a);
}
} // namespace qc
