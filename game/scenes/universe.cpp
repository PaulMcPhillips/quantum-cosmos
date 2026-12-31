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

    int zoomIn() const override { return SceneWorm; }

    bool hasPlates() const override { return true; }

    // The menu on the right side.
    void panel() override {
        const float u = ui::unit();
        ui::title(focusName(focus).c_str());
        const std::string name = key(focus);
        auto *b = infoFor(name);
        if (b) {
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
        if (focus.kind == KBody && !deep && Tectonics::world(name)) {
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
                else
                    seek(t);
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

                for (auto &e : ev)
                    if (ImGui::Selectable(e.n)) {
                        jd = julianDate(e.y, e.m, e.d);
                        playing = e.run;
                        if (e.run) { // this event has its own slow clock, thus the zoom must not set the speed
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
                ImGui::EndCombo();
            }
        }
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
        else if (now.name.empty())
            ui::note("Go nearer to a planet with air to see its weather. Far away the planet shows a still "
                     "map of its cloud, which costs almost no work. Venus and Titan show only haze.");
        else if (!now.ready)
            ui::note("The model builds the first 17 days of weather. This takes 3 to 5 seconds, and two "
                     "to three times as long for a small planet.");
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
        // The handle shows the real tilt of this planet until the user moves it.
        if (double tilt = t.tilt < 0 ? std::min(now.tilt, 90.) : t.tilt;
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
                 "After a change the model needs 3 to 5 seconds for a new weather. The globe on the "
                 "screen keeps its own axis and its own light.");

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

// Makes the scene for the main program.
ScenePtr makeUniverse(App &a) { return std::make_unique<UniverseScene>(a); }
} // namespace qc
