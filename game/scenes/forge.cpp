// The scene "Forge": the player selects elements and a mass, and an object forms.
#include "game/scene.h"
#include "engine/spaces/forge.h"

namespace qc {
class ForgeScene : public SceneOf<ForgeSpace> {
public:
    using SceneOf::SceneOf;

    // The player can bring a planet from the scene "Planet formation".
    void update(double dt) override {
        if (app.toForge) load(*app.toForge);
        app.toForge.reset();
        ForgeSpace::update(dt);
    }

    // Results, sliders for the elements, layers, and the burning of a star core.
    void panel() override {
        ui::title(obj.kind.c_str());
        ui::note(obj.phase.c_str());
        double M = obj.mass;
        const CustomBody made = forged();
        const bool planet = !made.shines() && !made.hole();
        ui::row("Mass", "%s kg", number(M).c_str());
        if (M > .01 * k::Msun)
            ui::row("", "%.4g Suns", M / k::Msun);
        else
            ui::row("", "%s Earths", number(M / k::Mearth).c_str());
        ui::row("Radius", "%s km", number(obj.radius / 1000).c_str());
        ui::row("Mean density", "%s kg/m\u00b3", number(obj.rho).c_str());
        ui::row("Temperature", "%s K",
                number(planet ? groundTemperature(1 / (au * au)) : obj.temperature).c_str());
        ui::row("Surface gravity", "%s m/s\u00b2", number(k::G * M / obj.radius / obj.radius).c_str());
        ui::row("Escape speed", "%s km/s",
                number(std::min(k::c, std::sqrt(2 * k::G * M / obj.radius)) / 1000).c_str());
        if (!planet && obj.luminosity > 1e20)
            ui::row("Luminosity", "%s Suns", number(obj.luminosity / k::Lsun).c_str());
        ui::note(obj.detail.c_str());
        ui::title("Mass and elements", "maths-star-structure");
        if (ui::slide("Mass (kg, power of ten)", &logM, 12, 33, "10^%.2f")) dirty = true;
        for (auto &[e, f] : mix) {
            auto *el = app.atoms.bySymbol(e);
            ImGui::PushID(e.c_str());
            ImGui::SetNextItemWidth(-90 * ui::unit());
            double lo = 0, hi = 100;
            if (ImGui::SliderScalar(el->name.c_str(), ImGuiDataType_Double, &f, &lo, &hi, "%.1f"))
                dirty = true;
            ImGui::PopID();
        }
        auto &L = obj.layers;
        ui::row("Layers", "metal %.0f %%, rock %.0f %%", L.iron * 100, L.rock * 100);
        ui::row("", "water %.0f %%, gas %.0f %%", L.water * 100, L.gas * 100);
        ui::title("Start from");
        for (int i = 0; i < int(presets().size()); ++i) {
            if (i % 3) ImGui::SameLine();
            if (ImGui::Button(presets()[i].name, {92 * ui::unit(), 0})) choose(i);
        }
        if (!prof.r.empty()) {
            ui::title("Inside the object", "maths-star-structure");
            static std::vector<float> d;
            d.clear();
            int N = 120;
            size_t j = 0;
            for (int i = 0; i < N; ++i) {
                double x = prof.radius * i / N;
                while (j + 1 < prof.r.size() && prof.r[j] < x) ++j;
                d.push_back(float(prof.rho[j] / 1000));
            }
            ImGui::PlotLines("##d", d.data(), N, 0, "density (g/cm\u00b3), centre > surface", 0, FLT_MAX,
                             {-1, 70});
            ui::row("Central pressure", "%s GPa", number(prof.centralP / 1e9).c_str());
            ui::row("Central density", "%.2f g/cm\u00b3", prof.centralRho / 1000);
        }
        ui::title("Send it to the solar system");
        ImGui::SetNextItemWidth(-60 * ui::unit());
        ImGui::InputText("Name", nm, 48);
        ui::slide("Distance from the Sun (au)", &au, .02, 60, "%.2f", true, "maths-planet-structure");
        if (planet)
            ui::note("The distance gives the temperature, and the temperature decides about seas, ice and "
                     "clouds. Each name gives a different surface.");
        if (ImGui::Button("Put it in orbit", {-1, 0})) {
            app.toUniverse = made;
            app.go(SceneUniverse);
        }
        ui::note(
            "The N-body calculation includes your object. A heavy object changes the orbits of all planets.");
        ui::title("Make elements in a star core", "maths-fusion");
        ImGui::Checkbox("Burn", &burnOn);
        ImGui::SameLine();
        if (ImGui::Button("New fuel")) {
            burn = Burn{};
            hist.clear();
        }
        double T = std::log10(burn.T);
        if (ui::slide("Temperature (K, power of ten)", &T, 6.8, 9.8, "10^%.2f")) burn.T = std::pow(10, T);
        double rh = std::log10(burn.rho);
        if (ui::slide("Density (kg/m\u00b3, power of ten)", &rh, 4, 13, "10^%.2f"))
            burn.rho = std::pow(10, rh);
        ui::slide("Speed (seconds, power of ten)", &burnRate, -3, 16, "10^%.1f");
        ui::row("Time", "%s years", number(burn.time / k::year).c_str());
        burn.rates();
        int top = 0;
        for (int i = 0; i < 8; ++i)
            if (burn.power[i] > burn.power[top]) top = i;
        ui::row("Main reaction", "%s", Burn::reactionName(top));
        ui::row("Power", "%s W/kg", number(burn.power[top]).c_str());
        static const ImVec4 bc[] = {{.5f, .7f, 1, 1},   {1, .9f, .4f, 1},   {.5f, .5f, .5f, 1},
                                    {1, .35f, .3f, 1},  {1, .5f, .9f, 1},   {.4f, .9f, .5f, 1},
                                    {.8f, .7f, .5f, 1}, {.8f, .45f, .2f, 1}};
        for (int i = 0; i < 8; ++i) {
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, bc[i]);
            char b[32];
            snprintf(b, 32, "%s  %.2f %%", Burn::speciesName(i), burn.x[i] * 100);
            ImGui::ProgressBar(float(burn.x[i]), {-1, 17}, b);
            ImGui::PopStyleColor();
        }
        if (ImGui::Button("Use these elements above", {-1, 0})) {
            mix = {{"H", burn.x[0] * 100},
                   {"He", burn.x[1] * 100},
                   {"C", burn.x[2] * 100},
                   {"O", burn.x[3] * 100},
                   {"Mg", (burn.x[4] + burn.x[5]) * 100},
                   {"Si", burn.x[6] * 100},
                   {"Fe", burn.x[7] * 100}};
            dirty = true;
        }
    }

    void overlayNote() override {
        if (app.ov.magnetic)
            ui::note("Magnetic: a dipole field. Liquid metal that moves in the core makes it.");
        if (app.ov.gravity) ui::note("Gravity: see the surface gravity and the escape speed in the list.");
        if (app.ov.radiation)
            ui::note("Radiation: the power follows from the Stefan-Boltzmann law, L = "
                     "4\u03c0R\u00b2\u03c3T\u2074.");
    }
};

// Makes the scene for the main program.
ScenePtr makeForge(App &a) { return std::make_unique<ForgeScene>(a); }
} // namespace qc
