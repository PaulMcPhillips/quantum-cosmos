// The scene "Atom": the menu for the electron orbitals.
#include "game/scene.h"
#include "engine/spaces/atom.h"

namespace qc {
class AtomScene : public SceneOf<AtomSpace> {
public:
    using SceneOf::SceneOf;

    // The player can bring an element from a different scene.
    void start() override {
        if (app.forgeElement) {
            z = app.forgeElement;
            mode = z > 1; // an element heavier than hydrogen starts in the "All shells" view
            app.forgeElement = 0;
        }
        AtomSpace::start();
    }

    // A smaller scale than the atom is the nucleus.
    int zoomIn() const override { return SceneNucleus; }

    // A larger scale than the atom is the molecule.
    int zoomOut() const override { return SceneMolecules; }

    // The side panel: data of the element, the quantum numbers, the transition data and the view options.
    void panel() override {
        auto &e = app.atoms.elements[z - 1];
        char b[96];
        snprintf(b, 96, "%s (%s)", e.name.c_str(), e.symbol.c_str());
        ui::title(b);
        if (ui::slideI("Atomic number Z", &z, 1, 118)) dirty = true;
        ui::row("Electrons", "%s", e.config.c_str());
        ui::row("Group", "%s", e.group.c_str());
        ui::row("Ionisation", "%.2f eV", e.ionisation);
        if (e.chi > 0) ui::row("Electronegativity", "%.2f", e.chi);
        if (e.density > 0) ui::row("Density", "%s g/cm\u00b3", number(e.density).c_str());
        ui::row("State at 25 \u00b0C", "%s", e.state.c_str());
        if (ImGui::RadioButton("One electron", &mode, 0)) dirty = true;
        ImGui::SameLine();
        if (ImGui::RadioButton("All shells", &mode, 1)) dirty = true, cut = true;
        // Quantum number rules: 0 <= l < n and -l <= m <= l.
        if (mode == 0) {
            ui::title("Quantum numbers", "maths-orbitals");
            static const char *s[] = {"s", "p", "d", "f", "g", "h", "i"};
            dirty |= ui::slideI("n (energy level)", &n, 1, 7);
            dirty |= ui::slideI("l (orbital shape)", &l, 0, n - 1);
            if (l) dirty |= ui::slideI("m (orientation)", &m, -l, l);
            l = std::min(l, n - 1);
            ui::row("Orbital", "%d%s, m = %d", n, s[l], std::clamp(m, -l, l));
            ui::row("Energy", "%.4f eV", levelEnergy(z, n));
            // 1 Bohr radius = 52.9177 pm.
            ui::row("Mean radius", "%.1f pm", meanRadius(n, l, z) * 52.9177);
            ui::title("Second state and transitions", "maths-orbitals");
            dirty |= ui::slideI("n of state 2", &n2, 1, 7);
            dirty |= ui::slideI("l of state 2", &l2, 0, n2 - 1);
            if (l2) dirty |= ui::slideI("m of state 2", &m2, -l2, l2);
            l2 = std::min(l2, n2 - 1);
            // Make the textures again only when state 2 appears or goes away.
            double old = mix;
            if (!drive) {
                ui::slide("Part of state 2", &mix, 0, 1, "%.2f");
                if ((old > 0) != (mix > 0)) dirty = true;
            } else
                ui::row("Part of state 2", "%.2f (light drives it)", excited());
            double dE = std::abs(levelEnergy(z, n) - levelEnergy(z, n2));
            if (dE > 0) {
                // Photon wavelength = h c / energy difference.
                double nm = k::hc_eVnm / dE;
                ui::row("Photon", "%.4g nm, %.4g eV", nm, dE);
                // Einstein A coefficient (1/s), from the higher state to the lower state. Lifetime = 1 / A.
                double A = n > n2 ? emissionRate(z, n, l, n2, l2) : emissionRate(z, n2, l2, n, l);
                if (A > 0)
                    ui::row("Lifetime", "%s s", number(1 / A).c_str());
                else
                    ui::row("Transition", "forbidden (l must change by 1)");
            }
        }
        ui::title("View");
        ui::slide("Brightness", &gain, .05, 20, "%.2f", true);
        if (mode == 0) {
            ui::slide("Solid surface level", &iso, 0, 2, "%.2f");
            ImGui::Checkbox("Colour = phase", &phase);
        }
        ImGui::Checkbox("Cut open", &cut);
        if (app.ov.magnetic) ui::slide("Magnetic field (kilotesla)", &field, 0, 200, "%.0f");
        if (drive) ui::slide("Light intensity (Rabi rate)", &rabi, .01, 3, "%.2f", true);
        if (ImGui::Button("Go into the nucleus", {-1, 0})) {
            app.forgeElement = z;
            app.go(SceneNucleus);
        }
    }

    // Explains what the overlay buttons show at the atomic scale.
    void overlayNote() override {
        if (app.ov.radiation)
            ui::note("Radiation: light with the exact transition energy moves the electron between state 1 "
                     "and state 2 (Rabi oscillation).");
        if (app.ov.magnetic)
            ui::note("Magnetic: a field along z turns the cloud around the axis (Zeeman effect, Larmor "
                     "precession). Select m \u2260 0 states with a mix.");
        if (app.ov.gravity)
            ui::note(
                "Gravity: in hydrogen it is 2\u00d710\u00b3\u2079 times weaker than the electric force.");
    }
};

// Makes the scene for the main program.
ScenePtr makeAtom(App &a) { return std::make_unique<AtomScene>(a); }
} // namespace qc
