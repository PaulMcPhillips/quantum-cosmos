// The scene "Universe": the menu for the solar system, the stars and the Milky Way.
#include "game/scene.h"
#include "plates.h"
#include "engine/spaces/universe.h"
#include "engine/ui/quality.h"

namespace qc {
class UniverseScene : public SceneOf<UniverseSpace> {
public:
    using SceneOf::SceneOf;

    // The player can bring an object from the Forge.
    void update(double dt) override {
        if (app.toUniverse) toAdd = app.toUniverse;
        app.toUniverse.reset();
        UniverseSpace::update(dt);
    }

    char search[64] = "";
    char dateText[32] = "2027-08-02";
    const char *dateNote = ""; // the reason why the last typed date was not used

    // The white area of both halves of the Earth through the year. The chart starts at the point of the orbit
    // that is nearest to the Sun, and the thin lines are the starts of the seasons of the north. A click
    // moves the calendar.
    void yearChart(const SeasonMap::Shown &s) {
        const float U = ui::unit(), left = 28 * U, foot = 20 * U;
        const ImVec2 o = ImGui::GetCursorScreenPos(), size(ImGui::GetContentRegionAvail().x, 130 * U);
        const bool hit = ImGui::InvisibleButton("White area in the year", size),
                   over = ImGui::IsItemHovered();
        ImDrawList *d = ImGui::GetWindowDrawList();
        const ImU32 text = ImGui::GetColorU32(ImGuiCol_TextDisabled), grid = IM_COL32(255, 255, 255, 20),
                    paper = IM_COL32(9, 12, 20, 255),
                    ink[2] = {IM_COL32(51, 140, 237, 255), IM_COL32(231, 102, 36, 255)};
        const int n = int(s.year.size());
        auto white = [&](int half, int date) { // snow and sea ice, millions of km^2
            const WhiteAreas &a = s.year[size_t(date % n)];
            return half ? a.snowSouth + a.iceSouth : a.snowNorth + a.iceNorth;
        };
        auto at = [&](int half, double time) { // between two dates
            const double x = (time - std::floor(time)) * n;
            return glm::mix(white(half, int(x)), white(half, int(x) + 1), x - std::floor(x));
        };
        double most = 10;
        for (int i = 0; i < n; ++i) most = std::max({most, white(0, i), white(1, i)});
        double step = 10; // from one line of the grid to the next
        if (most > 40) step = 20;
        if (most > 80) step = 50;
        if (most > 160) step = 100;
        const double top = std::ceil(most / step) * step;
        // Corners of the area
        const ImVec2 low(o.x + left, o.y + size.y - foot), high(o.x + size.x, o.y + 6 * U);
        auto X = [&](double time) { return low.x + float(time) * (high.x - low.x); };
        auto Y = [&](double area) { return low.y - float(area / top) * (low.y - high.y); };
        d->AddRectFilled({low.x, o.y}, {high.x, low.y}, paper, 4 * U);
        for (double a = 0; a <= top; a += step) {
            d->AddLine({low.x, Y(a)}, {high.x, Y(a)}, grid);
            char b[16];
            snprintf(b, 16, "%.0f", a);
            d->AddText({low.x - ImGui::CalcTextSize(b).x - 5 * U, Y(a) - ImGui::GetFontSize() / 2}, text, b);
        }
        // Each season has a line at its start, and its name stands below it. One season goes over the end of
        // the chart and has two parts. Its name then stands below the longer part.
        const YearPath path(s.light);
        const char *names[] = {"spring", "summer", "autumn", "winter"};
        for (int q = 0; q < 4; ++q) {
            const double from = path.timeOf(q * k::pi / 2), to = path.timeOf((q + 1) * k::pi / 2);
            d->AddLine({X(from), low.y}, {X(from), o.y}, grid);
            double a = from, b = to;
            if (to <= from && 1 - from > to)
                b = 1; // the part at the right side of the chart
            else if (to <= from)
                a = 0; // the part at the left side
            const float wide = ImGui::CalcTextSize(names[q]).x;
            if (X(b) - X(a) > wide + 4 * U)
                d->AddText({(X(a) + X(b) - wide) / 2, low.y + 3 * U}, text, names[q]);
        }
        std::vector<ImVec2> line(size_t(n) + 1);
        for (int half = 0; half < 2; ++half) {
            for (int i = 0; i <= n; ++i) line[size_t(i)] = {X(double(i) / n), Y(white(half, i))};
            d->AddPolyline(line.data(), n + 1, ink[half], 0, 2 * U);
        }
        // The present date, with a point on each line
        d->AddLine({X(s.time), low.y}, {X(s.time), o.y}, ImGui::GetColorU32(ImGuiCol_Text), 1.5f * U);
        for (int half = 0; half < 2; ++half) {
            const ImVec2 q(X(s.time), Y(at(half, s.time)));
            d->AddCircleFilled(q, 6 * U, paper);
            d->AddCircleFilled(q, 4 * U, ink[half]);
        }
        if (over) {
            const double time =
                std::clamp((ImGui::GetIO().MousePos.x - low.x) / (high.x - low.x), 0.f, .999f);
            // A whole number of days, thus the time of the day stays almost the same
            const double days = std::round((time - s.time) * s.light.yearSeconds / k::day),
                         date = std::clamp(jd + days, dateMin(), dateMax());
            d->AddLine({X(time), low.y}, {X(time), o.y}, text);
            ImGui::SetTooltip("%s\n%.0f million km\u00b2 of the north\n%.0f million km\u00b2 of the "
                              "south\nClick: go to this date",
                              timeText(date).substr(0, 10).c_str(), at(0, time), at(1, time));
            if (hit) seekSameSide(date);
        }
        for (int half = 0; half < 2; ++half) { // the legend
            if (half) ImGui::SameLine(0, 14 * U);
            const ImVec2 q = ImGui::GetCursorScreenPos();
            const float y = q.y + ImGui::GetTextLineHeight() / 2 + 1;
            d->AddLine({q.x, y}, {q.x + 14 * U, y}, ink[half], 2 * U);
            ImGui::Dummy({15 * U, 0});
            ImGui::SameLine(0, 4 * U);
            ImGui::TextDisabled(half ? "south" : "north");
        }
    }

    // The snow and the ice of the Earth, and the year view
    void snowPanel() {
        const float u = ui::unit();
        ui::title("Snow and ice", "maths-snow");
        ui::note("Watch one year in 45 seconds, over:");

        const struct {
            const char *name;
            double middle, pitch; // see watchYear()
        } sides[] = {{"Europe", 20, .8},
                     {"North America", -95, .8},
                     {"Asia", 100, .8},
                     {"Arctic", 0, 1.2},
                     {"Antarctica", 20, -.85}};

        for (int i = 0; i < 5; ++i) {
            if (i % 2) ImGui::SameLine();
            if (ImGui::Button(sides[i].name, {140 * u, 0})) watchYear(sides[i].middle, sides[i].pitch);
        }
        if (year.on) {
            ImGui::SameLine();
            if (ImGui::Button("End the year view", {140 * u, 0})) endYear(true);
            ui::note("The same side of the Earth stays in the light: the globe turns only once in this year, "
                     "and not 366 times. The camera goes round the Sun with it. The clouds and the Moon are "
                     "hidden.");
        }
        ImGui::Checkbox("Show snow and ice", &season.on);
        ImGui::SetItemTooltip("Off: the ground looks the same in all seasons");
        const SeasonMap::Shown &s = season.shown();
        if (tect.on)
            ui::note("The snow follows the calendar, but the plates have a clock of their own.");
        else if (engine.wall - s.wall > .5)
            ui::note("The snow follows the date. Go nearer to the Earth to see it.");
        else if (season.lacksData() || (!s.maps && engine.r.textures.idle()))
            ui::note("There is no snow, because its maps are not here. They come with the map pack: see the "
                     "README file in the folder of the program.");
        else if (!s.ready)
            ui::note("The model works out the snow of one year...");
        else {
            const double turn = s.light.season / (2 * k::pi),
                         below = std::asin(std::sin(s.light.tilt) * std::sin(s.light.season));
            const char *names[] = {"spring", "summer", "autumn", "winter"};
            const int quarter = int((turn - std::floor(turn)) * 4) % 4;
            if (engine.ov.plates && (engine.ov.plateColours || engine.ov.seaFloor))
                ui::note("The colours of the plates or of the sea floor cover the snow now.");
            if (s.tooFast)
                ui::row("Season", "too fast to show");
            else if (s.light.tilt < .02)
                ui::row("Season", "none, the axis is upright");
            else
                ui::row("Season", "%s (south: %s)", names[quarter], names[(quarter + 2) % 4]);
            if (!s.tooFast) {
                ui::row("Sun overhead at", "%.1f\u00b0 %s", std::fabs(below) * 180 / k::pi,
                        below < 0 ? "south" : "north");
                ui::row("Light by distance", "%+.1f %%", (s.light.light - 1) * 100);
            }
            // A star from the Forge warms the Earth too. The seasons still belong to the star that the Earth
            // goes round.
            if (const double more = s.light.others / (s.light.flux - s.light.others); more > .005)
                ui::row("Light of other stars", "%+.0f %%", more * 100);
            ui::row("Snow, north", "%.1f million km\u00b2", s.area.snowNorth);
            ui::row("Snow, south", "%.1f million km\u00b2", s.area.snowSouth);
            ui::row("Sea ice, north", "%.1f million km\u00b2", s.area.iceNorth);
            ui::row("Sea ice, south", "%.1f million km\u00b2", s.area.iceSouth);
            if (s.tooFast)
                ui::note("The clock makes more than one year in a second. The snow of whole continents would "
                         "flash. Thus the picture shows one fixed state: snow where it lies for more than "
                         "six months. The numbers are the mean of the year.");
            ImGui::Dummy({0, 2 * u});
            ui::note("White area in one year, millions of km\u00b2:");
            yearChart(s);
            ui::note("The axis of the Earth always points to the same stars. Thus the north leans to the Sun "
                     "in June and away from it in December, and this makes the seasons. The distance does "
                     "little: the Earth is nearest to the Sun in January.");
        }
    }

    // The flat Earth: the button, and the story of its fall
    void flatPanel() {
        const float u = ui::unit();
        if (!flat.on) {
            if (ImGui::Button("Flat Earth", {-1, 30 * u})) flatten();
            ImGui::SetItemTooltip("Makes the Earth a flat disc of rock with a wall of ice at its edge.\n"
                                  "Then you can let the laws of physics work on it.");
            return;
        }
        ui::title("Flat Earth", "maths-flat-earth");
        if (ImGui::Button("Make the Earth round again", {-1, 0})) {
            roundAgain();
            return;
        }
        // These numbers need some milliseconds, and they never change.
        static const FlatEarth disc;
        static const FlatEarth::Pull middle = disc.pull(0), edge = disc.pull(disc.radius * .97);
        static const double stress = disc.stress();
        static const FlatEarth::Sea sea = disc.sea();
        if (!flat.falling) {
            ui::note(
                "The same rock and iron as in the real Earth, but as a disc. Nothing in nature makes this "
                "shape. Something unknown holds the disc now. Take it away, and see what gravity does.");
            if (ImGui::Button("Let gravity act", {-1, 30 * u})) release();
            if (ImGui::Checkbox("The disc turns once a day", &flat.turns)) flat.fall.reset();
            ImGui::SetItemTooltip("Off: the disc does not turn. Its fall then ends in another way");
            if (!flat.fall) { // the other disc needs its own calculation
                FlatEarth other;
                if (!flat.turns) other.dayHours = 0;
                flat.fall = std::make_unique<LiveFall>(other);
                flat.picture->forget();
            }
            const char *views[] = {"Whole disc", "Ice wall", "From the side"};
            for (int i = 0; i < 3; ++i) {
                if (i) ImGui::SameLine();
                if (ImGui::Button(views[i], {92 * u, 0})) flatView(i);
            }
            ui::row("Size", "%s km wide", number(disc.radius * 2).c_str());
            ui::row("Thickness", "%s km", number(disc.thickness()).c_str());
            ui::row("Ice wall", "%.0f km high", disc.wallHeight);
            ui::row("Weight, middle", "%.0f %%", 100 * middle.down / 9.81);
            ui::row("Weight, edge", "%.0f %%", 100 * std::hypot(edge.down, edge.inward) / 9.81);
            ui::row("Slope, edge", "%.0f\u00b0", std::atan2(edge.inward, edge.down) * 180 / k::pi);
            ui::row("Needs inside", "%.0f GPa", stress / 1e9);
            ui::row("Rock can hold", "%.1f GPa", kRockStrength / 1e9);
            ui::note(
                ("You would weigh only a fifth, because the disc is thin. Gravity pulls to the middle of the "
                 "disc and not straight down. Thus a walk to the edge is a walk up a steeper and steeper "
                 "hill. The seas would run to the North Pole and make a hill of water there, " +
                 number(sea.height, 3) + " km high and " + number(sea.radius * 2, 3) +
                 " km wide. No wall of ice is necessary: no water ever comes near the edge.")
                    .c_str());
            if (flat.before > 0)
                ui::note(
                    "The calendar went to June. The axis leans by 23\u00b0, thus the Sun shines on the map "
                    "only from March to September. In the other months it shines on the underside.");
            return;
        }
        if (ImGui::Button("Hold the disc again", {140 * u, 0})) {
            holdAgain();
            return;
        }
        ImGui::SameLine();
        if (ImGui::Button("Fall again", {140 * u, 0})) {
            flat.time = 0;
            playing = true;
        }
        const DiscFrame &f = flat.picture->now();
        // What happens now, in words. The limits come from the results of the calculation.
        const double shape = f.height / std::max(f.width, 1.);
        const char *now;
        if (flat.time < .5)
            now = "The disc falls together. Each stone falls to the middle, and the edge falls fastest.";
        else if (flat.time < 1.15 && shape < .8)
            now =
                "The edge pushes the rock before it into a thick ring. The ring runs to the middle with some "
                "kilometres in each second.";
        else if (shape > 1.25)
            now =
                "All sides of the ring meet in the middle. The rock cannot go on, thus it shoots up and down "
                "along the axis.";
        else if (flat.time < 4)
            now = "The matter falls back and swings. Each swing makes a shock wave, and the shock waves melt "
                  "the rock.";
        else if (flat.turns)
            now = "A planet again: a ball of lava with an iron core. It is flat at the poles, because it now "
                  "turns very fast, as a skater who pulls in the arms.";
        else
            now = "A planet again: a ball of lava with an iron core.";
        ui::note(now);
        ui::row("Width", "%s km", number(f.width, 3).c_str());
        ui::row("Height", "%s km", number(f.height, 3).c_str());
        ui::row("Mean temperature", "%s K", number(f.warm, 2).c_str());
        ui::row("Molten", "%.0f %%", f.molten * 100);
        ui::row("Rock as vapour", "%.0f %%", f.vapour * 100);
        ui::row("Fastest matter", "%.1f km/s", f.fastest);
        ui::row("Lost into space", "%.1f %%", f.lost * 100);
        if (f.dayHours > 0 && f.dayHours < 100) ui::row("One turn", "%.1f hours", f.dayHours);
        // All the energy of the sunlight that the Earth gets: 1.74e17 W
        ui::row("Heat from the fall", "%s years of sunlight",
                number(f.heatMade / 1.74e17 / k::year, 2).c_str());
        if (flat.time > 4) {
            // The top of the vapour shines with about 2300 K, and only this light takes the heat away
            const double area = 4 * k::pi * std::pow(std::cbrt(f.width * f.width * f.height) * 500, 2),
                         years = f.heatMade * .7 / (area * k::sigmaSB * std::pow(2300, 4)) / k::year;
            ui::note(("The vapour of the rock shines with 2300 K. Even so, the heat needs about " +
                      number(years, 1) +
                      " years to go away. Then the lava gets a crust, and steam becomes rain and new seas. "
                      "Nothing of the old Earth is left, but its shape is the old one: a ball.")
                         .c_str());
        }
        if (flat.fall->ready() < LiveFall::kEnd)
            ui::note(("The calculation is at " + number(flat.fall->ready() / 3600, 2) + " of " +
                      number(LiveFall::kEnd / 3600) + " hours.")
                         .c_str());
    }

    int zoomIn() const override { return SceneWorm; }

    bool hasPlates() const override { return true; }

    // The date and the special events
    void datePanel() {
        const float u = ui::unit();
        if (clock == Calendar) {
            ui::title("Date", "maths-ephemeris");
            ImGui::SetNextItemWidth(130 * u);
            bool go = ImGui::InputText("##Date", dateText, 32, ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SetItemTooltip("Year, month and day. You can add a time: 2027-08-02 10:07");
            ImGui::SameLine();
            go |= ImGui::Button("Go to date");
            if (double t; go) {
                dateNote = "";
                if (!readDate(dateText, t))
                    dateNote = "This date does not exist. Write it in this form: 2027-08-02";
                else if (t < lo || t > hi)
                    dateNote = "The calculation covers the years 1800 to 2200.";
                else if (t < dateMin() || t > dateMax())
                    dateNote = "The calculation does not go to this date. See the text below.";
                else {
                    endYear(); // the globe must show the real side of this date
                    seek(t);
                }
            }
            if (*dateNote) ui::note(dateNote);
            if (dateMin() > lo + 1 || dateMax() < hi - 1)
                ui::note("Two objects are very near to each other. The calculation then needs very short "
                         "steps, thus the time slider has a smaller range.");
            if (ImGui::BeginCombo("##Special events", "Special events")) {
                // The name, the date in Universal Time, the object in the centre and its distance in km. Some
                // events start with a running clock.
                struct {
                    const char *n;
                    int y, m;
                    double d;
                    const char *f;
                    double dist;
                    bool run = false;
                } ev[] = {{"Solar eclipse, 2 August 2027", 2027, 8, 2.4215, "Earth", 26000},
                          {"Solar eclipse, 12 August 2026", 2026, 8, 12.74, "Earth", 26000},
                          {"Halley's comet, 1986", 1986, 2, 20, "1P/Halley", 6e7},
                          {"Halley's comet, 2061", 2061, 8, 5, "1P/Halley", 6e7},
                          {"Comet Hale-Bopp, 1997", 1997, 4, 1, "C/1995 O1", 1e8},
                          {"Planets on one side, 10 March 1982", 1982, 3, 10, "Sun", 1.2e10},
                          {"Apollo 11 on the Moon, 1969", 1969, 7, 20.845, "Moon", 9000},
                          {"Apophis near miss, 13 April 2029", 2029, 4, 13.78, "Earth", 150000, true}};

                for (auto &e : ev) {
                    // The scene of the Earth alone has no other planets and no comets
                    if (alone && std::string(e.f) != "Earth" && std::string(e.f) != "Moon") continue;
                    if (ImGui::Selectable(e.n)) {
                        endYear();
                        roundAgain();
                        jd = julianDate(e.y, e.m, e.d);
                        playing = e.run;
                        // This event has its own slow clock, thus the zoom must not set the speed
                        if (e.run) {
                            rate = .015;
                            followZoom = false;
                        }
                        focusByName(e.f);
                        cam.wantDist = e.dist;
                        dvec3 s = R[0] - position(focus);
                        if (focus.index || focus.kind)
                            cam.yaw = std::atan2(s.y, s.x) + (focus.kind == KComet ? 1.4 : .3);
                        if (jd == landingDate) {
                            // The Sun is low above the landing place. The camera is a little to its light
                            // side.
                            dvec3 d = landingPlace();
                            cam.yaw = std::atan2(d.y, d.x) + .35;
                            cam.pitch = std::asin(d.z);
                        }
                        snprintf(dateText, sizeof dateText, "%04d-%02d-%02d", e.y, e.m, int(e.d));
                    }
                }
                ImGui::EndCombo();
            }
        }
    }

    // The button that hides the clouds, the storms and the haze. The snow and the sea ice stay, because they
    // lie on the ground.
    void weatherButton() {
        if (ImGui::Button(showClouds ? "Hide the weather" : "Show the weather", {-1, 0}))
            showClouds = !showClouds;
        ImGui::SetItemTooltip("Hides the clouds, the storms and the haze, thus you see the ground.\n"
                              "Without the weather, the program also has less work.");
    }

    // The weather: what it does now, and what changes it
    void airPanel() {
        const float u = ui::unit();
        // ---- The air of the planets
        //
        // The weather exists only for a body that is large enough on the screen, thus the panel says so
        // when none runs. Every number starts at the real value of the real planet; moving one asks a
        // question of the kind "what if the Earth turned twice as fast?"
        ImGui::Dummy({0, 6 * u});
        ui::heading("Weather");
        const WeatherMaps::Shown now = weather.shown();
        if (!showClouds)
            ui::note("No weather runs, because the switch \"Clouds and haze\" is off.");
        else if (year.on)
            ui::note("No weather runs, because the year view hides the clouds.");
        else if (now.name.empty())
            ui::note("Go nearer to a planet with air to see its weather. Far away the planet shows a still "
                     "map of its cloud, which costs almost no work. Venus and Titan show only haze.");
        else if (!now.ready)
            ui::note("The model builds the first 17 days of weather. This takes 3 to 5 seconds, and about "
                     "three times as long for a small planet.");
        else {
            const WeatherReport &w = now.report;
            // The program puts "own: " before the name of an object that the player made.
            const std::string name = now.name.rfind("own: ", 0) == 0 ? now.name.substr(5) : now.name;
            ui::row("Planet", "%s, %d x %d pixels", name.c_str(), now.width, now.height);
            ui::row("Jet stream", "%.0f m/s", w.wind);
            if (!now.banded) {
                ui::row("White cloud", "%.0f %% (mean brightness)", w.white * 100);
                ui::row("Storms", "%d lows, %d hurricanes", w.lows, w.hurricanes);
                ui::row("Rain", "%.1f mm in one day", w.rain);
                ui::row("Lightning", "%.0f flashes in one minute", w.flashes);
                ui::row("Water in the air", "%.0f kg on 1 m\u00b2", w.vapour);
                ui::row("Ground", "%.1f K", w.ground);
            }
        }
        auto &t = weather.tweak;
        ui::slide("Sunlight (1 = real)", &t.light, .2, 3, "%.2f", true);
        // The handle shows the real tilt of this planet until the user moves it. Far from a planet no weather
        // runs, but the snow of the Earth shows also from there.
        const double real = !now.name.empty() ? now.tilt : focus.kind == KBody ? tiltOf(focus.index) : 0;
        if (double tilt = t.tilt < 0 ? std::min(real, 90.) : t.tilt;
            ui::slide("Tilt of the axis", &tilt, 0, 90, "%.0f\u00b0"))
            t.tilt = tilt;
        ui::slide("Warmer or colder (K)", &t.warmth, -40, 40, "%+.0f");
        ui::slide("Equator minus pole", &t.poleDrop, 0, 3, "%.2f");
        ui::slide("Water on the ground", &t.water, 0, 1.4, "%.2f");
        ui::slide("Thickness of the air", &t.thickness, .1, 6, "%.2f", true);
        ui::slide("Speed of rotation", &t.spin, 0, 8, "%.2f");
        ui::slide("Speed of the weather", &t.pace, 0, 40, "%.1f", true);
        if (weather.tweaked() && ImGui::Button("Back to the real planet")) weather.resetTweak();
        ui::note("The light of the star and the tilt of the axis make the climate and the seasons. The "
                 "difference between equator and pole drives the jet stream, and the storms grow out of it. "
                 "After a change the model needs 3 to 5 seconds for a new weather. The snow and the ice of "
                 "the Earth follow after about three seconds. The globe on the screen keeps its own axis and "
                 "its own light.");
    }

    // The menu on the right side.
    void panel() override {
        const float u = ui::unit();
        ui::title(focusName(focus).c_str());
        const std::string name = key(focus);
        auto *b = infoFor(name);
        if (!deep && b && b->airDensity > 0) weatherButton();
        if (name == "Earth" && !deep && host[3] < 0) flatPanel();
        if (b && !(name == "Earth" && flat.on)) {
            ui::note(b->fact);
            ui::row("Type", "%s", b->type);
            ui::row("Radius", "%s km", number(b->radius).c_str());
            ui::row("Temperature", "%.0f K", b->tempK);
            if (b->fieldT > 0) ui::row("Magnetic field", "%.3g \u00b5T", b->fieldT * 1e6);
            if (b->wRate) ui::row("Day (rotation)", "%.2f hours", 8640 / std::abs(b->wRate));
        }
        if (focus.kind == KBody && own(focus.index)) { // an object from the Forge
            const CustomBody &c = *own(focus.index);
            bool planet = !c.shines() && !c.hole();
            ui::row("Type", "%s", c.kind.c_str());
            ui::row("Radius", "%s km", number(c.radiusKm).c_str());
            if (!c.hole())
                ui::row("Temperature", "%.0f K",
                        planet ? groundTemperature(skyAt(position(focus)).light) : c.temperature);
        }
        if (focus.kind == KBody) ui::row("Mass", "%s kg", number(gms[focus.index] * 1e9 / k::G).c_str());
        if (focus.kind == KMoon) {
            const Moon &m = moons[focus.index];
            if (m.escapes())
                ui::row("Orbit", "leaves %s", m.parent.c_str());
            else
                ui::row("Orbit", "%.4f days", 2 * k::pi / m.n / 86400);
        }
        if (focus.kind < KStar && !(focus.kind == KBody && focus.index == centre())) {
            double d = glm::distance(position(focus), R[0]);
            ui::row(("From " + the(bodies[centre()].name)).c_str(), "%.4f au", d / k::au_km);
            // The Sun gives 1361 W/m2 at the distance of the Earth
            ui::row("Sunlight", "%s W/m\u00b2", number(1361 * skyAt(position(focus)).light).c_str());
            double e = glm::distance(position(focus), R[3]);
            if (host[3] < 0 && e > 1000) {
                double light = e / k::c_km; // seconds
                ui::row("From the Earth", "%s km", number(e).c_str());
                if (light < 60)
                    ui::row("Light time", "%.2f s", light);
                else
                    ui::row("Light time", "%.1f min", light / 60);
            }
            if (focus.kind == KBody) ui::row("Orbit speed", "%.2f km/s", glm::length(V[focus.index] - V[0]));
        }
        if (focus.kind == KStar) {
            auto &s = sky.stars[focus.index];
            ui::row("Distance", "%.2f light years", glm::length(s.pos) * 3.26156);
            ui::row("Temperature", "%.0f K", colourTemperature(s.bv));
            ui::row("Luminosity", "%s Suns", number(std::pow(10, (4.83 - s.absMag) / 2.5)).c_str());
        }
        if (deep) {
            ui::row("Speed of the Sun", "%.0f km/s", gal.circularVelocity(8.178));
            ui::row("Galactic year", "%.0f million years", 2 * k::pi / gal.omega(8.178) * 1000);
        }
        // What fell into what. The robot reads the last line.
        std::vector<std::string> stories = past;
        for (auto &c : eph.collisions(time())) stories.push_back(story(c));
        ui::remember("Collisions", std::to_string(stories.size()));
        if (!stories.empty() && !deep) {
            ui::title("Collisions", "maths-collisions");
            for (auto &t : stories) ui::note(t.c_str());
            ui::remember("Last collision", stories.back());
        }
        if (focus.kind == KBody && !deep && !flat.on && Tectonics::world(name)) {
            if (platePanel(tect, name, rotationOf(b, -1))) playing = true;
            answerPlates();
        }
        double cd = cam.dist;
        ui::row("Camera distance", "%s",
                cd < 1e7          ? (number(cd, 4) + " km").c_str()
                : cd < 3e13 / 100 ? (number(cd / k::au_km, 4) + " au").c_str()
                                  : (number(cd / k::pc_km * 3.26156, 4) + " light years").c_str());
        ui::title("Go to");
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputTextWithHint("##Find", "Find: planet, moon, star, asteroid...", search, 64,
                                     ImGuiInputTextFlags_EnterReturnsTrue))
            focusByName(search);
        int c = 0;
        for (const char *n : {"Sun", "Mercury", "Venus", "Earth", "Moon", "Mars", "Jupiter", "Saturn",
                              "Uranus", "Neptune", "Pluto", "Ceres"}) {
            if (c++ % 4) ImGui::SameLine();
            if (ImGui::Button(n, {68 * u, 0})) focusByName(n);
        }
        if (ImGui::BeginCombo("##Moons", "Moons")) {
            for (size_t i = 0; i < moons.size(); ++i)
                if (ImGui::Selectable((moons[i].name + " (" + moons[i].parent + ")").c_str()))
                    setFocus({KMoon, int(i)});
            ImGui::EndCombo();
        }
        if (ImGui::BeginCombo("##Comets", "Comets")) {
            for (size_t i = 0; i < comets.size(); ++i)
                if (ImGui::Selectable(comets[i].name.c_str())) setFocus({KComet, int(i)});
            ImGui::EndCombo();
        }
        if (ImGui::Button("Inner planets", {140 * u, 0})) {
            setFocus({KBody, 0});
            cam.wantDist = 4.2 * k::au_km;
            cam.pitch = .7;
        }
        ImGui::SameLine();
        if (ImGui::Button("Full solar system", {140 * u, 0})) {
            setFocus({KBody, 0});
            cam.wantDist = 75 * k::au_km;
            cam.pitch = .6;
        }
        if (ImGui::Button("Near stars", {140 * u, 0})) {
            setFocus({KBody, 0});
            cam.wantDist = 12 * k::pc_km;
        }
        ImGui::SameLine();
        if (ImGui::Button("Milky Way", {140 * u, 0})) {
            setFocus({KGalaxy, 0});
            cam.pitch = .95;
        }
        datePanel();
        if (!deep && key(focus) == "Earth" && !flat.on) snowPanel();
        ui::title("Laws and masses", "maths-gravity");
        newLaws |= ui::slide("Strength of gravity (1 = real)", &grav.gScale, .1, 3, "%.2f");
        ImGui::BeginDisabled(host[0] >= 0); // a different object swallowed the Sun
        newLaws |= ui::slide("Mass of the Sun (1 = real)", &sunMass, .1, 5, "%.2f");
        ImGui::EndDisabled();
        newLaws |= ImGui::Checkbox("General relativity", &grav.relativity);
        for (int i = 0; i < int(custom.size()); ++i) {
            ImGui::PushID(i);
            if (ImGui::Button(custom[i].name.c_str())) setFocus({KBody, known + i});
            ImGui::SameLine();
            if (ImGui::Button("Remove")) toRemove = i;
            ImGui::PopID();
        }
        if (ImGui::Button("Real solar system again", {-1, 0})) backToReality();
        ui::note("Make your own object in the Forge and put it in orbit here.");
        ui::title("View");
        ImGui::Checkbox("Asteroids", &showAst);
        ImGui::SameLine();
        ImGui::Checkbox("Comets", &showComets);
        ImGui::SameLine();
        ImGui::Checkbox("Star names", &starNames);
        ui::slide("Star brightness", &starBright, .05, 10, "%.2f", true);
        ui::slide("Size of planets (1 = real)", &sizeBoost, 1, 1500, "%.0f", true);
        ui::slide("Light on the night side", &fillLight, 0, .3, "%.2f");
        ImGui::Checkbox("Clouds and haze", &showClouds);
        ImGui::SetItemTooltip("Switch it off to see the ground of Venus and Titan (radar and infrared maps)");
        ImGui::Checkbox("Glow of the Milky Way", &showGalaxy);
        ui::slide("Milky Way brightness", &galBright, .1, 5, "%.2f", true);
        ui::slide("Spiral arms", &arms, 0, 1, "%.2f");
        if (deep) {
            bool q = ui::slide("Mass of the dark halo (1 = real)", &gal.halo, 0, 3, "%.2f");
            q |= ui::slide("Mass of the disc (1 = real)", &gal.disc, 0, 3, "%.2f");
            if (q) buildGalaxy();
            static std::vector<float> f;
            f.clear();
            for (int i = 1; i <= 90; ++i) f.push_back(float(gal.circularVelocity(i * .2)));
            ImGui::PlotLines("##rc", f.data(), int(f.size()), 0, "orbit speed (km/s), 0 to 18 kpc", 0, 400,
                             {-1, 80});
            ui::note("Without the dark halo, the outer stars move more slowly. The measured curve is flat. "
                     "This is evidence for dark matter.");
        }

        airPanel();

        // ---- How much work the pictures are worth
        ImGui::Dummy({0, 6 * u});
        ui::qualityPanel(app.quality, app.quality.seen);
    }

    // Text that explains the overlays that are on.
    void overlayNote() override {
        if (app.ov.gravity)
            ui::note(
                deep ? "Gravity: the net is the potential of the galaxy."
                     : "Gravity: a deeper net shows a stronger gravitational potential. L1 to L5 are the "
                       "Lagrange points. The yellow circle is the Hill sphere: moons can stay inside it.");
        if (app.ov.magnetic)
            ui::note(deep ? "Magnetic: the field of the galaxy follows the spiral arms."
                          : "Magnetic: dipole field lines of the planet, which the solar wind bends. In a "
                            "wide view: the spiral field of the Sun.");
        // The bubble appears when the camera is at least 25 au away. See UniverseSpace::overlays().
        if (app.ov.magnetic && !deep && space().cam.dist > 25 * k::au_km)
            ui::note("Heliosphere: the wind of the Sun blows a bubble into the gas between the stars. The "
                     "orange surface is the termination shock, where the wind becomes slower than sound. "
                     "The blue surface is the heliopause, the border of the bubble. The gas outside comes "
                     "from the left side and gives the bubble a nose and a tail. Voyager 1 crossed the two "
                     "borders at 94 au and 121.6 au.");
        if (app.ov.radiation)
            ui::note("Radiation: the solar wind and, near planets with a strong field, the radiation belts. "
                     "In a wide view: the habitable zone and the snow line.");
        if (app.ov.plates && !deep) {
            ui::note(
                "Plates: yellow = a ridge, where new sea floor grows. Red = a trench, where one plate sinks. "
                "The teeth point to the plate on top. Violet = two continents collide. Light blue = the "
                "plates slide past each other. Arrows: speed.");
            if (clock == Calendar)
                ui::note(
                    "Orange triangles = volcanoes. Dots = earthquakes since 1900: red = near the surface, "
                    "yellow = 70 to 300 km deep, blue = deeper.");
        }
    }
};

// The scene "Planet Earth": the same simulation of the Earth, but nothing else of the universe. The menu
// holds only the tools for the Earth, and the computer has its whole power for them.
class EarthScene : public UniverseScene {
public:
    explicit EarthScene(App &a) : UniverseScene(a) { alone = true; }

    const char *name() const override { return "Planet Earth"; }

    const char *scale() const override { return "10\u2076 - 10\u2079 m"; }

    // An object from the Forge goes to the scene "Universe", thus this scene does not take it.
    void update(double dt) override { UniverseSpace::update(dt); }

    int zoomIn() const override { return -1; } // this scene stands beside the chain of the scales

    void panel() override {
        const float u = ui::unit();
        ui::title(focusName(focus).c_str());
        const std::string name = key(focus);
        const bool earth = name == "Earth";
        for (const char *n : {"Earth", "Moon"}) { // what the camera looks at
            if (n[0] == 'M') ImGui::SameLine();
            if (ImGui::Button(n, {140 * u, 0})) focusByName(n);
        }
        weatherButton();
        if (earth && host[3] < 0) flatPanel();
        if (const BodyInfo *b = infoFor(name); b && !(earth && flat.on)) {
            ui::note(b->fact);
            ui::row("Radius", "%s km", number(b->radius).c_str());
            ui::row("Temperature", "%.0f K", b->tempK);
            if (b->wRate) ui::row("Day (rotation)", "%.2f hours", 8640 / std::abs(b->wRate));
        }
        if (focus.kind == KBody) {
            ui::row("From the Sun", "%.4f au", glm::distance(position(focus), R[0]) / k::au_km);
            if (focus.index != 3 && host[3] < 0)
                ui::row("From the Earth", "%s km", number(glm::distance(position(focus), R[3])).c_str());
        }
        ui::row("Camera distance", "%s km", number(cam.dist, 4).c_str());
        if (focus.kind == KBody && !flat.on && Tectonics::world(name)) {
            if (platePanel(tect, name, rotationOf(infoFor(name), -1))) playing = true;
            answerPlates();
        }
        datePanel();
        if (earth && !flat.on) snowPanel();
        if (!flat.on) airPanel(); // the disc has only a still picture of its clouds
        ui::title("View");
        ui::slide("Star brightness", &starBright, .05, 10, "%.2f", true);
        ui::slide("Light on the night side", &fillLight, 0, .3, "%.2f");
        if (ImGui::Button("Start again", {-1, 0})) backToReality();
        ImGui::Dummy({0, 6 * u});
        ui::qualityPanel(app.quality, app.quality.seen);
    }
};

// Makes the scenes for the main program.
ScenePtr makeEarth(App &a) { return std::make_unique<EarthScene>(a); }

ScenePtr makeUniverse(App &a) { return std::make_unique<UniverseScene>(a); }
} // namespace qc
