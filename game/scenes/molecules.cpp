// The scene "Molecules": the menu for the box of molecules.
#include "game/scene.h"
#include "engine/spaces/molecules.h"

namespace qc {
class MoleculeScene : public SceneOf<MoleculeSpace> {
public:
    using SceneOf::SceneOf;
    char smiles[128] = "CC(=O)O"; // text of a molecule in SMILES notation (here acetic acid)
    Rng rng{123};                 // random places for new molecules
    int addZ = 6, addCount = 10;  // element and number for "Add free atoms"
    std::string msg;              // error text for a bad SMILES string
    double heat0 = 0;

    // A smaller scale than the molecule is the atom.
    int zoomIn() const override { return SceneAtom; }

    // A larger scale than the molecule is the membrane ("Life").
    int zoomOut() const override { return SceneProteins; }

    // The side panel: experiments, conditions, tools to add matter, the list of molecules and the selection.
    void panel() override {
        ui::title("Experiments", "scene-molecules");
        for (int i = 0; i < Chem::presetCount; ++i)
            if (ImGui::Selectable(Chem::presetName(i), i == preset)) {
                preset = i;
                app.ov.radiation = false;
                start();
            }
        ui::title("Conditions", "maths-md");
        // The heat bath drives the atoms towards this temperature. "Measured" comes from their speeds.
        ui::slide("Temperature (K)", &sim.temperature, 10, 6000, "%.0f", true);
        ui::row("Measured", "%.0f K", sim.kineticTemperature());
        ImGui::Checkbox("Reactions", &sim.reactions);
        ImGui::SameLine();
        ImGui::Checkbox("Heat bath", &sim.thermostat);
        // A scale factor on the activation energy of reactions. 0 removes the barrier.
        ui::slide("Reaction barrier (1 = real)", &sim.barrierScale, 0, 2, "%.2f");
        // Settings of the ultraviolet light. Photon energy = h c / wavelength.
        if (app.ov.radiation) {
            ui::slide("Light wavelength (nm)", &sim.uvWavelength, 60, 700, "%.0f");
            ui::slide("Photons per ps", &sim.uvRate, .1, 60, "%.1f", true);
            ui::row("Photon energy", "%.2f eV", k::hc_eVnm / sim.uvWavelength);
        }
        ui::title("Add matter");
        ImGui::SetNextItemWidth(-70 * ui::unit());
        ImGui::InputText("SMILES", smiles, 128);
        if (ImGui::Button("Add this molecule", {-1, 0})) {
            // SMILES is a line notation for molecules. New matter starts a new history.
            msg = sim.addSmiles(smiles, rng, 1) ? "" : "This SMILES text is not correct, or the box is full.";
            begin(100, sim.s.time + 20000);
        }
        if (!msg.empty()) ImGui::TextColored({1, .5f, .4f, 1}, "%s", msg.c_str());
        // Ready-made molecules: the name and the SMILES text.
        static const std::pair<const char *, const char *> lib[] = {
            {"Water", "O"},
            {"Oxygen", "O=O"},
            {"Carbon dioxide", "O=C=O"},
            {"Methane", "C"},
            {"Ammonia", "N"},
            {"Ethanol", "CCO"},
            {"Benzene", "C1=CC=CC=C1"},
            {"Glycine", "NCC(=O)O"},
            {"Adenine", "C1=NC2=NC=NC(=C2N1)N"},
            {"Glucose", "OCC1OC(O)C(O)C(O)C1O"},
            {"Caffeine", "CN1C=NC2=C1C(=O)N(C)C(=O)N2C"},
            {"Palmitic acid (fat)", "CCCCCCCCCCCCCCCC(=O)O"}};
        if (ImGui::BeginCombo("##Library of molecules", "Library of molecules")) {
            for (auto &[n, s] : lib)
                if (ImGui::Selectable(n)) snprintf(smiles, 128, "%s", s);
            ImGui::EndCombo();
        }
        // Atomic numbers of the elements that the list offers.
        static const int zs[] = {1, 2, 6, 7, 8, 9, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 26};
        if (ImGui::BeginCombo("Element", app.atoms.elements[addZ - 1].name.c_str())) {
            for (int q : zs)
                if (ImGui::Selectable(app.atoms.elements[q - 1].name.c_str(), q == addZ)) addZ = q;
            ImGui::EndCombo();
        }
        ImGui::SliderInt("Count", &addCount, 1, 100);
        if (ImGui::Button("Add free atoms", {-1, 0})) {
            // A graph with one atom and no bonds is a free atom.
            Graph g;
            g.z = {addZ};
            g.charge = {0};
            for (int i = 0; i < addCount; ++i) sim.addMolecule(g, rng);
            begin(100, sim.s.time + 20000);
        }
        if (ImGui::Button("Empty the box", {-1, 0})) {
            sim.clear(sim.box);
            tracked.clear();
            trail.clear();
            pick = -1;
            begin(100, 20000);
        }
        ui::title("Contents of the box");
        ui::row("Atoms", "%d", int(sim.s.z.size()));
        ui::row("Bonds made / broken", "  %d / %d", sim.formed, sim.broken);
        ui::row("Heat released", "%.1f eV", sim.heatReleased());
        if (ImGui::BeginTable("c", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            int k_ = 0;
            for (auto &m : census) {
                if (++k_ > 18) break;
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                // Table columns: number of molecules, formula, name. It shows at most 18 rows.
                ImGui::Text("%d", m.count);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(m.formula.c_str());
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", m.name.c_str());
            }
            ImGui::EndTable();
        }
        if (pick >= 0) {
            ui::title("Selected atom");
            ui::row("Molecule", "%s", sim.moleculeAt(pick).c_str());
            ui::row("Element", "%s", app.atoms.elements[sim.s.z[pick] - 1].name.c_str());
            if (size_t(pick) < sim.q.size()) ui::row("Charge", "%+.2f e", sim.q[pick]);
            if (ImGui::Button("Track its path")) {
                tracked.push_back(pick);
                trail.emplace_back();
            }
            ImGui::SameLine();
            if (ImGui::Button("Go into the atom")) {
                app.forgeElement = sim.s.z[pick];
                app.go(SceneAtom);
            }
        } else
            ui::note("Click an atom to select it.");
        if (!tracked.empty() && ImGui::Button("Clear paths")) {
            tracked.clear();
            trail.clear();
        }
        ui::title("View");
        ImGui::RadioButton("Ball and stick", &style, 0);
        ImGui::SameLine();
        ImGui::RadioButton("Full size", &style, 1);
        // Show the last eight events, the newest first.
        if (!sim.log.empty()) {
            ui::title("Events", "maths-md");
            for (int i = int(sim.log.size()) - 1, k_ = 0; i >= 0 && k_ < 8; --i, ++k_)
                ui::note(sim.log[i].c_str());
        }
    }

    // Explains what the overlay buttons show at the molecular scale.
    void overlayNote() override {
        if (app.ov.radiation)
            ui::note("Radiation: ultraviolet photons break bonds when they have more energy than the bond.");
        if (app.ov.magnetic)
            ui::note("Electric field view: red atoms have a negative charge, blue atoms have a positive "
                     "charge. (Magnetic forces are 10\u2076 times smaller here.)");
        if (app.ov.gravity) ui::note("Gravity: too weak to change the motion at this scale.");
    }
};

// Makes the scene for the main program.
ScenePtr makeMolecules(App &a) { return std::make_unique<MoleculeScene>(a); }
} // namespace qc
