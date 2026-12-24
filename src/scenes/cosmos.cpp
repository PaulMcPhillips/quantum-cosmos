// Scenes for the formation of planets, the Forge (make an object from elements), black holes and galaxy
// collisions.
#include "draw.h"
#include "planet.h"
#include "../core/life.h"
#include "../core/orbit.h"
#include <glm/gtc/type_ptr.hpp>

namespace qc {
// ============================================================ Formation
// A disc of rocks and ice becomes a planetary system. Units: au, years, solar masses.
class FormationScene : public Stepped<Accretion::State> {
public:
    Accretion sim;
    Shader sun{"planet.vert", "sun.frag"};
    int count = 1200;
    double show = 14;
    int pick = -1;
    std::map<int, std::vector<dvec3>> trails;
    int seed = 1;
    using Stepped::Stepped;

    const char *name() const override { return "Planet formation"; }

    const char *scale() const override { return "10\u00b9\u00b9 m"; }

    const char *info() const override {
        return "Rocks and ice orbit a young star. Gravity pulls them together. They collide, merge and "
               "become planets.";
    }

    Accretion::State &state() override { return sim.s; }

    double stateTime() const override { return sim.s.time; }

    double stepSize() const override { return sim.dt; }

    void advance(int k_) override { sim.step(k_); }

    // After a jump in time, the old paths are not correct.
    void restored() override {
        trails.clear();
        pick = -1;
    }

    // Makes a new disc and starts the recording.
    void start() override {
        sim.reset(count, seed);
        sim.gasDrag = .002;
        rate = 3;
        cam.minDist = .3;
        cam.maxDist = 60;
        if (!ready) {
            cam.setDist(11);
            cam.pitch = .6;
        }
        begin(1, 400);
        trails.clear();
        pick = -1;
    }

    std::string timeText(double t) const override {
        char b[40];
        snprintf(b, 40, "%.1f years", t);
        return b;
    }

    std::string rateText() const override {
        return number(rate) + " years per second" + (slow ? " (limit of the CPU)" : "");
    }

    double rateMin() const override { return .05; }

    double rateMax() const override { return 50; }

    float nearPlane() const override { return float(cam.dist * .005); }

    // Brown for rock, blue for ice.
    vec3 colour(const Accretion::P &p) const {
        return glm::mix(vec3(.55f, .3f, .17f), vec3(.45f, .65f, .9f), p.ice / .75f);
    }

    // The number of the heaviest body.
    int largest() const {
        int b = -1;
        for (int i = 0; i < int(sim.s.p.size()); ++i)
            if (b < 0 || sim.s.p[i].m > sim.s.p[b].m) b = i;
        return b;
    }

    // Draws the dust, the bodies, their orbits and the overlays.
    void draw(const View &v) override {
        auto &r = app.r;
        r.ao = 0;
        r.exposure = 1;
        r.bloom = .12f;
        auto &P = sim.s.p;
        const double ME = k::Mearth / k::Msun;
        double age = sim.s.time, clear = std::exp(-age / 160);
        for (int i = 0; i < 1500 && clear > .02; ++i) {
            Rng g{uint64_t(i) * 31 + 7};
            double R = .35 + (sim.outer + .8) * std::sqrt(g.uniform()),
                   a = g.uniform() * 2 * k::pi + 2 * k::pi * std::sqrt(sim.starMass) * age / std::pow(R, 1.5),
                   z = g.normal() * .035 * R;
            dvec3 p(R * cos(a), R * sin(a), z);
            float s = std::clamp(v.pixels(.38 * std::sqrt(R), glm::distance(p, v.eye)), 4.f, 500.f);
            vec3 c =
                glm::mix(vec3(1, .55f, .25f), vec3(.35f, .5f, .8f), float(std::clamp((R - 1.2) / 3, 0., 1.)));
            r.points.push_back({v.rel(p), s, vec4(c, float(.028 * clear / (.35 + R * .35)))});
        } // the dust and gas: it becomes thin while the planets grow
        // The limits for paths and names: only the heaviest planets get them, otherwise they hide the disc.
        std::vector<double> heavy;
        for (auto &p : P) heavy.push_back(p.m);
        std::sort(heavy.rbegin(), heavy.rend());
        auto limit = [&](size_t n) { return std::max(.05 * ME, heavy.size() > n ? heavy[n] : 0.); };
        const double named = limit(8), traced = limit(16);
        for (size_t i = 0; i < P.size(); ++i) {
            auto &p = P[i];
            double R = p.radius * show * 40;
            float px = v.pixels(R, glm::distance(p.r, v.eye));
            vec3 c = colour(p);
            if (px < 1.4f)
                r.points.push_back({v.rel(p.r), 5 + 3 * std::sqrt(px), vec4(c, 1.5f)});
            else
                r.spheres.push_back({v.rel(p.r), float(R), vec4(c, 1), .05f});
            if (p.m > named) {
                char b[64];
                snprintf(b, 64, "%.2f Earth masses", p.m / ME);
                if (px > 1.5f) app.label(v, p.r, b, IM_COL32(200, 215, 235, 230));
            }
        }
        if (app.ov.paths) {
            for (size_t i = 0; i < P.size(); ++i)
                if (P[i].m > traced) {
                    auto e = elementsFromState(4 * k::pi * k::pi * sim.starMass, P[i].r, P[i].v);
                    if (e.e >= 1) continue;
                    dvec3 a, b;
                    orbitAxes(e.i, e.node, e.peri, a, b);
                    vec3 last;
                    vec4 c(colour(P[i]) * 1.3f, .55f);
                    for (int q = 0; q <= 96; ++q) {
                        double E = q * 2 * k::pi / 96;
                        vec3 x = v.rel(e.a * ((cos(E) - e.e) * a + std::sqrt(1 - e.e * e.e) * sin(E) * b));
                        if (q) r.line(last, x, c, c, 1.4f);
                        last = x;
                    }
                }
        }
        auto ring = [&](double R, vec4 c, const char *t) {
            vec3 l;
            for (int q = 0; q <= 128; ++q) {
                double a = q * 2 * k::pi / 128;
                vec3 x = v.rel({R * cos(a), R * sin(a), 0});
                if (q) r.line(l, x, c, c, 2);
                l = x;
            }
            app.label(v, {0, R, 0}, t, ImGui::ColorConvertFloat4ToU32({c.x, c.y, c.z, 1}));
        };
        double L = starLuminosity(sim.starMass);
        if (app.ov.radiation) {
            ring(2.7 * std::sqrt(L), {.4f, .7f, 1, .8f}, "snow line: ice is solid outside");
            ring(.95 * std::sqrt(L), {.3f, 1, .4f, .8f}, "habitable zone");
            ring(1.67 * std::sqrt(L), {.3f, 1, .4f, .8f}, "");
        }
        if (app.ov.gravity) {
            const int N = 60;
            double S = 7;
            std::vector<vec3> g((N + 1) * (N + 1));
            parallelFor(
                N + 1,
                [&](int a, int b) {
                    for (int j = a; j < b; ++j)
                        for (int i = 0; i <= N; ++i) {
                            double x = (i / double(N) * 2 - 1) * S, y = (j / double(N) * 2 - 1) * S,
                                   h = sim.starMass / std::sqrt(x * x + y * y + .15);
                            for (auto &p : P)
                                if (p.m > .03 * ME)
                                    h += p.m * 8000 /
                                         std::sqrt(std::pow(x - p.r.x, 2) + std::pow(y - p.r.y, 2) + .02);
                            g[j * (N + 1) + i] = v.rel({x, y, -.55 * h - .3});
                        }
                },
                4);
            vec4 c(.25f, .5f, 1, .3f);
            for (int j = 0; j <= N; ++j)
                for (int i = 0; i <= N; ++i) {
                    if (i < N) r.line(g[j * (N + 1) + i], g[j * (N + 1) + i + 1], c, c, 1);
                    if (j < N) r.line(g[j * (N + 1) + i], g[(j + 1) * (N + 1) + i], c, c, 1);
                }
        }
        if (app.ov.magnetic)
            for (int q = 0; q < 10; ++q)
                for (double S : {.5, .9, 1.4}) {
                    vec3 l;
                    for (int i = 0; i <= 40; ++i) {
                        double th = .12 + i * (k::pi - .24) / 40, R = S * sin(th) * sin(th),
                               a = q * k::pi / 5;
                        vec3 x = v.rel({R * sin(th) * cos(a), R * sin(th) * sin(a), R * cos(th)});
                        if (i) r.line(l, x, {.4f, .6f, 1, .5f}, {.4f, .6f, 1, .5f}, 1.3f);
                        l = x;
                    }
                }
        r.flush();
        drawStar(app, sun, v, {0, 0, 0}, .06 * std::pow(sim.starMass, .8), starTemperature(sim.starMass),
                 1.6f, mat3(1), 0);
    }

    // The menu on the right side.
    void panel() override {
        const double ME = k::Mearth / k::Msun;
        ui::title(app, "Disc");
        ui::row("Bodies", "%d", int(sim.s.p.size()));
        ui::row("Planets", "%d", sim.planets());
        ImGui::SetItemTooltip("Bodies with more than 0.05 Earth masses that grew from three or more bodies");
        bool c = ui::slideI("Number of bodies at the start", &count, 200, 3000);
        c |= ui::slide("Mass of the solids (Earth masses)", &sim.discMass, .5, 60, "%.1f", true);
        c |= ui::slide("Mass of the star (Sun = 1)", &sim.starMass, .1, 3, "%.2f");
        c |= ui::slide("Outer edge (au)", &sim.outer, 2, 15, "%.1f");
        if (c) start();
        if (ImGui::Button("New random disc", {-1, 0})) {
            ++seed;
            start();
        }
        ui::title(app, "Speed-up");
        ui::slide("Collision size factor", &sim.sizeFactor, 1, 600, "%.0f", true);
        ui::note("Real planets need 10 to 100 million years to form. A larger collision size makes the same "
                 "process much faster. This method is usual in research. The value 1 is the real size.");
        ui::slide("Gas drag", &sim.gasDrag, 0, .2, "%.3f");
        ui::slide("Size of the bodies on the screen", &show, 1, 60, "%.0f", true);
        ui::title(app, "Largest bodies");
        std::vector<int> id(sim.s.p.size());
        for (size_t i = 0; i < id.size(); ++i) id[i] = int(i);
        std::partial_sort(id.begin(), id.begin() + std::min<size_t>(8, id.size()), id.end(),
                          [&](int a, int b) { return sim.s.p[a].m > sim.s.p[b].m; });
        if (ImGui::BeginTable("p", 4, ImGuiTableFlags_RowBg)) {
            for (const char *h : {"Mass (E)", "au", "Ice", "Bodies"}) ImGui::TableSetupColumn(h);
            ImGui::TableHeadersRow();
            for (size_t i = 0; i < std::min<size_t>(8, id.size()); ++i) {
                auto &p = sim.s.p[id[i]];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%.3f", p.m / ME);
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", glm::length(p.r));
                ImGui::TableNextColumn();
                ImGui::Text("%.0f %%", p.ice * 100);
                ImGui::TableNextColumn();
                ImGui::Text("%d", p.count);
            }
            ImGui::EndTable();
        }
        if (ImGui::Button("Examine the largest body in the Forge", {-1, 0})) {
            int i = largest();
            if (i >= 0) {
                auto &p = sim.s.p[i];
                double w = p.ice;
                CustomBody b;
                b.massKg = p.m * k::Msun;
                b.name = "New planet";
                b.mix = {{"Fe", .32 * (1 - w)},
                         {"O", .30 * (1 - w) + .888 * w},
                         {"Si", .17 * (1 - w)},
                         {"Mg", .15 * (1 - w)},
                         {"H", .112 * w}};
                app.toForge = b;
                app.go(SceneForge);
            }
        }
    }

    void overlayNote() override {
        if (app.ov.radiation)
            ui::note("Radiation: the light of the star sets the snow line and the habitable zone.");
        if (app.ov.gravity)
            ui::note("Gravity: the depth of the net shows the gravitational potential. The planets are shown "
                     "with more depth.");
        if (app.ov.magnetic) ui::note("Magnetic: the dipole field of the young star.");
    }
};

// The main program makes the scenes of this file with functions like this one.
ScenePtr makeFormation(App &a) { return std::make_unique<FormationScene>(a); }

// ============================================================ Forge
// Makes one object from elements. composeObject() in core/cosmic.cpp decides what it becomes.
class ForgeScene : public Scene {
public:
    PlanetPainter planet;
    Shader sun{"planet.vert", "sun.frag"}, hole{"full.vert", "blackhole.frag"};
    // Mass (power of ten, kg), age in millions of years and mass fractions of the elements in per cent.
    double logM = std::log10(k::Mearth), age = 100;
    std::map<std::string, double> mix{{"H", 0},   {"He", 0},  {"C", .5}, {"O", 30},
                                      {"Mg", 15}, {"Si", 16}, {"Fe", 34}};
    ObjectState obj;
    Profile prof;
    bool dirty = true;
    Burn burn;
    double burnRate = 3;
    bool burnOn = false;
    std::vector<std::array<float, 8>> hist;
    char nm[48] = "New world";
    double au = 1.5;
    using Scene::Scene;

    const char *name() const override { return "Forge"; }

    const char *scale() const override { return "10\u2076 m"; }

    const char *info() const override {
        return "Select the elements and the mass. The laws of physics decide what you get: an asteroid, a "
               "planet, a star, a white dwarf, a neutron star or a black hole.";
    }

    double now() const override { return age; }

    double tMax() const override { return 14000; }

    void seek(double t) override {
        age = std::max(t, 0.);
        dirty = true;
    }

    std::string timeText(double t) const override { return number(t) + " million years"; }

    std::string rateText() const override { return number(rate) + " million years per second"; }

    double rateMin() const override { return .01; }

    double rateMax() const override { return 1000; }

    // The objects of the "Start from" buttons: name, mass, elements, age in millions of years.
    struct Preset {
        const char *name;
        double mass;
        std::map<std::string, double> mix;
        double age;
    };

    static const std::vector<Preset> &presets() {
        // The elements in per cent: in the Sun, in the Earth, and in a planet with much water.
        static const std::map<std::string, double> solar{{"H", 71},  {"He", 27}, {"C", .3}, {"O", .8},
                                                         {"Fe", .2}, {"Si", .1}, {"Mg", .1}},
            earth{{"C", .1}, {"O", 30}, {"Mg", 15}, {"Si", 16}, {"Fe", 34}, {"H", .03}},
            wet{{"C", .1}, {"O", 50}, {"Mg", 11}, {"Si", 12}, {"Fe", 22}, {"H", 3}};
        static const std::vector<Preset> t{{"Asteroid", 1e16, earth, 100},
                                           {"Earth", k::Mearth, earth, 4600},
                                           {"Water world", 2 * k::Mearth, wet, 4600},
                                           {"Jupiter", k::Mjup, solar, 4600},
                                           {"Sun", k::Msun, solar, 4600},
                                           {"Old Sun", k::Msun, solar, 12500},
                                           {"White dwarf", k::Msun, solar, 13900},
                                           {"Blue giant", 20 * k::Msun, solar, 2},
                                           {"Neutron star", 15 * k::Msun, solar, 100},
                                           {"Black hole", 40 * k::Msun, solar, 100}};
        return t;
    }

    // Starts from one of these objects.
    void choose(int i) override {
        auto &q = presets()[std::clamp(i, 0, int(presets().size()) - 1)];
        preset(q.mass, q.mix);
        age = q.age;
    }

    // Sets the mass and the elements.
    void preset(double m, const std::map<std::string, double> &x) {
        logM = std::log10(m);
        for (auto &[a, b] : mix) b = x.count(a) ? x.at(a) : 0;
        dirty = true;
    }

    // Shows an object with the mass of the Earth first.
    void start() override {
        rate = 20;
        playing = false;
        cam.minDist = 1.15;
        cam.maxDist = 40;
        cam.setDist(3.6);
        cam.pitch = .25;
    }

    // Takes an object from planet formation, calculates the structure again if a slider moved,
    // and burns fuel in the star core.
    void update(double dt) override {
        if (app.toForge) {
            auto b = *app.toForge;
            app.toForge.reset();
            std::map<std::string, double> m;
            for (auto &[a, c] : b.mix) m[a] = c * 100;
            preset(b.massKg, m);
            age = 100;
        }
        if (playing) {
            age = std::min(age + rate * dt, tMax());
            dirty = true;
        }
        if (dirty) {
            dirty = false;
            std::vector<std::pair<std::string, double>> v;
            double s = 0;
            for (auto &[a, b] : mix) s += b;
            for (auto &[a, b] : mix) v.push_back({a, s > 0 ? b / s : 0});
            obj = composeObject(std::pow(10, logM), v, age);
            prof = obj.mass < .0124 * k::Msun ? planetStructure(obj.mass, obj.layers) : Profile{};
        }
        if (burnOn) {
            burn.advance(std::pow(10, burnRate) * dt);
            hist.push_back({});
            for (int i = 0; i < 8; ++i) hist.back()[i] = float(burn.x[i]);
            if (hist.size() > 400) hist.erase(hist.begin());
        }
    }

    // Selects the shader for the type of object: black hole, star or planet.
    void draw(const View &v) override {
        auto &r = app.r;
        r.ao = 0;
        r.exposure = 1;
        r.bloom = .1f;
        bool star = obj.kind.find("star") != std::string::npos || obj.kind.find("dwarf") != std::string::npos;
        if (obj.kind.find("Dwarf") == 0) star = false;
        if (obj.kind == "Neutron star") star = true;
        glDisable(GL_DEPTH_TEST);
        hole.use();
        bool bh = obj.kind == "Black hole";
        hole.set("uEye", bh ? vec3(v.eye) * 3.2f : vec3(v.eye) * 1000.f);
        hole.set("uTime", float(app.wall * 6));
        hole.set("uDiscIn", 3.f);
        hole.set("uDiscOut", 11.f);
        hole.set("uTemp", 7000.f);
        hole.set("uDiscOn", bh ? .8f : 0.f);
        hole.set("uJet", 0.f);
        hole.set("uLensing", bh ? 1.f : 0.f);
        hole.set("uSky", bh ? 1.f : star ? .35f : .10f); // near a bright object the stars look faint
        hole.set("uDoppler", 1.f);
        hole.set("uBodies", 0);
        if (bh) r.exposure = .5f;
        if (bh)
            r.fullscreen();
        else { sky(v); }
        glEnable(GL_DEPTH_TEST);
        if (bh) return;
        if (star) {
            r.exposure = .62f;
            r.bloom = .05f;
            r.contrast = 1.1f;
            drawStar(app, sun, v, {0, 0, 0}, 1, obj.temperature, 1.1f, mat3(1), 0);
            if (app.ov.magnetic) field(v);
            r.flush();
            return;
        }
        PlanetLook p;
        p.centre = vec3(-v.eye);
        p.sun = glm::normalize(vec3(.8f, -.55f, .28f));
        float a = float(app.wall * .05);
        p.rot[0] = {std::cos(a), std::sin(a), 0};
        p.rot[1] = {-std::sin(a), std::cos(a), 0};
        p.flat = obj.layers.gas > .5 ? .05f : .003f;
        bool gas = obj.layers.gas > .02, ocean = obj.layers.water > .1, rocky = !gas && !ocean,
             air = gas || (obj.mass > 2e24);
        p.colour = gas ? (obj.layers.gas > .5 ? vec3(.8f, .66f, .5f) : vec3(.3f, .55f, .8f))
                       : vec3(.42f, .36f, .31f) + vec3(.25f, -.04f, -.1f) * float(obj.layers.iron);
        // Water without air is ice. Dust makes it a little darker and warmer, as on the moon Ganymede.
        if (ocean && !air && !gas)
            p.colour =
                glm::mix(p.colour, vec3(.74f, .75f, .76f), std::min(1.f, float(obj.layers.water) * 1.3f));
        p.airHeight = gas ? .0012f : .0016f;
        p.airDensity = air ? (gas ? .4f : 1.f) : 0.f;
        p.ozone = obj.layers.water > .0002 ? 1.f : 0.f;
        p.seed = float(int(logM * 10) % 17) + 2.f;
        p.light = gas ? .8f : air ? 1.f : .8f;
        p.kind = gas ? 2.f : air && obj.layers.water > .0002 ? 1.f : air && rocky ? .8f : 0.f;
        p.craters = !air;
        r.exposure = 1.15f;
        r.bloom = .02f;
        r.contrast = 1.18f;
        planet.draw(r, p);
        if (app.ov.magnetic && obj.layers.iron + obj.layers.gas > .1) field(v);
        r.flush();
    }

    void sky(const View &) { app.r.fullscreen(); }

    // Dipole field lines: r = L sin^2(theta).
    void field(const View &v) {
        for (int q = 0; q < 12; ++q)
            for (double S : {1.6, 2.4, 3.6}) {
                vec3 l;
                for (int i = 0; i <= 48; ++i) {
                    double t0 = std::asin(std::sqrt(1 / S)), th = t0 + i * (k::pi - 2 * t0) / 48,
                           R = S * sin(th) * sin(th), a = q * k::pi / 6;
                    vec3 x = v.rel({R * sin(th) * cos(a), R * sin(th) * sin(a), R * cos(th)});
                    if (i) app.r.line(l, x, {.35f, .6f, 1, .6f}, {.35f, .6f, 1, .6f}, 1.5f);
                    l = x;
                }
            }
    }

    // Results, sliders for the elements, layers, and the burning of a star core.
    void panel() override {
        ui::title(app, obj.kind.c_str());
        ui::note(obj.phase.c_str());
        double M = obj.mass;
        ui::row("Mass", "%s kg", number(M).c_str());
        if (M > .01 * k::Msun)
            ui::row("", "%.4g Suns", M / k::Msun);
        else
            ui::row("", "%s Earths", number(M / k::Mearth).c_str());
        ui::row("Radius", "%s km", number(obj.radius / 1000).c_str());
        ui::row("Mean density", "%s kg/m\u00b3", number(obj.rho).c_str());
        ui::row("Temperature", "%s K", number(obj.temperature).c_str());
        ui::row("Surface gravity", "%s m/s\u00b2", number(k::G * M / obj.radius / obj.radius).c_str());
        ui::row("Escape speed", "%s km/s",
                number(std::min(k::c, std::sqrt(2 * k::G * M / obj.radius)) / 1000).c_str());
        if (obj.luminosity > 1e20) ui::row("Luminosity", "%s Suns", number(obj.luminosity / k::Lsun).c_str());
        ui::note(obj.detail.c_str());
        ui::title(app, "Mass and elements");
        if (ui::slide("Mass (kg, power of ten)", &logM, 12, 33, "10^%.2f")) dirty = true;
        for (auto &[e, f] : mix) {
            auto *el = app.atoms.bySymbol(e);
            ImGui::PushID(e.c_str());
            ImGui::SetNextItemWidth(-90);
            double lo = 0, hi = 100;
            if (ImGui::SliderScalar(el->name.c_str(), ImGuiDataType_Double, &f, &lo, &hi, "%.1f"))
                dirty = true;
            ImGui::PopID();
        }
        auto &L = obj.layers;
        ui::row("Layers", "metal %.0f %%, rock %.0f %%", L.iron * 100, L.rock * 100);
        ui::row("", "water %.0f %%, gas %.0f %%", L.water * 100, L.gas * 100);
        ui::title(app, "Start from");
        for (int i = 0; i < int(presets().size()); ++i) {
            if (i % 3) ImGui::SameLine();
            if (ImGui::Button(presets()[i].name, {92, 0})) choose(i);
        }
        if (!prof.r.empty()) {
            ui::title(app, "Inside the object");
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
        ui::title(app, "Send it to the solar system");
        ImGui::SetNextItemWidth(-60);
        ImGui::InputText("Name", nm, 48);
        ui::slide("Distance from the Sun (au)", &au, .1, 60, "%.2f", true);
        if (ImGui::Button("Put it in orbit", {-1, 0})) {
            app.toUniverse = CustomBody{nm,
                                        obj.mass,
                                        obj.radius / 1000,
                                        obj.temperature,
                                        obj.luminosity,
                                        obj.kind + "|" + std::to_string(au),
                                        {}};
            app.go(SceneUniverse);
        }
        ui::note(
            "The N-body calculation includes your object. A heavy object changes the orbits of all planets.");
        ui::title(app, "Make elements in a star core");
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

// Makes the scene "Forge".
ScenePtr makeForge(App &a) { return std::make_unique<ForgeScene>(a); }

// ============================================================ Black hole
// A star that falls around the black hole. Units: r in horizon radii, time in horizon radius / c.
struct Probe {
    dvec3 r, v;
    double radius;
    vec3 colour;
    bool lost;
};

struct ProbeState {
    std::vector<Probe> p;
    double time = 0;
};

// A black hole that does not rotate (Schwarzschild). The shader follows each light ray backward.
class BlackHoleScene : public Stepped<ProbeState> {
public:
    ProbeState s;
    Shader hole{"full.vert", "blackhole.frag"};
    double logM = std::log10(4.297e6), disc = 1, discOut = 13, temp = 6500, lens = 1, dopp = 1, dist = 9,
           speed = 1;
    std::vector<std::vector<dvec3>> trail;
    GLuint fbo = 0, tex = 0;
    int fw = 0, fh = 0;
    Shader blit{"full.vert", "blit.frag"};
    int captured = 0;
    using Stepped::Stepped;

    const char *name() const override { return "Black hole"; }

    const char *scale() const override { return "10\u00b9\u2070 m"; }

    const char *info() const override {
        return "Each pixel follows a light ray through curved space (Schwarzschild metric). The disc looks "
               "bent because the gravity bends the light from behind the hole. One side is brighter because "
               "the gas moves toward you.";
    }

    ProbeState &state() override { return s; }

    double stateTime() const override { return s.time; }

    double stepSize() const override { return .05; }

    // Moves the stars. The number of sub-steps increases near the horizon.
    void advance(int n) override {
        for (int c = 0; c < n; ++c) {
            for (auto &p : s.p) {
                if (p.lost) continue;
                double L2 = glm::dot(glm::cross(p.r, p.v), glm::cross(p.r, p.v));
                auto acc = [&](dvec3 r) {
                    double q = glm::length(r);
                    return -.5 * r / (q * q * q) * (1 + 3 * L2 / (q * q));
                };
                int sub = std::max(1, int(.4 / std::pow(glm::length(p.r) / 8, 1.5)));
                double h = .05 / sub;
                for (int i = 0; i < sub; ++i) {
                    p.v += .5 * h * acc(p.r);
                    p.r += h * p.v;
                    p.v += .5 * h * acc(p.r);
                    if (glm::length(p.r) < 1.02) {
                        p.lost = true;
                        ++captured;
                        break;
                    }
                }
            }
            s.time += .05;
        }
    } // exact geodesic of a mass in proper time: a = -GM/r^2 (1 + 3 L^2 / r^2 c^2)

    // Adds a star. The factor f is 1 for the relativistic circular orbit.
    void add(double r, double f, double incl, vec3 c, double size) {
        if (s.p.size() >= 6) s.p.erase(s.p.begin());
        double v = f * std::sqrt(.5 / r / (1 - 1.5 / r));
        s.p.push_back({{r, 0, 0}, dvec3(0, cos(incl), sin(incl)) * v, size, c, false});
        trail.assign(s.p.size(), {});
    }

    // Two stars orbit the hole at the start.
    void start() override {
        s = {};
        captured = 0;
        add(9, 1, .35, {1, .75f, .4f}, .55);
        add(17, .8, -.5, {.45f, .65f, 1}, .8);
        rate = 12;
        cam.minDist = 1.8;
        cam.maxDist = 200;
        if (!ready) {
            cam.setDist(22);
            cam.pitch = .16;
            cam.fov = .85;
        }
        begin(10, 3000);
        trail.assign(s.p.size(), {});
    }

    // Radius of the event horizon: 2.95 km for each solar mass.
    double rsKm() const { return 2.95325 * std::pow(10, logM); }

    // One unit of simulation time in seconds.
    double unit() const { return rsKm() / k::c_km; }

    std::string timeText(double t) const override { return number(t * unit()) + " s"; }

    std::string rateText() const override { return number(rate * unit()) + " s per second"; }

    double rateMin() const override { return .5; }

    double rateMax() const override { return 300; }

    void restored() override { trail.assign(s.p.size(), {}); }

    // Saves the path of each star for the trails.
    void update(double dt) override {
        Stepped::update(dt);
        if (trail.size() != s.p.size()) trail.assign(s.p.size(), {});
        for (size_t i = 0; i < s.p.size(); ++i) {
            auto &t = trail[i];
            if (playing && !s.p[i].lost && (t.empty() || glm::distance(t.back(), s.p[i].r) > .15))
                t.push_back(s.p[i].r);
            if (t.size() > 900) t.erase(t.begin());
        }
    }

    // The hole at 2/3 resolution, then the trails and the net of curved space.
    void draw(const View &v) override {
        auto &r = app.r;
        r.ao = 0;
        r.exposure = 1;
        r.bloom = .09f;
        int w = std::max(1, r.w * 2 / 3), h = std::max(1, r.h * 2 / 3);
        if (w != fw || h != fh) {
            if (tex) glDeleteTextures(1, &tex);
            if (!fbo) glCreateFramebuffers(1, &fbo);
            glCreateTextures(GL_TEXTURE_2D, 1, &tex);
            glTextureStorage2D(tex, 1, GL_RGBA16F, w, h);
            glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, tex, 0);
            fw = w;
            fh = h;
        } // 2/3 resolution keeps the frame rate high
        GLuint old = sceneFbo();
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glViewport(0, 0, w, h);
        View lo = v;
        r.uploadFrame(lo);
        glDisable(GL_DEPTH_TEST);
        hole.use();
        hole.set("uEye", vec3(v.eye));
        hole.set("uTime", float(s.time));
        hole.set("uDiscIn", 3.f);
        hole.set("uDiscOut", float(discOut));
        hole.set("uTemp", float(temp));
        hole.set("uDiscOn", float(disc));
        hole.set("uJet", app.ov.magnetic ? 1.f : 0.f);
        hole.set("uLensing", float(lens));
        hole.set("uSky", .8f);
        hole.set("uDoppler", float(dopp));
        vec4 b[6], c[6];
        int n = 0;
        for (auto &p : s.p)
            if (!p.lost) {
                b[n] = vec4(vec3(p.r), p.radius);
                c[n++] = vec4(p.colour, 2.2f);
            }
        hole.set("uBodies", n);
        if (n) {
            hole.set("uBody", b, n);
            hole.set("uBodyCol", c, n);
        }
        r.fullscreen();
        glBindFramebuffer(GL_FRAMEBUFFER, old);
        glViewport(0, 0, r.w, r.h);
        blit.use();
        glBindTextureUnit(0, tex);
        r.fullscreen();
        if (app.ov.paths)
            for (size_t i = 0; i < trail.size() && i < s.p.size(); ++i)
                for (size_t j = 1; j < trail[i].size(); ++j) {
                    float f = float(j) / trail[i].size() * .6f;
                    dvec3 a = trail[i][j - 1], q = trail[i][j];
                    dvec3 m = q - v.eye;
                    double along = glm::dot(-v.eye, glm::normalize(m));
                    if (glm::length(m) > along && glm::length(glm::cross(v.eye, glm::normalize(m))) < 2.6)
                        continue;
                    r.line(v.rel(a), v.rel(q), vec4(s.p[i].colour, f), vec4(s.p[i].colour, f), 1.6f);
                }
        if (app.ov.gravity) {
            auto z = [](double R) { return 2 * std::sqrt(std::max(R - 1, 0.)) - 11; };
            vec4 c2(.3f, .55f, 1, .45f);
            for (int q = 0; q < 36; ++q) {
                double a = q * k::pi / 18;
                vec3 l;
                for (int i = 0; i <= 40; ++i) {
                    double R = 1 + 24 * std::pow(i / 40., 2);
                    vec3 x = v.rel({R * cos(a), R * sin(a), z(R)});
                    if (i) r.line(l, x, c2, c2, 1.2f);
                    l = x;
                }
            }
            for (int i = 0; i <= 14; ++i) {
                double R = 1 + 24 * std::pow(i / 14., 2);
                vec3 l;
                for (int q = 0; q <= 72; ++q) {
                    double a = q * k::pi / 36;
                    vec3 x = v.rel({R * cos(a), R * sin(a), z(R)});
                    if (q) r.line(l, x, c2, c2, 1.2f);
                    l = x;
                }
            }
        }
        r.flush();
        glEnable(GL_DEPTH_TEST);
        if (app.ov.labels)
            for (size_t i = 0; i < s.p.size(); ++i)
                if (!s.p[i].lost) {
                    char t[64];
                    snprintf(t, 64, "star %d: %.2f c", int(i + 1),
                             glm::length(s.p[i].v) / std::sqrt(1 + glm::dot(s.p[i].v, s.p[i].v)));
                    app.label(v, s.p[i].r, t, IM_COL32(220, 220, 240, 220), -14);
                }
    }

    // The image that the scene draws to.
    GLuint sceneFbo() const { return app.r.framebuffer(); }

    // Results and sliders for the hole, the disc and new stars.
    void panel() override {
        ui::title(app, "Black hole");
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
        ui::title(app, "Your position");
        double R = cam.dist;
        ui::row("Distance", "%.2f horizon radii", R);
        ui::row("Your clock runs at", "%.1f %%", 100 * std::sqrt(std::max(0., 1 - 1 / R)));
        ui::title(app, "Disc of hot gas");
        ui::slide("Brightness", &disc, 0, 3, "%.2f");
        ui::slide("Outer edge", &discOut, 4, 30, "%.1f");
        ui::slide("Temperature (K)", &temp, 1500, 30000, "%.0f", true);
        ui::slide("Light bending (1 = real)", &lens, 0, 1, "%.2f");
        ui::slide("Doppler effect (1 = real)", &dopp, 0, 1, "%.2f");
        ui::title(app, "Send a star");
        ui::slide("Start distance", &dist, 3.2, 30, "%.1f");
        ui::slide("Speed (1 = circular orbit)", &speed, 0, 1.35, "%.2f");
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

// Makes the scene "Black hole".
ScenePtr makeBlackHole(App &a) { return std::make_unique<BlackHoleScene>(a); }

// ============================================================ Galaxies
// Positions (kpc) with mass, velocities with the star type, and time in millions of years.
struct GalState {
    std::vector<vec4> pos, vel;
    double time = 0;
};

// Galaxies from many particles. The GPU adds the gravity of all pairs, thus the work is N squared.
class MergerScene : public Stepped<GalState> {
public:
    GalState cpu;
    Shader comp{"nbody.comp"}, pts{"nbody.vert", "stars.frag"};
    GLuint buf[3] = {}, vao = 0;
    int N = 40960, preset = 0;
    double t = 0, bright = 1, dtM = 2, soft = .35, gScale = 1;
    bool halo = false, speedCol = false;
    static constexpr double G = .044985, KMS = .00102271; // kpc^3 / (1e10 Msun Myr^2); km/s in kpc/Myr
    using Stepped::Stepped;

    const char *name() const override { return "Galaxies"; }

    const char *scale() const override { return "10\u00b2\u00b2 m"; }

    static constexpr const char *names[] = {"Milky Way and Andromeda", "One spiral galaxy",
                                            "A gas cloud makes a galaxy", "Small galaxy falls in"};

    const char *info() const override {
        static const char *n[] = {
            "In approximately 4 to 10 billion years our galaxy and the Andromeda galaxy can merge. Each "
            "point is the mass of millions of stars.",
            "A disc of stars in a halo of dark matter. Its own gravity makes spiral arms and a bar.",
            "A cloud that rotates slowly collapses under its own gravity and makes a galaxy.",
            "A large galaxy tears a small galaxy into long streams of stars."};
        return n[preset];
    }

    // Copies the particles from the GPU to the CPU, for the recorder.
    GalState &state() override {
        cpu.pos.resize(N);
        cpu.vel.resize(N);
        glMemoryBarrier(GL_ALL_BARRIER_BITS);
        glGetNamedBufferSubData(buf[0], 0, N * 16, cpu.pos.data());
        glGetNamedBufferSubData(buf[1], 0, N * 16, cpu.vel.data());
        cpu.time = t;
        return cpu;
    }

    double stateTime() const override { return t; }

    double stepSize() const override { return dtM; }

    // Copies the particles from the CPU to the GPU and calculates the first forces.
    void push() {
        glNamedBufferSubData(buf[0], 0, N * 16, cpu.pos.data());
        glNamedBufferSubData(buf[1], 0, N * 16, cpu.vel.data());
        t = cpu.time;
        std::vector<vec4> z(N, vec4(0));
        glNamedBufferSubData(buf[2], 0, N * 16, z.data());
        pass(1, 0);
    }

    void seek(double x) override {
        x = std::max(0., x);
        if (x < t) {
            double at;
            if (auto *s = rec.rewind(x, at)) {
                cpu = *s;
                push();
            }
        }
        target = x > t + dtM ? x : -1;
    }

    // Runs the compute shader one time. Pass 0: half kick and drift. Pass 1: forces and second half kick.
    void pass(int p, double dt) {
        comp.use();
        comp.set("uN", N);
        comp.set("uPass", p);
        comp.set("uDt", float(dt));
        comp.set("uSoft2", float(soft * soft));
        comp.set("uG", float(G * gScale));
        for (int i = 0; i < 3; ++i) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, i, buf[i]);
        glDispatchCompute((N + 255) / 256, 1, 1);
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
    }

    void advance(int n) override {
        for (int i = 0; i < n; ++i) {
            pass(0, dtM);
            pass(1, dtM);
            t += dtM;
        }
        glFinish();
    } // glFinish: the time limit must include the GPU work

    void galaxy(int first, int n, double M, double Rd, dvec3 c, dvec3 vel, dvec3 axis, int type,
                Rng &g) { // exponential disc 5 %, bulge 1.5 %, dark halo (Hernquist) 93.5 %
        double fh = .935, a = Rd * 8;
        int nh = int(n * .42), nb = int(n * .1), nd = n - nh - nb;
        axis = glm::normalize(axis);
        dvec3 e1 = glm::normalize(glm::cross(axis, std::abs(axis.z) < .9 ? dvec3(0, 0, 1) : dvec3(1, 0, 0))),
              e2 = glm::cross(axis, e1);
        auto enc = [&](double r) {
            double x = r / Rd;
            return M * (fh * r * r / ((r + a) * (r + a)) + .05 * (1 - (1 + x) * std::exp(-x)) +
                        .015 * r * r / ((r + .5) * (r + .5)));
        };
        for (int i = 0; i < n; ++i) {
            dvec3 p, v;
            double m;
            int ty;
            if (i < nh) {
                double u = std::sqrt(g.uniform() * .7), r = a * u / (1 - u);
                p = g.direction() * r;
                double s = std::sqrt(G * enc(r) / r / 2.6);
                v = dvec3(g.normal(), g.normal(), g.normal()) * s;
                m = M * fh * .7 / nh;
                ty = 0;
            } else if (i < nh + nb) {
                double u = std::sqrt(g.uniform() * .8), r = .5 * u / (1 - u);
                p = g.direction() * r;
                double s = std::sqrt(G * enc(r) / std::max(r, .1) / 3);
                v = dvec3(g.normal(), g.normal(), g.normal()) * s;
                m = M * .015 / nb;
                ty = 2;
            } else {
                double r;
                do r = -Rd * std::log((1 - g.uniform()) * (1 - g.uniform()));
                while (r > Rd * 6);
                double an = g.range(0, 2 * k::pi), z = g.normal() * Rd * .07,
                       vc = std::sqrt(G * enc(r) * r * r / std::pow(r * r + soft * soft, 1.5)), sg = .13 * vc;
                p = e1 * (r * cos(an)) + e2 * (r * sin(an)) + axis * z;
                v = (e2 * cos(an) - e1 * sin(an)) * (vc * .985 + g.normal() * sg * .7) +
                    (e1 * cos(an) + e2 * sin(an)) * (g.normal() * sg) + axis * (g.normal() * sg * .5);
                m = M * .05 / nd;
                ty = g.uniform() < .22 ? 4 : type;
            }
            cpu.pos[first + i] = vec4(vec3(p + c), float(m));
            cpu.vel[first + i] = vec4(vec3(v + vel), float(ty));
        }
    }

    void choose(int i) override {
        preset = i;
        start();
    }

    vec3 background() const override { return {.0012f, .0014f, .0025f}; }

    // Makes the particles of the selected experiment.
    void start() override {
        if (!vao) glCreateVertexArrays(1, &vao);
        for (auto &b : buf) {
            if (b) glDeleteBuffers(1, &b);
            glCreateBuffers(1, &b);
            glNamedBufferData(b, N * 16, nullptr, GL_DYNAMIC_COPY);
        }
        cpu.pos.assign(N, vec4(0));
        cpu.vel.assign(N, vec4(0));
        cpu.time = 0;
        Rng g{uint64_t(preset * 100 + 7)};
        dtM = 2;
        double view = 60;
        if (preset == 0) {
            double M1 = 100, M2 = 130, D = 130;
            double v = std::sqrt(2 * G * (M1 + M2) / D) * .92;
            galaxy(0, N / 2, M1, 2.9, {-D * .565, 0, 0}, dvec3(v * .565, v * .05, 0), {.2, -.6, .8}, 1, g);
            galaxy(N / 2, N - N / 2, M2, 4.2, {D * .435, 0, 0}, dvec3(-v * .435, -v * .04, 0), {-.5, .3, .8},
                   3, g);
            view = 135;
        } else if (preset == 1) {
            galaxy(0, N, 100, 2.9, {0, 0, 0}, {0, 0, 0}, {0, 0, 1}, 1, g);
            view = 48;
        } else if (preset == 2) {
            for (int i = 0; i < N; ++i) {
                double r = 45 * std::cbrt(g.uniform());
                dvec3 p = g.direction() * r;
                double w = .62 * std::sqrt(G * 100 / std::pow(45., 3));
                int ty = i % 5 == 0 ? 4 : i % 3 == 0 ? 6 : 1;
                dvec3 v = dvec3(-p.y, p.x, 0) * w + dvec3(g.normal(), g.normal(), g.normal()) * (18 * KMS);
                cpu.pos[i] = vec4(vec3(p), 100.f / N);
                cpu.vel[i] = vec4(vec3(v), float(ty));
            }
            view = 130;
        } else {
            int n = N * 4 / 5;
            galaxy(0, n, 100, 2.9, {0, 0, 0}, {0, 0, 0}, {0, 0, 1}, 1, g);
            galaxy(n, N - n, 5, 1.0, {42, 0, 12}, dvec3(-20, 95, 30) * KMS, {1, .3, .2}, 3, g);
            view = 100;
        }
        push();
        rate = 60;
        cam.minDist = 2;
        cam.maxDist = 900;
        cam.setDist(view);
        cam.pitch = .7;
        begin(40, preset == 0 ? 6000 : 4000, 160);
    }

    std::string timeText(double x) const override {
        char b[48];
        snprintf(b, 48, "%.0f million years", x);
        return b;
    }

    std::string rateText() const override {
        return number(rate) + " million years per second" + (slow ? " (limit of the GPU)" : "");
    }

    double rateMin() const override { return 1; }

    double rateMax() const override { return 1000; }

    // Draws two light points for each particle: a small one, and a large one that is soft and weak. Each
    // particle stands for millions of stars, thus its light fills the space between the particles.
    void draw(const View &v) override {
        auto &r = app.r;
        r.ao = 0;
        r.exposure = 1;
        r.bloom = .22f;
        glDepthMask(0);
        r.blend(2);
        pts.use();
        pts.set("uEye", vec3(v.eye));
        // One galaxy with all the particles is two times as dense as a pair, thus each particle gets less
        // light.
        double share = preset == 1 || preset == 3 ? .5 : 1;
        pts.set("uBright", float(bright * share * .3 * std::sqrt(24576. / N)));
        pts.set("uHalo", halo || app.ov.gravity ? .5f : 0.f);
        pts.set("uColour", int(speedCol));
        // Size of an object of 1 kpc at a distance of 1 kpc, in pixels
        pts.set("uPix", float(r.h / 2. / std::tan(cam.fov / 2)));
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buf[0]);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, buf[1]);
        glBindVertexArray(vao);
        // First the soft light of the stars that are too small to see, then the points.
        for (int glow = 1; glow >= 0; --glow) {
            pts.set("uGlow", glow);
            glDrawArrays(GL_POINTS, 0, N);
        }
        glDepthMask(1);
        r.blend(0);
    }

    // Start state and parameters.
    void panel() override {
        ui::title(app, "Start state");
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
        ui::title(app, "Parameters");
        if (ui::slide("Gravity (1 = real)", &gScale, 0, 3, "%.2f")) begin(40, t + 4000, 160);
        ui::slide("Softening length (kpc)", &soft, .05, 2, "%.2f");
        ui::slide("Brightness", &bright, .1, 6, "%.2f", true);
        ImGui::Checkbox("Show the dark matter", &halo);
        ImGui::Checkbox("Colour = speed", &speedCol);
        ui::note("The GPU calculates the gravity between all pairs of particles. Gas pressure and new stars "
                 "are not included. 93 % of the mass is dark matter.");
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

// Makes the scene "Galaxies".
ScenePtr makeMerger(App &a) { return std::make_unique<MergerScene>(a); }
} // namespace qc
