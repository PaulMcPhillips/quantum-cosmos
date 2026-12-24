// The scene "Nucleus": the menu for the protons and neutrons.
#include "game/scene.h"
#include "engine/spaces/nucleus.h"

namespace qc {
class NucleusScene : public SceneOf<NucleusSpace> {
public:
    using SceneOf::SceneOf;

    // The player can bring an element from a different scene.
    void start() override {
        if (app.forgeElement) {
            z = app.forgeElement;
            n = app.atoms.stableNeutrons(z);
            app.forgeElement = 0;
        }
        NucleusSpace::start();
    }

    // A larger scale than the nucleus is the atom.
    int zoomOut() const override { return SceneAtom; }

    // The side panel: data of the nucleus, buttons to change it, the fusion collider and the parameters.
    void panel() override {
        int Z = sim.protons(), N = sim.neutrons();
        const auto mode = app.atoms.decayMode(Z, N);
        // Both cases have four lines. Otherwise the buttons below would jump at the moment of the contact.
        if (sim.s.flying) {
            dvec3 a, b;
            const std::string one = sim.label(0, a), two = sim.label(1, b);
            ui::title((one + " + " + two).c_str());
            ui::row("Distance", "%.1f fm", glm::distance(a, b));
            ui::row("If they touch", "%s", sim.label().c_str());
        } else {
            ui::title(sim.label().c_str());
            bool meas;
            // B is the binding energy in MeV. meas is false when the value comes from the liquid-drop
            // formula.
            double B = app.atoms.binding(Z, N, &meas);
            ui::row("Binding energy", "%.2f MeV%s", B, meas ? "" : " (estimate)");
            ui::row("  per nucleon", "%.3f MeV", Z + N ? B / (Z + N) : 0);
        }
        ui::row("Stability", "%s", mode.c_str());
        // Atomic mass = A + mass excess. The excess is in keV and 1 u = 931494.1 keV.
        auto *q = app.atoms.nuclide(Z, N);
        ui::row("Atomic mass", "%s",
                q ? (std::to_string(Z + N + q->massExcess / 931494.1) + " u").c_str() : "no data");
        if (ImGui::Button("+ proton", {138 * ui::unit(), 0})) sim.add(true);
        ImGui::SameLine();
        if (ImGui::Button("+ neutron", {138 * ui::unit(), 0})) sim.add(false);
        if (ImGui::Button("- proton", {138 * ui::unit(), 0})) sim.remove(true);
        ImGui::SameLine();
        if (ImGui::Button("- neutron", {138 * ui::unit(), 0})) sim.remove(false);
        // A stable or empty nucleus cannot decay.
        ImGui::BeginDisabled(mode == "stable" || mode == "empty");
        if (ImGui::Button("Decay now", {-1, 0})) sim.decay();
        ImGui::EndDisabled();
        ui::title("Build an element", "maths-nuclear");
        // A change of the protons also selects the most stable number of neutrons.
        bool c = ui::slideI("Protons (select the element)", &z, 1, 118);
        if (c) n = app.atoms.stableNeutrons(z);
        c |= ui::slideI("Neutrons (select the isotope)", &n, 0, 180);
        if (c) rebuild();
        ImGui::Checkbox("Show quarks", &quarks);
        if (ImGui::Button("See the electrons of this element", {-1, 0})) {
            app.forgeElement = z;
            app.go(SceneAtom);
        }
        ui::title("Fusion collider", "maths-fusion");

        for (auto &q : Nucleus::reactions())
            if (ImGui::Button(q.name, {-1, 0})) {
                tz = q.z1;
                tn = q.n1;
                pz = q.z2;
                pn = q.n2;
                energy = q.energy;
                fire();
            }
        // The Coulomb barrier is the energy that two positive nuclei need to touch.
        double bar = Nucleus::coulombBarrier(tz, tz + tn, pz, pz + pn);
        ui::slide("Collision energy (MeV)", &energy, .01, 60, "%.3g", true);
        ui::row("Coulomb barrier", "%.2f MeV", bar);
        // Below the barrier, the nuclei can still fuse by quantum tunnelling (Gamow factor).
        ui::row("Tunnel chance", "%s",
                number(Nucleus::tunnelProbability(tz, tz + tn, pz, pz + pn, energy)).c_str());
        // Q value: the lost mass as energy (E = mc^2).
        ui::row("Energy released", "%.2f MeV", app.atoms.qValue({{tz, tn}, {pz, pn}}, {{tz + pz, tn + pn}}));
        if (ImGui::Button("Fire again", {-1, 0})) fire();
        ui::title("Parameters", "maths-nuclear");
        ui::slide("Motion energy (MeV)", &sim.jitter, 0, 6, "%.2f");
        ui::slide("Damping", &sim.damping, 0, .2, "%.3f");
        // Show the last six events, the newest first.
        for (int i = int(sim.log.size()) - 1, k = 0; i >= 0 && k < 6; --i, ++k) ui::note(sim.log[i].c_str());
    }

    // Explains what the overlay buttons show at the nuclear scale.
    void overlayNote() override {
        if (app.ov.gravity)
            ui::note("Gravity: between two protons it is 10\u00b3\u2076 times weaker than the electric "
                     "force. It has no effect at this scale.");
        if (app.ov.magnetic)
            ui::note("Magnetic: the arrows are the magnetic moments of the nucleons (proton +2.793, neutron "
                     "-1.913 nuclear magnetons).");
        if (app.ov.radiation)
            ui::note("Radiation: each decay sends out particles and photons. Push \"Decay now\" on an "
                     "unstable nucleus.");
    }
};

// Makes the scene for the main program.
ScenePtr makeNucleus(App &a) { return std::make_unique<NucleusScene>(a); }
} // namespace qc
