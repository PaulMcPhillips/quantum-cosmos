// The scene "Life": the menu for the membranes and the evolution.
#include "game/scene.h"
#include "engine/spaces/membrane.h"

namespace qc {
class LifeScene : public SceneOf<MembraneSpace> {
public:
    using SceneOf::SceneOf;

    // A smaller scale than the membrane is the molecule.
    int zoomIn() const override { return SceneProteins; }

    // The next larger scene is the universe.
    int zoomOut() const override { return SceneCell; }

    // The side panel: membrane experiments and parameters, then the evolution controls and graphs.
    void panel() override {
        ui::title("Membrane", "scene-life");
        for (int i = 0; i < Membrane::presetCount; ++i)
            if (ImGui::Selectable(Membrane::presetName(i), i == preset)) {
                preset = i;
                start();
            }
        if (ui::slideI("Number of lipids", &lipids, 200, 2500)) start();
        ImGui::SetItemTooltip("For two vesicles: the number in each of them");
        // The model holds float values, but the slider needs a double.
        double q = sim.kT;
        if (ui::slide("Temperature (kT / \u03b5)", &q, .7, 1.8, "%.2f")) sim.kT = float(q);
        q = sim.wc;
        if (ui::slide("Range of the tail attraction", &q, .6, 1.9, "%.2f")) sim.wc = float(q);
        ui::note("Above approximately 1.4 the membrane evaporates. Below 0.9 it becomes a solid gel.");
        if (preset >= 2) ImGui::Checkbox("Cut open", &cut);
        ui::row("Separate groups", "%d", groups);
        ui::row("Largest group", "%d lipids", big);
        ui::row("Alignment", "%.2f", order);
        ui::title("Evolution of the genome", "maths-cell-model");
        ImGui::Checkbox("Run", &evolve);
        ImGui::SameLine();
        if (ImGui::Button("New random genomes")) evo.reset(600, uint64_t(app.wall * 1000) + 1);
        ui::slide("Copy errors per letter", &mutation, .0002, .5, "%.4f", true);
        ui::slide("Strength of selection", &evo.selection, 0, 4, "%.2f");
        ui::row("Error threshold", "%.3f", evo.errorThreshold());
        ui::row("Generation", "%.0f", evo.s.generation);
        if (!evo.s.meanFit.empty()) {
            // Draws a graph of the last 400 values. hi is the top of the y axis.
            auto plot = [&](const char *n, std::vector<float> &f, float hi) {
                int c = int(std::min<size_t>(400, f.size()));
                ImGui::TextDisabled("%s: %.2f", n, f.back());
                ImGui::PushID(n);
                ImGui::PlotLines("##p", f.data() + f.size() - c, c, 0, nullptr, 0, hi, {-1, 52});
                ImGui::PopID();
            };
            plot("Mean similarity to the best sequence", evo.s.meanFit, 1.02f);
            plot("Genetic diversity", evo.s.diversity, 1.02f);
        }
        ui::note("The population has 600 sequences of 32 letters (A U G C). Sequences with a better shape "
                 "make more copies. The best sequence is the coil in the cell. If there are too many copy "
                 "errors, the information is lost (M. Eigen, 1971).");
    }

    // Explains what the overlay buttons show at this scale.
    void overlayNote() override {
        if (app.ov.radiation)
            ui::note("Radiation: it makes 12 times more copy errors. Look at the evolution graph.");
        if (app.ov.gravity) ui::note("Gravity: heat motion is much stronger at this scale.");
        if (app.ov.magnetic) ui::note("Magnetic: no important effect on lipids.");
    }
};

// Makes the scene for the main program.
ScenePtr makeLife(App &a) { return std::make_unique<LifeScene>(a); }
} // namespace qc
