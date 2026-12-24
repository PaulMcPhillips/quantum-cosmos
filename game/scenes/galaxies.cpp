// The scene "Galaxies": the menu for the collision of galaxies.
#include "game/scene.h"
#include "engine/spaces/galaxies.h"

namespace qc {
class MergerScene : public SceneOf<GalaxySpace> {
public:
    using SceneOf::SceneOf;
    static constexpr const char *names[] = {"Milky Way and Andromeda", "One spiral galaxy",
                                            "A gas cloud makes a galaxy", "Small galaxy falls in"};

    // Start state and parameters.
    void panel() override {
        ui::title("Start state", "maths-galaxy-nbody");
        for (int i = 0; i < 4; ++i)
            if (ImGui::Selectable(names[i], i == preset)) {
                preset = i;
                start();
            }
        int q = N / 1024;
        ImGui::TextDisabled("Particles (x 1024)");
        ImGui::SetNextItemWidth(-1);
        if (ImGui::SliderInt("##n", &q, 4, 64)) {
            N = q * 1024;
            start();
        }
        ui::row("Pairs per step", "%s", number(double(N) * N).c_str());
        ui::title("Parameters", "maths-galaxy-nbody");
        if (ui::slide("Gravity (1 = real)", &gScale, 0, 3, "%.2f")) begin(40, t + 4000, 160);
        ui::slide("Softening length (kpc)", &soft, .05, 2, "%.2f", false, "maths-galaxy-nbody");
        ui::slide("Brightness", &bright, .1, 6, "%.2f", true);
        // Each particle stands for millions of stars. Several points for each particle make a sharp picture.
        ImGui::TextDisabled("Stars for each particle");
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderInt("##sub", &sub, 1, 16);
        ui::slide("Soft light", &glow, 0, 1.5, "%.2f");
        ImGui::Checkbox("Show the dark matter", &halo);
        ImGui::Checkbox("Colour = speed", &speedCol);
        ui::note("The GPU calculates the gravity between all pairs of particles. Gas pressure and new stars "
                 "are not included. 93 % of the mass is dark matter.");
        ui::note("More stars for each particle and less soft light make a sharper picture. Each particle "
                 "stands for approximately 2 million suns.");
    }

    void overlayNote() override {
        if (app.ov.gravity)
            ui::note("Gravity: the purple points are the dark matter that holds the galaxy together.");
        if (app.ov.radiation) ui::note("Radiation: the blue points are young, hot stars.");
        if (app.ov.magnetic)
            ui::note("Magnetic: galaxy fields are approximately 10\u207b\u2079 tesla. They have no effect on "
                     "the motion of stars.");
    }
};

// Makes the scene for the main program.
ScenePtr makeMerger(App &a) { return std::make_unique<MergerScene>(a); }
} // namespace qc
