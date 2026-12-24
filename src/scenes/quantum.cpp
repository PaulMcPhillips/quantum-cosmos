// Three quantum scenes: the atomic nucleus, the electron orbitals of an atom, and a moving wave function.
#include <algorithm>
#include <mutex>
#include "scene.h"
#include "../core/nucleus.h"
#include "../core/tdse.h"

namespace qc {
// Changes a number into text for the screen. d is the number of significant digits.
// Very large and very small numbers get the form 1.23x10^4 with superscript digits.
std::string number(double v, int d) {
    char b[64];
    if (v == 0) return "0";
    // Infinity and "not a number" have no exponent. The lines below would read outside of the list of digits.
    if (!std::isfinite(v)) return std::isnan(v) ? "?" : "unlimited";
    double a = std::abs(v);
    // e is the decimal exponent. s holds the superscript digits 0 to 9 as UTF-8 text.
    if (a >= 1e5 || a < 1e-3) {
        int e = int(std::floor(std::log10(a)));
        static const char *s[] = {"\u2070", "\u00b9", "\u00b2", "\u00b3", "\u2074",
                                  "\u2075", "\u2076", "\u2077", "\u2078", "\u2079"};
        snprintf(b, 64, "%.*f\u00d710", d - 1, v / std::pow(10., e));
        std::string o = b;
        // U+207B is the superscript minus sign.
        if (e < 0) o += "\u207b";
        for (char c : std::to_string(std::abs(e))) o += s[c - '0'];
        return o;
    }
    if (a >= 1000)
        snprintf(b, 64, "%.0f", v);
    else
        snprintf(b, 64, "%.*g", d + 1, v);
    return b;
}

// ============================================================ Nucleus
// The scene for one atomic nucleus. It shows a classical model of the protons and neutrons (core/nucleus.h).
// Lengths are in fm, times in fm/c and energies in MeV. The base class records states for the time slider.
class NucleusScene : public Stepped<Nucleus::State> {
public:
    Nucleus sim; // the physics model
    // z, n: protons and neutrons for "Build an element".
    // (tz, tn) and (pz, pn): protons and neutrons of the two nuclei in the collider.
    int z = 6, n = 6, tz = 1, tn = 1, pz = 1, pn = 2;
    double energy = .6; // collision energy, MeV
    bool quarks = true; // true: draw three quarks in each nucleon
    using Stepped::Stepped;

    // The name of the scene.
    const char *name() const override { return "Nucleus"; }

    // The typical length of this scene: 10^-15 m (1 femtometre).
    const char *scale() const override { return "10\u207b\u00b9\u2075 m"; }

    // The short description of the scene.
    const char *info() const override {
        return "Protons and neutrons, with three quarks in each. The nuclear force holds them together "
               "against the electric repulsion of the protons. The number of protons selects the element.";
    }

    // Gives the base class the state that it records and restores.
    Nucleus::State &state() override { return sim.s; }

    // The simulation time, fm/c.
    double stateTime() const override { return sim.s.time; }

    // The time step of the simulation, fm/c.
    double stepSize() const override { return sim.dt; }

    // Calculates k time steps.
    void advance(int k) override { sim.step(k); }

    // The state holds all the data of the simulation, thus a restore needs no more work.
    void restored() override {}

    // Makes the nucleus and sets the camera. It uses the element from another scene, if one is set.
    void start() override {
        sim.data = &app.atoms;
        // forgeElement moves the selected element from one scene to another. 0 means "none".
        if (app.forgeElement) {
            z = app.forgeElement;
            n = app.atoms.stableNeutrons(z);
            app.forgeElement = 0;
        }
        sim.set(z, n);
        // rate is in fm/c for each second of real time. The camera
        // distance grows with A^(1/3), as the radius does.
        rate = 25;
        cam.minDist = 3;
        cam.maxDist = 70;
        cam.setDist(6 + 4.2 * std::cbrt(z + n));
        // Record a state each 5 fm/c. The time slider goes to 600 fm/c at the start.
        begin(5, 600);
    }

    // 1 fm/c = 3.33564e-24 s.
    std::string timeText(double t) const override { return number(t * 3.33564e-24) + " s"; }

    // The playback speed in seconds of nuclear time for each second.
    std::string rateText() const override { return number(rate * 3.33564e-24) + " s per second"; }

    // Slowest speed, fm/c per second.
    double rateMin() const override { return 1; }

    // Fastest speed, fm/c per second.
    double rateMax() const override { return 400; }

    // A larger scale than the nucleus is the atom.
    int zoomOut() const override { return SceneAtom; }

    // Makes a new nucleus after a change of z or n, and clears the recorded history.
    void rebuild() {
        sim.set(z, n);
        begin(5, 600);
        cam.wantDist = 6 + 4.2 * std::cbrt(z + n);
    }

    // Draws the nucleons, the quarks, the magnetic moment lines and the particles from decays.
    void draw(const View &v) override {
        auto &r = app.r;
        // Renderer settings: ambient occlusion (soft shadows between
        // near spheres), exposure and bloom (glow).
        r.ao = .8f;
        r.aoRadius = 1.2f;
        r.exposure = 1.1f;
        r.bloom = .06f;
        float t = float(sim.s.time);
        for (size_t i = 0; i < sim.s.r.size(); ++i) {
            // rel() gives the position relative to the camera, which keeps the precision in float.
            vec3 p = v.rel(sim.s.r[i]);
            bool pr = sim.s.proton[i];
            // Protons are red and neutrons are grey-blue. The colour is a convention only.
            vec3 c = pr ? vec3(.9f, .13f, .1f) : vec3(.35f, .42f, .52f);
            // 0.84 fm is approximately the charge radius of a proton.
            // The sphere is transparent to show the quarks.
            r.spheres.push_back({p, .84f, vec4(c, quarks ? .38f : 1.f)});
            if (quarks) { // three quarks move at almost the speed of light. The lines are the gluon field
                          // (string tension 0.9 GeV/fm).
                // This is a schematic picture. The quark positions do not come from a simulation.
                // cc holds the three "colour charges" of quantum chromodynamics: red, green and blue.
                vec3 q[3], cc[3] = {{1, .12f, .1f}, {.15f, 1, .2f}, {.2f, .35f, 1}};
                // A different phase for each nucleon, thus the nucleons do not move in the same way.
                float ph = float(i) * 2.1f;
                for (int k = 0; k < 3; ++k) {
                    // Each quark follows a small closed path. 2.0944 rad =
                    // 120 degrees, which keeps the quarks apart.
                    float a = t * (.55f + .1f * k) + ph + k * 2.0944f;
                    vec3 o(std::cos(a) * .4f, std::sin(a * 1.13f + ph) * .4f,
                           std::sin(a * .81f + k + ph) * .36f);
                    q[k] = p + o;
                    // The colour of each quark changes with time, to show the exchange of colour by gluons.
                    r.spheres.push_back({q[k], .13f, vec4(cc[(k + int(t * .4f + i)) % 3], 1), .7f});
                }
                // Join the three quarks at their centre with "Y" shaped lines.
                vec3 m = (q[0] + q[1] + q[2]) / 3.f;
                for (int k = 0; k < 3; ++k) r.line(q[k], m, {1, .9f, .6f, .75f}, {1, .9f, .6f, .75f}, 2.2f);
            }
            if (app.ov.magnetic) {
                // The arrow is the magnetic moment. Nucleons of the same type make pairs with opposite spins,
                // thus the spin changes its sign from one nucleon to the next of this type. The moment of a
                // neutron points against its spin. The length of the arrow is proportional to the moment.
                int same = 0;
                for (size_t q = 0; q < i; ++q) same += sim.s.proton[q] == sim.s.proton[i];
                double spin = same % 2 ? -1 : 1, moment = pr ? 2.793 : -1.913, a = sim.s.time * .02 + i,
                       half = .5 * std::abs(moment);
                dvec3 m = glm::normalize(dvec3(.35 * cos(a), .35 * sin(a), spin * (moment > 0 ? 1 : -1))),
                      side = glm::normalize(glm::cross(m, dvec3(v.fwd))), tip = sim.s.r[i] + m * half;
                vec4 col = pr ? vec4(1, .55f, .3f, .95f) : vec4(.4f, .7f, 1, .95f);
                r.line(v.rel(sim.s.r[i] - m * half), v.rel(tip), col * .5f, col, 3);
                for (double q : {-1., 1.})
                    r.line(v.rel(tip), v.rel(tip - m * .4 + side * (.22 * q)), col, col, 3);
            }
        }
        // Draw the particles that leave the nucleus. The tables below use the order of Nucleus::Tracer.
        for (auto &q : sim.s.rays) {
            static const vec4 c[] = {{.3f, .6f, 1, 1}, {1, .4f, .8f, 1},    {.7f, .7f, .7f, .5f},
                                     {1, 1, .4f, 1},   {.6f, .65f, .8f, 1}, {1, .3f, .2f, 1},
                                     {1, .75f, .3f, 1}};
            static const char *nm[] = {"electron", "positron", "neutrino",      "gamma photon",
                                       "neutron",  "proton",   "alpha particle"};
            vec3 p = v.rel(q.r);
            vec4 k = c[q.type];
            // Larger particles get larger spheres: alpha (type 6), then
            // neutron and proton. The others are small.
            r.spheres.push_back({p, q.type == 6 ? 1.3f : q.type >= 4 ? .8f : .22f, vec4(vec3(k), 1), 2});
            // A tail of 7 fm shows the direction. It fades to transparent.
            if (app.ov.paths || app.ov.radiation)
                r.line(p, p - vec3(glm::normalize(q.v)) * 7.f, k, vec4(vec3(k), 0), 3);
            app.label(v, q.r, nm[q.type], IM_COL32(230, 230, 200, 255));
        }
        r.flush();
        if (!app.ov.labels) return;
        // The name of the nucleus, a little above it. During a collision, each nucleus has its own name.
        const dvec3 above(0, 0, 1.6 * std::cbrt(sim.s.r.size() + 1.) + 1.2);
        dvec3 at(0);
        for (int g = 0; g < 2 && sim.s.flying; ++g) {
            const std::string name = sim.label(g, at);
            app.label(v, at + above * .7, name, IM_COL32(255, 255, 255, 255));
        }
        if (!sim.s.flying) app.label(v, above, sim.label(), IM_COL32(255, 255, 255, 255));
    }

    // The side panel: data of the nucleus, buttons to change it, the fusion collider and the parameters.
    void panel() override {
        int Z = sim.protons(), N = sim.neutrons();
        const auto mode = app.atoms.decayMode(Z, N);
        // Both cases have four lines. Otherwise the buttons below would jump at the moment of the contact.
        if (sim.s.flying) {
            dvec3 a, b;
            const std::string one = sim.label(0, a), two = sim.label(1, b);
            ui::title(app, (one + " + " + two).c_str());
            ui::row("Distance", "%.1f fm", glm::distance(a, b));
            ui::row("If they touch", "%s", sim.label().c_str());
        } else {
            ui::title(app, sim.label().c_str());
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
        ui::title(app, "Build an element");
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
        ui::title(app, "Fusion collider");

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
        ui::title(app, "Parameters");
        ui::slide("Motion energy (MeV)", &sim.jitter, 0, 6, "%.2f");
        ui::slide("Damping", &sim.damping, 0, .2, "%.3f");
        // Show the last six events, the newest first.
        for (int i = int(sim.log.size()) - 1, k = 0; i >= 0 && k < 6; --i, ++k) ui::note(sim.log[i].c_str());
    }

    // Starts a new collision of the two selected nuclei and moves the camera back to show both.
    void fire() {
        sim.collide(tz, tn, pz, pn, energy);
        // The nuclei start about 9 fm from the contact. Select the clock so that the flight needs about 4 s.
        const double a = tz + tn, b = pz + pn, mu = 939 * a * b / (a + b);
        rate = std::clamp(9 / std::sqrt(2 * energy / mu) / 4, 10., 200.);
        begin(5, 600);
        cam.wantDist = 42;
        playing = true;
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

// Makes the nucleus scene.
ScenePtr makeNucleus(App &a) { return std::make_unique<NucleusScene>(a); }

// ============================================================ Atom
// The scene for one atom. It draws the electron cloud by ray marching through a texture (volume.frag).
// Lengths are in Bohr radii (52.9 pm) and times are in femtoseconds.
class AtomScene : public Scene {
public:
    // The vertex shader covers the screen. The fragment shader
    // follows one ray through the cloud for each pixel.
    Shader vol{"full.vert", "volume.frag"};
    // tex: 3D texture of psi (state 1 and state 2). lut: 1D
    // texture of the shell colour and density by radius.
    GLuint tex = 0, lut = 0;
    // z: atomic number. mode 0: one electron in an orbital. mode 1: all shells.
    // (n, l, m) and (n2, l2, m2): quantum numbers of state 1 and state 2.
    int z = 1, mode = 0, n = 3, l = 2, m = 0, n2 = 2, l2 = 1, m2 = 1;
    // mix: probability of state 2 (0 to 1). t: time, fs. gain: brightness. iso: level of the solid surface.
    // box: half side of the cube, Bohr radii. field: magnetic field, kilotesla. rabi: strength of the light.
    double mix = 0, t = 0, gain = 1, iso = 0, box = 20, field = 5, rabi = .3;
    // phase: colour shows the phase. cut: remove a quarter. dirty: the textures must be made again.
    // drive: light moves the electron between the two states.
    bool phase = true, cut = false, dirty = true, drive = false;
    double peak = 1; // largest |psi|^2 on the grid
    using Scene::Scene;

    // The name of the scene.
    const char *name() const override { return "Atom"; }

    // The typical length of this scene: 10^-10 m.
    const char *scale() const override { return "10\u207b\u00b9\u2070 m"; }

    // The short description of the scene.
    const char *info() const override {
        return "Exact solutions of the Schr\u00f6dinger equation. The cloud shows where the electron can be. "
               "The colour shows the phase of the wave function.";
    }

    // The time on the slider, fs.
    double now() const override { return t; }

    // The slider covers 40 fs.
    double tMax() const override { return 40; }

    // The state is an exact function of the time, thus a jump needs no calculation.
    void seek(double x) override { t = x; }

    // Slowest speed, fs per second.
    double rateMin() const override { return .001; }

    // Fastest speed, fs per second.
    double rateMax() const override { return 5; }

    // The time in femtoseconds.
    std::string timeText(double x) const override {
        char b[40];
        snprintf(b, 40, "%.4f fs", x);
        return b;
    }

    // The playback speed.
    std::string rateText() const override { return number(rate) + " fs per second"; }

    // A smaller scale than the atom is the nucleus.
    int zoomIn() const override { return SceneNucleus; }

    // A larger scale than the atom is the molecule.
    int zoomOut() const override { return SceneMolecules; }

    // Sets the speed and the camera. It uses the element from another scene, if one is set.
    void start() override {
        // fs per second. fov is the field of view in radians.
        rate = .06;
        cam.fov = .7;
        if (app.forgeElement) {
            z = app.forgeElement;
            // An element heavier than hydrogen starts in the "All shells" view.
            mode = z > 1;
            app.forgeElement = 0;
        }
        t = 0;
        cam.pitch = .45;
        build(); // after this, the size of the atom is known
        cam.setDist(box * 3.3);
    }

    // Moves the time forwards and switches the light drive with the radiation overlay.
    void update(double dt) override {
        if (playing) {
            t += rate * dt;
            if (t > tMax()) t = 0;
        }
        if (app.ov.radiation && !drive) drive = true;
        if (!app.ov.radiation) drive = false;
    }

    // The charge 1 in "All shells" mode, else z.
    double zEff() const { return mode ? 1 : z; }

    // Samples psi on a 128^3 grid (or the shell density by radius) and sends it to the GPU.
    // It first keeps the quantum numbers inside their permitted ranges.
    void build() { // calculate psi on a 3D grid with all processor cores
        dirty = false;
        const double old = box;
        n2 = std::max(1, n2);
        l = std::min(l, n - 1);
        m = std::clamp(m, -l, l);
        l2 = std::min(l2, n2 - 1);
        m2 = std::clamp(m2, -l2, l2);
        const int G = 128;
        // Make the two textures one time only (OpenGL direct state access functions).
        // GL_RGBA16F holds four numbers in each voxel: real and imaginary part of state 1 and of state 2.
        if (!tex) {
            glCreateTextures(GL_TEXTURE_3D, 1, &tex);
            glTextureStorage3D(tex, 1, GL_RGBA16F, G, G, G);
            for (GLenum w : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R})
                glTextureParameteri(tex, w, GL_CLAMP_TO_EDGE);
            glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glCreateTextures(GL_TEXTURE_1D, 1, &lut);
            glTextureStorage1D(lut, 1, GL_RGBA32F, 1024);
            glTextureParameteri(lut, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        }
        // One-electron mode: put the hydrogen-like orbitals on the grid.
        if (mode == 0) {
            // State 2 is only necessary for a mix or for the light drive.
            bool two = mix > 0 || app.ov.radiation;
            int nn = two ? std::max(n, n2) : n;
            // The size of an orbital grows with n^2 / Z. This formula gives a box that holds the cloud.
            box = (2.0 * nn * nn + 3.5 * nn + 1) / z;
            std::vector<vec4> d(G * G * G);
            double s1 = 1, s2 = 1;
            // Writes one orbital into the channels c and c + 1. It returns the largest |psi|^2.
            auto fill = [&](int N, int L, int M, int c) {
                double mx = 0;
                std::mutex mu;
                // Each thread calculates some of the z slices (a to b).
                parallelFor(
                    G,
                    [&](int a, int b) {
                        double q = 0;
                        for (int k = a; k < b; ++k)
                            for (int j = 0; j < G; ++j)
                                for (int i = 0; i < G; ++i) {
                                    // The centre of the voxel, from -box to +box.
                                    dvec3 p = (dvec3(i, j, k) + .5) / double(G) * 2. * box - box;
                                    auto w = orbital(N, L, M, z, p);
                                    q = std::max(q, std::norm(w));
                                    d[(k * G + j) * G + i][c] = float(w.real());
                                    d[(k * G + j) * G + i][c + 1] = float(w.imag());
                                }
                        // The threads share mx, thus a mutex protects it.
                        std::lock_guard lk(mu);
                        mx = std::max(mx, q);
                    },
                    4);
                return mx;
            };
            s1 = fill(n, l, m, 0);
            s2 = two ? fill(n2, l2, m2, 2) : 0;
            // Scale all values with the peak, thus the brightness is equal for all orbitals.
            peak = std::max(s1, s2 * .5);
            float s = float(1 / std::sqrt(peak));
            for (auto &q : d) q *= s;
            glTextureSubImage3D(tex, 0, 0, 0, 0, G, G, G, GL_RGBA, GL_FLOAT, d.data());
        } else {
            // All-shells mode: the cloud is spherical, thus a table by radius is sufficient.
            auto &e = app.atoms.elements[z - 1];
            // Find the largest radius where the radial density (density x r^2) is still visible.
            double R = 1;
            for (double r = .2; r < 40; r += .1)
                if (electronDensity(e, r) * r * r > 2e-3) R = r;
            box = R * 1.15;
            std::vector<vec4> d(1024);
            double mx = 0;
            for (int i = 0; i < 1024; ++i) {
                double r = (i + .5) / 1024 * box;
                vec3 c(0);
                double sum = 0;
                // Calculate each subshell alone. The mean colour uses the density of each one as its weight.
                for (auto &s : e.shells) {
                    Element one = e;
                    one.shells = {s};
                    double q = electronDensity(one, r) * r * r;
                    // One colour for each shell n = 1 to 7.
                    static const vec3 pal[] = {{1, .35f, .2f}, {1, .75f, .2f},  {.35f, 1, .4f},
                                               {.2f, .85f, 1}, {.35f, .45f, 1}, {.8f, .35f, 1},
                                               {1, .4f, .7f}};
                    c += pal[std::min(s.n - 1, 6)] * float(q);
                    sum += q;
                }
                d[i] = vec4(sum > 0 ? c / float(sum) : c, sum);
                mx = std::max(mx, sum);
            }
            // The power 0.6 makes the weak outer shells easier to see.
            for (auto &q : d) q.a = std::pow(q.a / float(mx), .6f);
            glTextureSubImage1D(lut, 0, 0, 1024, GL_RGBA, GL_FLOAT, d.data());
        }
        // Adapt the camera to the new size: the cloud then has the same size on the screen as before.
        cam.minDist = box * .12;
        cam.maxDist = box * 8;
        cam.setDist(std::clamp(cam.dist * box / old, cam.minDist, cam.maxDist));
    }

    // The probability of state 2. With light it follows a Rabi oscillation, sin^2(W t).
    // The factor 3 sets the speed of the oscillation on the screen.
    float excited() const { return drive ? float(std::pow(sin(rabi * t * 3), 2)) : float(mix); }

    // Draws the nucleus, the axes and the field lines first. Then it draws the electron cloud over them.
    void draw(const View &v) override {
        // A change of the radiation overlay changes the states on the grid, thus make the textures again.
        static bool last = false;
        if (last != app.ov.radiation) {
            last = app.ov.radiation;
            dirty = true;
        }
        if (dirty) build();
        auto &r = app.r;
        r.ao = 0;
        r.exposure = 1;
        r.bloom = .1f;
        // The nucleus. It is much larger than the real size, thus you can see it.
        r.spheres.push_back({v.rel({0, 0, 0}), float(box * .012), {1, .6f, .3f, 1}, 6});
        // The three axes. L is the half length.
        double L = box * 1.15;
        for (int a = 0; a < 3; ++a) {
            dvec3 d(0);
            d[a] = L;
            vec4 c(a == 0, a == 1 ? .8f : .15f, a == 2, .35f);
            r.line(v.rel(-d), v.rel(d), c, c, 1.2f);
        }
        if (app.ov.labels)
            app.label(v, {0, 0, L}, app.ov.magnetic ? "z axis = magnetic field B" : "z",
                      IM_COL32(140, 170, 255, 255));
        // Twelve vertical lines on two circles show the magnetic field along z.
        if (app.ov.magnetic)
            for (int i = 0; i < 12; ++i) {
                double a = i * k::pi / 6, R = box * (.55 + .45 * (i % 2));
                dvec3 o(cos(a) * R, sin(a) * R, 0);
                r.line(v.rel(o - dvec3(0, 0, L)), v.rel(o + dvec3(0, 0, L)), {.3f, .5f, 1, .1f},
                       {.3f, .5f, 1, .8f}, 2);
            }
        // A sine wave along x shows the light. Its length is not to scale.
        if (drive)
            for (int i = 0; i < 60; ++i) {
                double x = -L * 1.6 + i * L * 3.2 / 60, x2 = x + L * 3.2 / 60, w = 9 / L;
                // f gives the point of the wave at x = q. app.wall (real time, s) makes it move.
                auto f = [&](double q) { return dvec3(q, 0, sin(q * w - app.wall * 6) * box * .22); };
                r.line(v.rel(f(x)), v.rel(f(x2)), {1, .85f, .3f, .8f}, {1, .85f, .3f, .8f}, 2.5f);
            }
        r.flush();
        // Angular frequency of each state, w = E / hbar. hbar = 0.6582119569 eV fs.
        double w1 = mode ? 0 : levelEnergy(z, n) / 0.6582119569,
               w2 = mode ? 0 : levelEnergy(z, n2) / 0.6582119569;
        float P = excited();
        // The cloud is a full-screen pass with transparency. The shader needs the depth of the nucleus. It
        // cannot read the depth texture that is in use for this picture, thus it gets a copy.
        r.copyPicture();
        glDisable(GL_DEPTH_TEST);
        r.blend(1);
        vol.use();
        vol.set("uEye", vec3(v.eye));
        vol.set("uBox", float(box));
        // All shells: a thin cloud, thus the inner shells are visible through the outer shells.
        vol.set("uGain", float(gain * (mode ? .32 : 6)));
        // Phase factor exp(-i E t / hbar). remainder() keeps the angle small, thus float stays precise.
        vol.set("uPhase1", float(std::remainder(-w1 * t, 2 * k::pi)));
        vol.set("uPhase2", float(std::remainder(-w2 * t, 2 * k::pi)));
        // Amplitudes of the two states. Their squares are the probabilities 1 - P and P.
        vol.set("uMix", vec2(std::sqrt(1 - P), std::sqrt(P)));
        vol.set("uMode", mode);
        vol.set("uCut", int(cut));
        vol.set("uPhaseColour", int(phase));
        vol.set("uIso", float(iso));
        vol.set("uTwist", app.ov.magnetic
                              ? float(std::remainder(field * 0.0879410 * t, 2 * k::pi))
                              : 0.f); // Larmor rotation, e B / 2 m_e = 0.0879 rad/fs per kilotesla
        glBindTextureUnit(0, tex);
        glBindTextureUnit(1, lut);
        glBindTextureUnit(2, r.copyDepth);
        r.fullscreen();
        glEnable(GL_DEPTH_TEST);
        r.blend(0);
    }

    // The side panel: data of the element, the quantum numbers, the transition data and the view options.
    void panel() override {
        auto &e = app.atoms.elements[z - 1];
        char b[96];
        snprintf(b, 96, "%s (%s)", e.name.c_str(), e.symbol.c_str());
        ui::title(app, b);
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
            ui::title(app, "Quantum numbers");
            static const char *s[] = {"s", "p", "d", "f", "g", "h", "i"};
            dirty |= ui::slideI("n (energy level)", &n, 1, 7);
            dirty |= ui::slideI("l (orbital shape)", &l, 0, n - 1);
            if (l) dirty |= ui::slideI("m (orientation)", &m, -l, l);
            l = std::min(l, n - 1);
            ui::row("Orbital", "%d%s, m = %d", n, s[l], std::clamp(m, -l, l));
            ui::row("Energy", "%.4f eV", levelEnergy(z, n));
            // 1 Bohr radius = 52.9177 pm.
            ui::row("Mean radius", "%.1f pm", meanRadius(n, l, z) * 52.9177);
            ui::title(app, "Second state and transitions");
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
        ui::title(app, "View");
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

// Makes the atom scene.
ScenePtr makeAtom(App &a) { return std::make_unique<AtomScene>(a); }

// ============================================================ Wave
// The scene for a wave function that moves in two dimensions (time-dependent Schrodinger equation).
// It uses atomic units. The recorded state is the pair of psi and the time.
class WaveScene : public Stepped<std::pair<std::vector<Tdse::C>, double>> {
public:
    Tdse sim;                                   // the solver
    std::pair<std::vector<Tdse::C>, double> st; // copy of psi and time for the recorder
    // Draws a grid as a surface. The height is |psi|^2 and the colour is the phase.
    Shader wave{"wave.vert", "wave.frag"};
    // tp: texture of psi. tv: texture of the potential V.
    GLuint tp = 0, tv = 0;
    int preset = 0; // experiment number (Tdse::Preset)
    bool field = false;
    double height = 1, light = 0; // height: scale of the surface. light: strength of the electric field
    float smooth = 0;             // moving average of the largest |psi|^2. 0 = no value yet
    Rng rng{77};                  // random numbers for measurements
    std::vector<vec2> hits;       // measured positions, Bohr radii
    bool potDirty = true;         // true: upload the potential texture again
    using Stepped::Stepped;

    // The name of the scene.
    const char *name() const override { return "Quantum wave"; }

    // The typical length of this scene: 10^-9 m.
    const char *scale() const override { return "10\u207b\u2079 m"; }

    // The description of the selected experiment.
    const char *info() const override { return Tdse::presetInfo(preset); }

    // Starts experiment i.
    void choose(int i) override {
        preset = i;
        start();
    }

    // Gives the recorder a copy of the current wave function and
    // time. A change of this copy does not change sim.
    std::pair<std::vector<Tdse::C>, double> &state() override {
        st = {sim.psi, sim.time};
        return st;
    }

    // The simulation time, atomic units.
    double stateTime() const override { return sim.time; }

    // The time step, atomic units.
    double stepSize() const override { return sim.dt; }

    // Calculates k_ time steps. With the radiation overlay, it
    // adds the force of a light wave before each step.
    void advance(int k_) override {
        if (app.ov.radiation && sim.preset != Tdse::TwoParticles) {
            // d is the distance between two grid points.
            double d = sim.L / Tdse::N;
            for (int s = 0; s < k_; ++s) {
                // Field E(t) = 0.3 light cos(1.2 t). Its effect in one step is a phase factor exp(i E x dt).
                double kick = light * .3 * cos(sim.time * 1.2) * sim.dt;
                for (int i = 0; i < Tdse::N; ++i) {
                    auto c = Tdse::C(std::polar(1., kick * (i - Tdse::N / 2) * d));
                    for (int j = 0; j < Tdse::N; ++j) sim.psi[j * Tdse::N + i] *= c;
                }
                sim.step(1);
            }
        } else
            sim.step(k_);
    } // light: an electric field that oscillates along x

    // Goes back with the recorded states, or sets a target time that update() calculates.
    // It replaces the base method, because state() gives a copy only.
    void seek(double t) override {
        t = std::max(0., t);
        if (t < sim.time) {
            double at;
            if (auto *s = rec.rewind(t, at)) {
                sim.psi = s->first;
                sim.time = s->second;
            }
        }
        target = t > sim.time + sim.dt ? t : -1;
    }

    // Resets the wave function, the speed, the camera and the history.
    void start() override {
        sim.reset(preset);
        potDirty = true;
        rate = preset == Tdse::Harmonic ? 6 : 3.5;
        cam.minDist = 8;
        cam.maxDist = 300;
        if (!ready) {
            cam.setDist(78);
            cam.pitch = .75;
            cam.yaw = -1.9;
        }
        // A state each 0.6 time units, at most 110 states. Each state holds 256 x 256 complex numbers.
        begin(.6, 60, 110);
        hits.clear();
        smooth = 0;
    }

    // 1 atomic time unit = 24.18884 attoseconds.
    std::string timeText(double t) const override {
        char b[40];
        snprintf(b, 40, "%.1f as", t * 24.18884);
        return b;
    }

    // The playback speed in attoseconds per second.
    std::string rateText() const override { return number(rate * 24.18884) + " as per second"; }

    // Slowest speed, atomic time units per second.
    double rateMin() const override { return .1; }

    // Fastest speed, atomic time units per second.
    double rateMax() const override { return 40; }

    // Sets the magnetic field from the overlay button, then does the normal time steps.
    void update(double dt) override {
        // 0.25 atomic units of magnetic field is approximately 59 kilotesla.
        double B = app.ov.magnetic ? .25 : 0;
        if (sim.magnetic != B) sim.magnetic = B;
        Stepped::update(dt);
    }

    // Sends psi and V to the GPU as textures, then draws them as two surfaces.
    void draw(const View &v) override {
        auto &r = app.r;
        r.ao = 0;
        r.exposure = 1.05f;
        r.bloom = .07f;
        const int N = Tdse::N;
        // Make the textures one time. RG32F holds the real and the imaginary part.
        if (!tp)
            for (auto [t, f] : {std::pair{&tp, GL_RG32F}, {&tv, GL_R32F}}) {
                glCreateTextures(GL_TEXTURE_2D, 1, t);
                glTextureStorage2D(*t, 1, f, N, N);
                glTextureParameteri(*t, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            }
        glTextureSubImage2D(tp, 0, 0, 0, N, N, GL_RG, GL_FLOAT, sim.psi.data());
        if (potDirty) {
            potDirty = false;
            glTextureSubImage2D(tv, 0, 0, 0, N, N, GL_RED, GL_FLOAT, sim.V.data());
        }
        // pk: largest |psi|^2. mx: largest |V|. Both set the vertical scale.
        float pk = 0;
        for (auto &c : sim.psi) pk = std::max(pk, std::norm(c));
        float mx = 0;
        for (float q : sim.V) mx = std::max(mx, std::abs(q));
        // The wave spreads and its peak falls. A moving average prevents sudden changes of the height.
        smooth = smooth > 0 ? smooth + (pk - smooth) * .08f : pk;
        float gain = float(9 * height) / std::max(std::max(smooth, pk * .6f), 1e-7f);
        // No vertex buffer: the vertex shader makes the grid from the vertex number.
        glBindVertexArray(0);
        wave.use();
        wave.set("uEye", vec3(v.eye));
        wave.set("uL", float(sim.L));
        wave.set("uGain", gain);
        wave.set("uPotGain", mx > 0 ? 4 / mx : 0);
        glBindTextureUnit(0, tp);
        glBindTextureUnit(1, tv);
        static GLuint vao = 0;
        if (!vao) glCreateVertexArrays(1, &vao);
        glBindVertexArray(vao);
        wave.set("uWhat", 0);
        // 255 x 255 squares, two triangles each. uWhat 0 is the wave.
        glDrawArrays(GL_TRIANGLES, 0, 255 * 255 * 6);
        // uWhat 1 is the potential. It is transparent, thus it must not write to the depth buffer.
        glDepthMask(0);
        r.blend(1);
        wave.set("uWhat", 1);
        glDrawArrays(GL_TRIANGLES, 0, 255 * 255 * 6);
        glDepthMask(1);
        r.blend(0);
        // Each measurement leaves a bright point.
        for (auto h : hits) r.points.push_back({v.rel({h.x, h.y, .4}), 14, {3, 2.6f, 1, 1}});
        r.flush();
        if (preset == Tdse::TwoParticles && app.ov.labels) {
            app.label(v, {sim.L / 2, 0, 0}, "position of particle 1", IM_COL32(200, 210, 255, 255));
            app.label(v, {0, sim.L / 2, 0}, "position of particle 2", IM_COL32(200, 210, 255, 255));
        }
    }

    // The side panel: experiment list, parameters, measurement button and measured values.
    void panel() override {
        ui::title(app, "Experiment");
        for (int i = 0; i < Tdse::PresetCount; ++i)
            if (ImGui::Selectable(Tdse::presetName(i), preset == i)) {
                preset = i;
                start();
            }
        ui::title(app, "Parameters");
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
        ui::title(app, "Measured values");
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

// Makes the wave function scene.
ScenePtr makeWave(App &a) { return std::make_unique<WaveScene>(a); }
} // namespace qc
