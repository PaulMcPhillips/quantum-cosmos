// The scene "Black hole": the menu for the gas, the light and the stars that fall in.
#include "game/scene.h"
#include "engine/spaces/blackhole.h"

namespace qc {
class BlackHoleScene : public SceneOf<BlackHoleSpace> {
public:
    using SceneOf::SceneOf;

    // Results and sliders for the hole, the disc and new stars.
    void panel() override {
        ui::title("Black hole", "maths-blackhole-light");
        ui::slide("Mass (Suns, power of ten)", &logM, .5, 10.5, "10^%.2f");
        double M = std::pow(10, logM) * k::Msun;
        ui::row("Event horizon", "%s km", number(rsKm()).c_str());
        ui::row("Photon sphere", "%s km", number(rsKm() * 1.5).c_str());
        ui::row("Last stable orbit", "%s km", number(rsKm() * 3).c_str());
        ui::row("Hawking temp.", "%s K", number(hawkingTemperature(M)).c_str());
        ui::row(
            "Time to evaporate", "%s years",
            number(5120 * k::pi * k::G * k::G * M * M * M / (k::hbar * std::pow(k::c, 4)) / k::year).c_str());
        ui::row("Tide at horizon", "%s g per m",
                number(std::pow(k::c, 6) / (4 * k::G * k::G * M * M) / 9.81 / 2).c_str());
        if (ImGui::Button("Sagittarius A* (our galaxy)", {-1, 0})) logM = std::log10(4.297e6);
        if (ImGui::Button("M87*", {-1, 0})) logM = std::log10(6.5e9);
        if (ImGui::Button("10 solar masses (dead star)", {-1, 0})) logM = 1;
        ui::title("Your position", "maths-relativity");
        double R = cam.dist;
        ui::row("Distance", "%.2f horizon radii", R);
        ui::row("Your clock runs at", "%.1f %%", 100 * std::sqrt(std::max(0., 1 - 1 / R)));
        ui::title("Disc of hot gas", "maths-blackhole-light");
        ui::slide("Brightness", &disc, 0, 3, "%.2f");
        ui::slide("Outer edge", &discOut, 4, 30, "%.1f");
        ui::slide("Temperature (K)", &temp, 1500, 30000, "%.0f", true);
        ui::slide("Light bending (1 = real)", &lens, 0, 1, "%.2f", false, "maths-blackhole-light");
        ui::slide("Doppler effect (1 = real)", &dopp, 0, 1, "%.2f", false, "maths-blackhole-light");
        ui::title("Send a star");
        ui::slide("Start distance", &dist, 3.2, 30, "%.1f");
        ui::slide("Speed (1 = circular orbit)", &speed, 0, 1.35, "%.2f", false, "maths-gravity");
        if (ImGui::Button("Launch", {-1, 0})) {
            add(dist, speed, std::fmod(s.time, 1.) - .5,
                blackbodyColour(4000 + std::fmod(s.time * 977, 9000)), .5);
            begin(10, s.time + 3000);
        }
        ui::row("Captured", "%d", captured);
        ui::note("An orbit below 3 horizon radii is not stable. The ellipses turn, as the orbit of Mercury "
                 "does, but by many degrees in each turn.");
    }

    void overlayNote() override {
        if (app.ov.magnetic)
            ui::note("Magnetic: field lines that the disc twists send out two jets along the axis (visual "
                     "model).");
        if (app.ov.gravity)
            ui::note("Gravity: the net is the true shape of space around the hole (Flamm's paraboloid).");
        if (app.ov.radiation)
            ui::note("Radiation: thermal light of the disc, with Doppler and gravitational shift. The "
                     "Hawking radiation is too weak to see.");
    }
};

// Makes the scene for the main program.
ScenePtr makeBlackHole(App &a) { return std::make_unique<BlackHoleScene>(a); }
} // namespace qc
