// The scene "Wave": the menu for the moving wave function.
#include "game/scene.h"
#include "engine/spaces/wave.h"

namespace qc {
class WaveScene : public SceneOf<WaveSpace> {
public:
    using SceneOf::SceneOf;
    bool field = false;
    Rng rng{77}; // random numbers for measurements

    // The side panel: experiment list, parameters, measurement button and measured values.
    void panel() override {
        ui::title("Experiment", "scene-wave");
        for (int i = 0; i < Tdse::PresetCount; ++i)
            if (ImGui::Selectable(Tdse::presetName(i), preset == i)) {
                preset = i;
                start();
            }
        ui::title("Parameters", "maths-schrodinger");
        // A change of the start wave packet restarts the experiment.
        bool c = ui::slide("Momentum (\u0127 / Bohr radius)", &sim.momentum, .2, 4, "%.2f");
        c |= ui::slide("Width of the wave packet (Bohr radii)", &sim.width, 1.5, 10, "%.1f");
        if (c) start();
        if (ui::slide("Strength of the potential", &sim.height, 0, 12, "%.2f")) {
            sim.rebuildPotential();
            potDirty = true;
        }
        // The rebuild also forces new step tables, which hold the absorbing edge.
        if (ImGui::Checkbox("Absorb waves at the edge", &sim.absorb)) sim.rebuildPotential();
        ui::slide("Height of the surface", &height, .1, 4, "%.2f");
        if (app.ov.radiation)
            ui::slide("Light intensity", &light, 0, 3, "%.2f");
        else
            // When the overlay is off, keep a minimum value. Then the next switch-on has a visible effect.
            light = std::max(light, .6);
        // The measurement replaces psi with a narrow packet, thus the history starts again.
        if (ImGui::Button("Measure the position", {-1, 0})) {
            sim.measure(rng);
            dvec3 q = sim.mean();
            hits.push_back(vec2(q.x, q.y));
            begin(.6, 60, 110);
        }
        ui::note("A measurement makes the wave collapse at a random point. The chance of each point is "
                 "|\u03c8|\u00b2.");
        ui::title("Measured values", "maths-schrodinger");
        // energy() uses a Fourier transform, thus calculate the values each 15 frames only.
        static double E = 0, P = 0, R = 0;
        static int k_ = 0;
        if (k_++ % 15 == 0) {
            E = sim.energy();
            P = sim.norm();
            R = sim.probabilityRight();
        }
        // 1 hartree = 27.2114 eV.
        ui::row("Mean energy", "%.3f eV", E * 27.2114);
        ui::row("Total probability", "%.4f", P);
        ui::row("Right of the centre", "%.4f", R);
        // p^2 / 2 for a particle with the selected momentum.
        ui::row("Kinetic (classical)", "%.2f eV", sim.momentum * sim.momentum / 2 * 27.2114);
    }

    // Explains what the overlay buttons show at this scale.
    void overlayNote() override {
        if (app.ov.magnetic)
            ui::note("Magnetic: a uniform field B (59 kilotesla) bends the path of the electron wave.");
        if (app.ov.radiation)
            ui::note(
                "Radiation: an oscillating electric field pushes the electron to the left and to the right.");
        if (app.ov.gravity) ui::note("Gravity: no measurable effect at this scale.");
    }
};

// Makes the scene for the main program.
ScenePtr makeWave(App &a) { return std::make_unique<WaveScene>(a); }
} // namespace qc
