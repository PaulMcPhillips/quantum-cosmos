// Scenes for chemistry (molecules) and for the start of life (membranes and evolution).
#include "scene.h"
#include "../core/chem.h"
#include "../core/life.h"

namespace qc {
// Draws the 12 edges of a cube with side b and its centre at the origin.
static void drawBox(App &a, const View &v, double b, vec4 c) {
    for (int i = 0; i < 12; ++i) {
        // ax is the direction of the edge: 4 edges for each axis. The bits of i select the corner.
        int ax = i / 4;
        dvec3 p(0), q(0);
        p[(ax + 1) % 3] = q[(ax + 1) % 3] = (i & 1 ? .5 : -.5) * b;
        p[(ax + 2) % 3] = q[(ax + 2) % 3] = (i & 2 ? .5 : -.5) * b;
        p[ax] = -b / 2;
        q[ax] = b / 2;
        a.r.line(v.rel(p), v.rel(q), c, c, 1.2f);
    }
}

// The scene for molecules: reactive molecular dynamics in a periodic box (core/chem.h).
// Lengths are in angstrom, times in fs and energies in eV.
class MoleculeScene : public Stepped<Chem::State> {
public:
    Chem sim;                              // the physics model
    int preset = 0, pick = -1, style = 0;  // pick: selected atom, -1 = none. style: 0 sticks, 1 full
    char smiles[128] = "CC(=O)O";          // text of a molecule in SMILES notation (here acetic acid)
    Rng rng{123};                          // random places for new molecules
    std::vector<Molecule> census;          // molecules in the box, for the table
    double lastCensus = -1;                // real time of the last count, s
    std::vector<std::vector<dvec3>> trail; // past positions of each tracked atom
    std::vector<int> tracked;              // atom numbers with a path
    int addZ = 6, addCount = 10;           // element and number for "Add free atoms"
    std::string msg;                       // error text for a bad SMILES string
    double heat0 = 0;
    using Stepped::Stepped;

    // The name of the scene.
    const char *name() const override { return "Molecules"; }

    // The typical length of this scene: 10^-9 m.
    const char *scale() const override { return "10\u207b\u2079 m"; }

    // The description of the selected experiment.
    const char *info() const override { return Chem::presetInfo(preset); }

    // Gives the base class the state that it records and restores.
    Chem::State &state() override { return sim.s; }

    // The simulation time, fs.
    double stateTime() const override { return sim.s.time; }

    // The time step, fs.
    double stepSize() const override { return sim.dt; }

    // Calculates k_ time steps.
    void advance(int k_) override { sim.step(k_); }

    // After a jump back, the bonds and the atoms can differ. Discard the data that depends on them.
    void restored() override {
        sim.topologyChanged();
        tracked.clear();
        trail.clear();
        pick = -1;
    }

    // Starts experiment i.
    void choose(int i) override {
        preset = i;
        start();
    }

    // Makes the selected experiment and sets the camera and the history.
    void start() override {
        sim.data = &app.atoms;
        sim.preset(preset);
        // fs per second. A state is recorded each 100 fs.
        rate = 120;
        cam.minDist = 6;
        cam.maxDist = 160;
        if (!ready) cam.setDist(50);
        begin(100, 20000);
        census = sim.census();
        pick = -1;
        tracked.clear();
        trail.clear();
        // An experiment with ultraviolet light switches on the radiation overlay.
        if (sim.uv) app.ov.radiation = true;
    }

    // The time in picoseconds.
    std::string timeText(double t) const override {
        char b[40];
        snprintf(b, 40, "%.3f ps", t / 1000);
        return b;
    }

    // The playback speed. It tells the user when the processor cannot keep this speed.
    std::string rateText() const override {
        return number(rate) + " fs per second" + (slow ? " (limit of the CPU)" : "");
    }

    // Slowest speed, fs per second.
    double rateMin() const override { return 1; }

    // Fastest speed, fs per second.
    double rateMax() const override { return 5000; }

    // A smaller scale than the molecule is the atom.
    int zoomIn() const override { return SceneAtom; }

    // A larger scale than the molecule is the membrane ("Life").
    int zoomOut() const override { return SceneLife; }

    // A dark blue background.
    vec3 background() const override { return {.012f, .016f, .026f}; }

    // Calculates the steps, counts the molecules and extends the atom paths.
    void update(double dt) override {
        sim.uv = app.ov.radiation;
        Stepped::update(dt);
        // The count is slow, thus do it each 0.4 s only.
        if (app.wall - lastCensus > .4) {
            lastCensus = app.wall;
            sim.neighboursForUi();
            census = sim.census();
        }
        if (playing)
            for (size_t i = 0; i < tracked.size(); ++i) {
                auto &t = trail[i];
                t.push_back(sim.s.r[tracked[i]]);
                // Keep the last 500 points of each path.
                if (t.size() > 500) t.erase(t.begin());
            }
    }

    // The box is periodic: an atom that leaves on one side enters on the other side.
    // This gives the position in the range -box/2 to +box/2.
    dvec3 inBox(dvec3 p) const { return p - sim.box * glm::floor(p / sim.box + .5); }

    // Draws atoms as spheres, bonds as cylinders, then the box, the paths and the light.
    void draw(const View &v) override {
        auto &r = app.r;
        // Ambient occlusion (soft shadows), exposure and bloom (glow).
        r.ao = 1;
        r.aoRadius = 2.2f;
        r.exposure = 1.05f;
        r.bloom = .04f;
        auto &s = sim.s;
        // sel holds all atoms of the selected molecule. They glow.
        std::vector<int> sel;
        if (pick >= 0 && pick < int(s.z.size())) sim.moleculeAt(pick, &sel);
        for (size_t i = 0; i < s.z.size(); ++i) {
            auto &e = app.atoms.elements[s.z[i] - 1];
            // The table colours are sRGB. The power 2.2 changes them to linear light.
            vec3 c = glm::pow(e.colour, vec3(2.2f));
            // Fixed colours for carbon (dark), hydrogen (white), oxygen (red) and nitrogen (blue).
            if (s.z[i] == 6) c = vec3(.035f);
            if (s.z[i] == 1) c = vec3(.75f);
            if (s.z[i] == 8) c = {.75f, .02f, .02f};
            if (s.z[i] == 7) c = {.03f, .1f, .8f};
            // Approximate van der Waals radius, angstrom.
            double vdw = s.z[i] == 1 ? 1.1 : s.z[i] < 11 ? 1.6 : 1.9;
            // "Full size" uses vdw. "Ball and stick" uses small balls, and
            // fixed sizes for positive and negative ions.
            float rad = float(style == 1    ? vdw
                              : s.charge[i] ? (s.charge[i] > 0 ? 1.0 : 1.6)
                              : s.z[i] == 1 ? .27
                                            : .30 + .012 * s.z[i]);
            // This overlay colours by partial charge: red is negative, blue is positive, grey is neutral.
            if (app.ov.magnetic && i < sim.q.size()) {
                float q = float(glm::clamp(sim.q[i] / .8, -1., 1.));
                c = q < 0 ? glm::mix(vec3(.6f), vec3(.9f, .05f, .05f), -q)
                          : glm::mix(vec3(.6f), vec3(.05f, .15f, .95f), q);
            }
            float g = std::find(sel.begin(), sel.end(), int(i)) != sel.end() ? .7f : 0;
            // The last value makes iron (Z = 26) look like a metal.
            r.spheres.push_back({v.rel(inBox(s.r[i])), rad, vec4(c, 1), g, s.z[i] == 26 ? 1.f : 0.f});
        }
        if (style == 0)
            for (auto &b : s.bonds) {
                // d is the bond vector to the nearest periodic image of atom b.
                dvec3 a = inBox(s.r[b.a]), d = sim.wrap(s.r[b.b] - s.r[b.a]), c = inBox(s.r[b.b]);
                // Do not draw very long bonds.
                if (glm::length(d) > 3.4) continue;
                vec4 k(.32f, .34f, .38f, 1);
                // A side direction for double and triple bonds. It is at
                // right angles to the bond and to the view.
                vec3 off = glm::normalize(glm::cross(vec3(d), v.fwd) + vec3(1e-6f));
                for (int o = 0; o < b.order; ++o) {
                    vec3 h = off * (float(o) - (b.order - 1) * .5f) * .2f;
                    float w = b.order == 1 ? .1f : .065f;
                    // Draw a half bond from each atom. Then a bond across the box edge stays correct.
                    r.cylinders.push_back({v.rel(a) + h, w, v.rel(a + d * .5) + h, 0, k, k});
                    r.cylinders.push_back({v.rel(c) + h, w, v.rel(c - d * .5) + h, 0, k, k});
                }
            }
        // The edges of the periodic box.
        drawBox(app, v, sim.box, {.25f, .4f, .65f, .5f});
        if (app.ov.paths)
            for (auto &t : trail)
                for (size_t i = 1; i < t.size(); ++i) {
                    dvec3 a = inBox(t[i - 1]), b = inBox(t[i]);
                    // A long segment means that the atom crossed the box edge. Do not draw it.
                    if (glm::distance(a, b) > sim.box / 3) continue;
                    // Old points are more transparent.
                    float f = float(i) / t.size();
                    r.line(v.rel(a), v.rel(b), {.3f, 1, .7f, f * .8f}, {.3f, 1, .7f, f * .8f}, 2);
                }
        // 26 violet lines fall through the box to show the light. They
        // are decoration, not the photons of the model.
        if (sim.uv)
            for (int i = 0; i < 26; ++i) {
                // A new random place each time a line starts again at the top.
                Rng g{uint64_t(i * 97 + int(app.wall * 1.3 + i * .077) * 7919)};
                double f = std::fmod(app.wall * 1.3 + i * .077, 1.);
                dvec3 p(g.range(-.5, .5) * sim.box, g.range(-.5, .5) * sim.box, (1 - 2 * f) * sim.box * .8);
                r.line(v.rel(p), v.rel(p + dvec3(0, 0, 3)), {.7f, .3f, 1, 0}, {.8f, .45f, 1, .9f}, 2.5f);
            }
        r.flush();
        if (!sel.empty()) app.label(v, inBox(s.r[pick]), sim.moleculeAt(pick), IM_COL32(255, 255, 255, 255));
    }

    // Selects the atom under the mouse. If two atoms overlap, the nearer one wins.
    void click(const View &v, vec2 m) override {
        double best = 1e30;
        pick = -1;
        for (size_t i = 0; i < sim.s.r.size(); ++i) {
            vec2 p;
            dvec3 w = inBox(sim.s.r[i]);
            if (!v.project(w, p)) continue;
            double d = glm::distance(v.eye, w);
            // The click area is the screen size of a 0.6 angstrom radius, but at least 6 pixels.
            if (glm::distance(p, m) < std::max(6.f, v.pixels(.6, d)) && d < best) {
                best = d;
                pick = int(i);
            }
        }
    }

    // The side panel: experiments, conditions, tools to add matter, the list of molecules and the selection.
    void panel() override {
        ui::title(app, "Experiments");
        for (int i = 0; i < Chem::presetCount; ++i)
            if (ImGui::Selectable(Chem::presetName(i), i == preset)) {
                preset = i;
                app.ov.radiation = false;
                start();
            }
        ui::title(app, "Conditions");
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
        ui::title(app, "Add matter");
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
        ui::title(app, "Contents of the box");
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
            ui::title(app, "Selected atom");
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
        ui::title(app, "View");
        ImGui::RadioButton("Ball and stick", &style, 0);
        ImGui::SameLine();
        ImGui::RadioButton("Full size", &style, 1);
        // Show the last eight events, the newest first.
        if (!sim.log.empty()) {
            ui::title(app, "Events");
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

// Makes the molecule scene.
ScenePtr makeMolecules(App &a) { return std::make_unique<MoleculeScene>(a); }

// The scene for the start of life: a coarse-grained lipid membrane and an evolution model (core/life.h).
// The membrane uses reduced units: sigma (about 0.9 nm), epsilon and tau (about 10 ns).
class LifeScene : public Stepped<Membrane::State> {
public:
    Membrane sim;                   // lipid model
    Evolution evo;                  // genome model, separate from the membrane
    int preset = 2, lipids = 900;   // preset 2 = vesicle
    bool cut = true, evolve = true; // cut: open the vesicle. evolve: run the genome model
    // mutation: copy errors per letter. carryEvo: part of a generation not yet run
    double mutation = .008, carryEvo = 0;
    int groups = 0, big = 0; // number of lipid groups and lipids in the largest one
    float order = 0;         // mean alignment of near lipids, 0 to 1
    double last = -1;        // real time of the last measurement, s
    using Stepped::Stepped;

    // The name of the scene.
    const char *name() const override { return "Life"; }

    // The typical length of this scene: 10^-8 m.
    const char *scale() const override { return "10\u207b\u2078 m"; }

    // The description of the selected experiment.
    const char *info() const override { return Membrane::presetInfo(preset); }

    // Gives the base class the state that it records and restores.
    Membrane::State &state() override { return sim.s; }

    // The simulation time, tau.
    double stateTime() const override { return sim.s.time; }

    // The time step, tau.
    double stepSize() const override { return sim.dt; }

    // Calculates k_ time steps.
    void advance(int k_) override { sim.step(k_); }

    // Starts experiment i.
    void choose(int i) override {
        preset = i;
        start();
    }

    // Makes the membrane and sets the camera. The genomes are made only at the first start.
    void start() override {
        sim.reset(preset, lipids);
        // tau per second.
        rate = 2.5;
        cam.minDist = 8;
        cam.maxDist = 220;
        if (!ready) evo.reset(600, 5);
        cam.setDist(sim.box * (preset == 1 ? 1.5 : 1.35));
        // A state each 1 tau. The slider goes to 200 tau at the start.
        begin(1, 200);
    }

    // 1 tau = 0.01 microseconds.
    std::string timeText(double t) const override {
        char b[48];
        snprintf(b, 48, "%.2f \u00b5s", t * .01);
        return b;
    }

    // The playback speed in nanoseconds per second (1 tau = 10 ns).
    std::string rateText() const override {
        return number(rate * 10) + " ns per second" + (slow ? " (limit of the CPU)" : "");
    }

    // Slowest speed, tau per second.
    double rateMin() const override { return .1; }

    // Fastest speed, tau per second.
    double rateMax() const override { return 50; }

    // A smaller scale than the membrane is the molecule.
    int zoomIn() const override { return SceneMolecules; }

    // The next larger scene is the universe.
    int zoomOut() const override { return SceneUniverse; }

    // A dark blue-green background, like water.
    vec3 background() const override { return {.008f, .02f, .03f}; }

    // Runs the membrane, then the evolution model, then the membrane measurements.
    void update(double dt) override {
        Stepped::update(dt);
        // Radiation multiplies the copy errors by 12. The limit is 0.7.
        evo.mutation = std::min(.7, mutation * (app.ov.radiation ? 12 : 1));
        if (evolve && playing) {
            // 12 generations for each second of real time.
            carryEvo += dt * 12;
            while (carryEvo >= 1) {
                evo.step();
                carryEvo -= 1;
            }
        }
        // The measurements are slow, thus do them each 0.5 s only.
        if (app.wall - last > .5) {
            last = app.wall;
            groups = sim.clusters(&big);
            order = sim.order();
        }
    }

    // Draws the lipids, the genome coil, the radiation and the box.
    void draw(const View &v) override {
        auto &r = app.r;
        r.ao = 1;
        r.aoRadius = 3;
        r.exposure = 1.1f;
        r.bloom = .06f;
        vec3 side = v.right;
        auto &s = sim.s;
        // "Cut open" applies to the vesicle experiments only.
        bool clip = cut && preset >= 2;
        // Three beads make one lipid: one head and two tail beads.
        for (size_t i = 0; i + 2 < s.r.size(); i += 3) {
            // Hide the lipids on the near right side, thus you can see into the vesicle.
            if (clip && glm::dot(s.r[i], vec3(v.fwd)) < -.3f && glm::dot(s.r[i], side) > -1.f) continue;
            for (int b = 0; b < 3; ++b)
                // The head is blue and larger. The tails are orange.
                r.spheres.push_back({v.rel(s.r[i + b]), b ? .43f : .52f,
                                     b ? vec4(.85f, .52f, .16f, 1) : vec4(.05f, .42f, .62f, 1)});
        }
        if (preset >= 2 && !evo.s.genome.empty()) {
            // Find the genome that is most similar to the target sequence.
            uint64_t g = evo.s.genome[0];
            int bst = 0;
            for (auto x : evo.s.genome)
                if (evo.matches(x) > bst) {
                    bst = evo.matches(x);
                    g = x;
                }
            // One colour for each of the four RNA letters. Each letter uses 2 bits of the genome.
            static const vec3 col[] = {{.9f, .15f, .15f}, {.95f, .75f, .1f}, {.15f, .8f, .3f}, {.2f, .4f, 1}};
            // R is the distance of each coil from the centre. Two vesicles have one coil each.
            float R = preset == 2 ? 0 : (sim.box - 10) / 4 + .6f;
            for (int side_ = 0; side_ < (preset == 2 ? 1 : 2); ++side_)
                for (int i = 0; i < Evolution::L; ++i) {
                    // A helix: 0.62 rad and 0.24 length units for each letter.
                    // It turns slowly. This is a picture only.
                    // p is the backbone bead and c is the letter, nearer to the axis.
                    float a = i * .62f + float(app.wall) * .15f, z = (i - 15.5f) * .24f;
                    vec3 p(std::cos(a) * 1.1f + (preset == 2 ? 0
                                                 : side_     ? R
                                                             : -R),
                           std::sin(a) * 1.1f, z),
                        c(p.x - std::cos(a) * .55f, std::sin(a) * .55f, z);
                    r.spheres.push_back({v.rel(p), .3f, {.55f, .57f, .62f, 1}});
                    r.spheres.push_back({v.rel(c), .3f, vec4(col[g >> (2 * i) & 3], 1), .3f});
                }
        }
        // 40 violet lines show the radiation. They are decoration only.
        if (app.ov.radiation)
            for (int i = 0; i < 40; ++i) {
                Rng g{uint64_t(i * 97 + int(app.wall * 1.5 + i * .077) * 7919)};
                double f = std::fmod(app.wall * 1.5 + i * .077, 1.);
                dvec3 p(g.range(-.6, .6) * sim.box, g.range(-.6, .6) * sim.box, (1 - 2 * f) * sim.box);
                r.line(v.rel(p), v.rel(p + dvec3(0, 0, 4)), {.7f, .3f, 1, 0}, {.8f, .45f, 1, .9f}, 2.5f);
            }
        drawBox(app, v, sim.box, {.2f, .5f, .6f, .35f});
        r.flush();
    }

    // The side panel: membrane experiments and parameters, then the evolution controls and graphs.
    void panel() override {
        ui::title(app, "Membrane");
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
        ui::title(app, "Evolution of the genome");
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

// Makes the life scene.
ScenePtr makeLife(App &a) { return std::make_unique<LifeScene>(a); }
} // namespace qc
