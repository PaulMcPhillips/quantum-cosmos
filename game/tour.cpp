#include "tour.h"
#include "engine/core/text.h"
#include "engine/ui/theme.h"
#include <algorithm>
#include <cmath>

namespace qc {
// The stops, from the smallest to the largest scale. Each text says what the picture shows.
const std::vector<Tour::Stop> &Tour::stops() {
    static const std::vector<Stop> list = {
        {SceneNucleus, -1, 9, 1.3, .8, .7, 0, nullptr, "The nucleus",
         "Six protons and six neutrons make the nucleus of carbon. The strong force holds them. Each one of "
         "them is three quarks."},
        {SceneAtom, -1, 9, 1.35, .85, .8, 0, nullptr, "The electron cloud",
         "Around the nucleus, the electrons have no path. The cloud shows where they can be. It is 100 000 "
         "times wider than the nucleus."},
        {SceneMolecules, 0, 9, 1.3, .9, .6, 0, nullptr, "Atoms make bonds",
         "Two hydrogen atoms and one oxygen atom share electrons: this is water. The same rule builds every "
         "molecule."},
        {SceneMolecules, 7, 9, 1.25, .9, .6, 0, nullptr, "The molecules of life",
         "Sugars, amino acids and the letters of the DNA. Chemistry makes all of them from six common "
         "elements."},
        {SceneProteins, 0, 13, 1.4, .85, 1.0, 0, nullptr, "A chain folds",
         "A chain of 56 amino acids moves because of heat. In a moment it finds one shape, and the shape "
         "decides its work. This is protein G."},
        {SceneProteins, 8, 13, 1.5, .9, .9, 0, nullptr, "Parts build a machine",
         "60 equal proteins float in water. They find their places and close the shell of a virus. There is "
         "no plan and no builder."},
        {SceneLife, 0, 10, 1.3, .85, .7, 0, nullptr, "The first membrane",
         "A fat molecule has a head that likes water and a tail that does not. In water, the tails hide "
         "inside, and a closed bag appears."},
        {SceneCell, 0, 13, 1.45, .8, .9, 0, nullptr, "One living cell",
         "The bacterium JCVI-syn3A has only 493 genes. 40 000 molecules and one ring of DNA work in a bag of "
         "400 nanometres."},
        {SceneCell, 1, 9, 1.2, .95, .5, 0, nullptr, "The cell divides",
         "The cell copies its DNA. Each half gets one copy, the neck closes, and two cells go away. This "
         "needs 105 minutes."},
        {SceneTissue, 0, 15, 1.5, .85, .9, 1.6, nullptr, "One egg becomes an embryo",
         "The egg divides ten times. Each cell knows only its neighbours and its own outer side. Together "
         "they make a hollow ball."},
        {SceneTissue, 3, 13, 1.35, .85, .8, 1.4, nullptr, "The first gut",
         "The lower cells make their outer side narrow. The sheet bends, goes inside, and becomes the gut. "
         "Every animal starts in this way."},
        {SceneWorm, 2, 13, 1.4, .85, 1.0, 0, nullptr, "Each cell finds its work",
         "The measured embryo of the worm C. elegans. Researchers followed all 1332 cells. The colours show "
         "nerve, skin, muscle, gut and throat."},
        {SceneWorm, 4, 11, 1.2, .95, .5, 0, nullptr, "The young worm",
         "After 14 hours the worm leaves the egg. One cell became an animal with 558 cells, and each cell "
         "knows its place."},
        {SceneEvolution, 0, 15, 1, 1, 0, 2.2, nullptr, "One tree of life",
         "People, oaks and whales are one family. Follow the roots of the old oak down to the first cells. "
         "All life comes from them."},
        {SceneUniverse, -1, 11, 1.6, .9, .6, 0, "Earth", "All of this lives here",
         "One planet with water, 150 million kilometres from its star. Its atoms come from old stars."},
        {SceneUniverse, -1, 12, 1, 2500, .4, 0, "Sun", "The solar system",
         "Eight planets around one star. The same atoms and the same laws build a planet and a worm."},
        {SceneMerger, -1, 11, 1.45, .9, .7, 0, nullptr, "Two galaxies meet",
         "Each one holds a hundred thousand million stars. From the quark to the galaxy are 37 steps of "
         "ten, and this program simulates every one of them."}};
    return list;
}

void Tour::start(App &app, bool uiNow, int from) {
    hadUi = uiNow;
    held = false;
    on = true;
    step = std::clamp(from, 0, int(stops().size()) - 1);
    t = 0;
    fade = 0;
    ready = false;
    pointer = 0;
    app.go(stops()[step].scene);
}

void Tour::finish(App &app) {
    on = false;
    app.focus.clear();
}

// Goes `by` stops forward or back. A stop that opens the same scene keeps it.
void Tour::skip(App &app, int by) {
    const int next = step + by;
    if (next < 0 || next >= int(stops().size())) return finish(app);
    step = next;
    t = 0;
    ready = false;
    app.go(stops()[step].scene);
}

// The scene of this stop is open now: choose the experiment, the clock and the camera.
void Tour::enter(App &app, Space &s) {
    const Stop &p = stops()[step];
    // The film needs the normal scene, without the year view or the flat Earth
    if (p.scene == SceneUniverse) s.cancel();
    if (p.preset >= 0) s.choose(p.preset);
    s.playing = true;
    // The tour chooses a speed for each shot, thus the automatic speed must give way.
    if (p.speed > 0) {
        s.followZoom = false;
        s.rate = std::clamp(s.rate * p.speed, s.rateMin(), s.rateMax());
    }
    base = s.cam.wantDist > 0 ? s.cam.wantDist : s.cam.dist;
    s.cam.setDist(std::clamp(base * p.near_, s.cam.minDist, s.cam.maxDist));
    ready = true;
    t = 0;
    (void)app;
}

void Tour::update(App &app, int scene, Space &s, double dt) {
    if (!on) return;
    const Stop &p = stops()[step];
    if (!ready) {
        // The main loop needs one frame to open the scene. The focus must stand before the scene starts.
        if (p.focus && app.focus != p.focus) {
            app.focus = p.focus;
            if (scene == p.scene) {
                s.start(); // the scene is already open: start it again with the new object in the middle
                s.ready = true;
            }
        }
        if (scene != p.scene) return;
        enter(app, s);
        return;
    }
    if (held) { // the space bar stops the film and the simulation
        s.playing = false;
        return;
    }
    s.playing = true;
    // A new scene needs time for its shaders and its data. Such a long frame must not jump over a stop.
    t += std::min(dt, 1 / 15.);
    // The camera goes slowly from the first distance to the second one, and it turns a little.
    const double u = std::clamp(t / p.seconds, 0., 1.);
    const double smooth = u * u * (3 - 2 * u);
    s.cam.wantDist = std::clamp(base * (p.near_ + (p.far_ - p.near_) * smooth), s.cam.minDist, s.cam.maxDist);
    s.cam.yaw += p.turn * dt / p.seconds;
    // The caption appears in half a second and disappears in the last half second.
    const double in = std::min(1., t / .5), out = std::min(1., (p.seconds - t) / .5);
    fade = std::max(0., std::min(in, out));
    if (t >= p.seconds) skip(app, 1);
}

// ---------------------------------------------------------------- the picture
// The place of a size on the ruler, 0 at 10^-15 m and 1 at 10^22 m.
static float rulerAt(double metres) {
    const double e = std::log10(std::max(1e-18, metres));
    return float(std::clamp((e + 15) / 37, 0., 1.));
}

void Tour::draw(const Space &s, float w, float h, float scale) {
    if (!on) return;
    const Stop &p = stops()[step];
    ImDrawList *d = ImGui::GetForegroundDrawList();
    const float a = float(fade);
    // ---- the caption
    const float wide = std::min(760.f * scale, w * .62f);
    const float x = (w - wide) * .5f;
    ImFont *strong = ui::fonts.strong ? ui::fonts.strong : ImGui::GetFont();
    const float big = ImGui::GetFontSize() * 1.45f, small = ImGui::GetFontSize();
    const ImVec2 size = ImGui::GetFont()->CalcTextSizeA(small, FLT_MAX, wide - 36 * scale, p.text);
    const float box = big + size.y + 34 * scale;
    const float y = h - box - 84 * scale;
    d->AddRectFilled({x, y}, {x + wide, y + box}, ui::fade(ui::col::back, .72f * a), 10 * scale);
    d->AddRect({x, y}, {x + wide, y + box}, ui::fade(ui::col::line, .8f * a), 10 * scale);
    d->AddText(strong, big, {x + 18 * scale, y + 10 * scale}, ui::fade(ui::col::text, a), p.title);
    d->AddText(ImGui::GetFont(), small, {x + 18 * scale, y + 14 * scale + big}, ui::fade(ui::col::soft, a),
               p.text, nullptr, wide - 36 * scale);
    // ---- the ruler of the sizes
    const float left = w * .12f, right = w * .88f, line = h - 52 * scale;
    d->AddLine({left, line}, {right, line}, ui::fade(ui::col::line, .9f), 2 * scale);

    // One mark for each step of ten. The named sizes carry a text.
    struct Mark {
        double metres;
        const char *name;
    };

    // The names stand at least three steps of ten from each other, thus they never touch.
    static const Mark marks[] = {{1e-15, "quark"}, {1e-10, "atom"},  {1e-6, "cell"},
                                 {1e-3, "embryo"}, {1e0, "person"},  {1e7, "planet"},
                                 {1e9, "star"},    {1e13, "system"}, {1e21, "galaxy"}};
    for (int e = -15; e <= 22; ++e) {
        const float mx = left + (right - left) * rulerAt(std::pow(10., e));
        const bool ten = e % 5 == 0;
        d->AddLine({mx, line - (ten ? 7 : 4) * scale}, {mx, line}, ui::fade(ui::col::line, ten ? 1.f : .5f),
                   1 * scale);
    }
    for (auto &m : marks) {
        const float mx = left + (right - left) * rulerAt(m.metres);
        const ImVec2 t2 = ImGui::CalcTextSize(m.name);
        d->AddText({mx - t2.x * .5f, line + 6 * scale}, ui::col::faint, m.name);
    }
    // The pointer: the width of the picture in metres. It follows the camera smoothly.
    // A flat page has no size in metres, thus the pointer then waits at the last size.
    const double now = s.flat() && pointer > 0 ? pointer : std::max(1e-18, s.cam.dist * s.metre());
    pointer = pointer <= 0 ? now : std::exp(std::log(pointer) + (std::log(now) - std::log(pointer)) * .08);
    const float px = left + (right - left) * rulerAt(pointer);
    d->AddTriangleFilled({px, line - 9 * scale}, {px - 6 * scale, line - 20 * scale},
                         {px + 6 * scale, line - 20 * scale}, ui::col::accent);
    // The size stands beside the pointer, not above it: there the caption would cover it.
    const std::string text = lengthText(pointer);
    const ImVec2 ts = ImGui::CalcTextSize(text.c_str());
    const float tx = px + 10 * scale + ts.x < right ? px + 10 * scale : px - 10 * scale - ts.x;
    d->AddText({tx, line - 24 * scale}, ui::col::text, text.c_str());
    // ---- the stops: one point for each, the done ones are bright
    const float dots = (right - left) / float(stops().size());
    for (size_t i = 0; i < stops().size(); ++i) {
        const float cx = left + dots * (i + .5f);
        d->AddCircleFilled({cx, h - 14 * scale}, (i == size_t(step) ? 4 : 2.5f) * scale,
                           i <= size_t(step) ? ui::col::accent : ui::fade(ui::col::line, .9f));
    }
    // ---- what the player can press
    const char *keys = "Esc: stop     Left, Right: another stop     Space: pause";
    const ImVec2 ks = ImGui::CalcTextSize(keys);
    d->AddText({(w - ks.x) * .5f, 12 * scale}, ui::fade(ui::col::faint, .9f), keys);
}
} // namespace qc
