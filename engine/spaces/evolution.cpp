#include "evolution.h"
#include "../core/constants.h"
#include <cmath>

namespace qc {
// A colour from a data file (0xRRGGBB, as the screen shows it) becomes linear light.
static vec3 linear(uint32_t c) {
    const vec3 q(float(c >> 16 & 255) / 255, float(c >> 8 & 255) / 255, float(c & 255) / 255);
    return glm::pow(q, vec3(2.2f));
}

static float smooth01(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

// The number of a surface in evo_life.frag
static float kindNumber(char k) {
    static const std::string order = "sfceawlbmG"; // "G" = the picture of the girls, it has its own colours
    const auto i = order.find(k);
    return i == std::string::npos ? 0.f : float(i == 9 ? 10 : i);
}

const std::vector<EvolutionSpace::Preset> &EvolutionSpace::presets() {
    static const std::vector<Preset> list = {
        {"The landscape",
         "Mountains, a plain and the sea. Each living thing here has the same first cell behind it.", ""},
        {"The first cells",
         "The roots of the oak go through the soil. Here are the first cells, bacteria and viruses.",
         "@Hadean and Archean"},
        {"The first animals", "Many cells begin to work together as one body.", "@Ediacaran"},
        {"All basic forms", "In the Cambrian, nearly all basic forms of animals appear in a short time.",
         "@Cambrian"},
        {"Onto the land", "Plants, then insects, then fish with legs leave the water.", "@Devonian"},
        {"The dinosaurs",
         "After the worst extinction of all, the reptiles rule on land, in the sea and in the air.",
         "@Triassic"},
        {"The mammals", "An asteroid ends the age of the large dinosaurs. The mammals take the empty places.",
         "@Paleogene"},
        {"Today", "The living relatives of all forms above.", "@Today"},
        {"The open questions", "What we know, what we do not know, and how evolution goes on.", "#"}};
    return list;
}

// The ends of the lines that the menu offers
static const std::pair<const char *, const char *> kLines[] = {
    {"The whole tree", ""},       {"To you: the human", "human"}, {"To the oak", "oak"},
    {"To the birds", "finch"},    {"To the blue whale", "blue"},  {"To the horse", "horse"},
    {"To the elephant", "eleph"}, {"To the bee", "bee"},          {"To the octopus", "octo"},
    {"To the shark", "white"},    {"To the mushroom", "mush"},    {"To the gut bacterium", "ecoli"}};

EvolutionSpace::EvolutionSpace(Engine &e)
    : Space(e), curveM(sizeof(Curve), {{4, 0}, {4, 16}, {4, 32}, {4, 48}, {4, 64}}, 1),
      leafM(sizeof(OakLeaf), {{4, 0}, {4, 16}}, 1),
      bodyM(sizeof(Body), {{4, 0}, {4, 16}, {4, 32}, {4, 48}, {4, 64}, {4, 80}}, 1) {
    playing = false; // the page waits for the user
    followZoom = false;
    rate = .06;
    cam.setDist(10);
}

EvolutionSpace::~EvolutionSpace() {
    for (GLuint t : {landTex, girlsTex})
        if (t) glDeleteTextures(1, &t);
    if (landFbo) glDeleteFramebuffers(1, &landFbo);
}

// Reads the data. The pictures come later, from background threads.
void EvolutionSpace::load() {
    if (loaded) return;
    loaded = true;
    const std::string folder = findPath("data/evolution");
    if (!life.load(folder)) {
        printf("Evolution: %s\n", life.fault.c_str());
        return;
    }
    lit.assign(life.forms.size(), false);
    std::vector<std::pair<std::string, bool>> files;
    for (auto &p : life.pictures) files.push_back({p.file, p.fill});
    for (auto &q : life.forms)
        // The own drawings are not in the list
        if (q.picture != "own/girls") files.push_back({q.picture, false});
    pictures = std::make_unique<LifePictures>(folder + "/pictures", files);
    girlsTex = LifePictures::colourPicture(folder + "/pictures/own/girls.png");
    oak = std::make_unique<Oak>(11);
    leafM.upload(oak->leaves.data(), oak->leaves.size(), false);
    // ---- cells that live between the stones of the soil
    const char *cells[] = {"own/coccus", "own/rod",   "own/spiro", "own/amoeba", "own/paramecium",
                           "own/diatom", "own/yeast", "own/phage", "own/cyano",  "own/hyphae"};
    Rng g{77};
    for (int i = 0; i < 900 && crumbs.size() < 130; ++i) {
        Crumb c{float(g.range(-.72, .72)), float(g.range(.06, 2.7)), float(g.range(.010, .026)),
                float(g.uniform()),        int(g.uniform() * 10),    {}};
        bool free = true; // not behind a card, and not behind another cell
        for (auto &q : life.forms)
            if (q.y < 2.4f && std::abs(q.x - .5f - c.x) < q.cardW / 2 + c.size && c.y - kTop > q.y - c.size &&
                c.y - kTop < q.y + q.cardH + c.size)
                free = false;
        if (std::abs(c.x) < .42f && std::abs(c.y - kTop + .12f) < .09f) free = false; // the title
        for (auto &b : life.bands) // not behind the title of a period
            if (c.x < .25f && c.y - kTop > b.y - .03f && c.y - kTop < b.y + .11f) free = false;
        for (auto &o : crumbs) free = free && glm::distance(vec2(o.x, o.y), vec2(c.x, c.y)) > .05f;
        if (!free) continue;
        const vec3 hue[] = {{.25f, .42f, .16f},
                            {.50f, .30f, .12f},
                            {.20f, .36f, .42f},
                            {.48f, .20f, .24f},
                            {.42f, .38f, .20f}};
        c.colour = hue[int(g.uniform() * 5)] * float(g.range(.8, 1.3));
        crumbs.push_back(c);
    }
}

void EvolutionSpace::start() {
    load();
    at = want = 0;
    zoom = 1;
    side = throwing = 0;
    playing = false;
}

void EvolutionSpace::choose(int i) {
    load();
    preset = std::clamp(i, 0, int(presets().size()) - 1);
    const std::string goal_ = presets()[preset].goal;
    playing = false;
    throwing = 0;
    want = 0;
    if (goal_ == "#")
        want = 1 + kTop + life.length + .30;
    else if (!goal_.empty())
        for (auto &b : life.bands)
            if ("@" + b.name == goal_) want = 1 + kTop + b.y - .09;
    at = want;
}

void EvolutionSpace::seek(double t) {
    at = want = std::clamp(t, 0., bottom);
    throwing = 0;
}

void EvolutionSpace::update(double dt) {
    dt = std::min(dt, .1);
    if (playing) {
        want += rate * dt;
        if (want >= bottom) want = bottom, playing = false; // the end of the page
    }
    if (!dragging && std::abs(throwing) > 1) { // the page runs on for a moment
        want -= throwing * dt / now_.column;
        throwing *= std::exp(-dt * 4);
    }
    want = std::clamp(want, 0., bottom);
    at += (want - at) * (dragging ? 1 : 1 - std::exp(-dt * 11));
    if (std::abs(want - at) < 1e-5) at = want;
    if (pictures) pictures->pump();
}

// The size of the landscape and of the column. The page stands in the part of the picture that no menu
// covers.
EvolutionSpace::Page EvolutionSpace::measure(const View &v, double z) const {
    const float w = float(v.w), h = float(v.h);
    const vec4 c = engine.covered * engine.r.renderScale; // left, top, right, bottom
    const float room = std::max(w - c.x - c.z, w * .35f);
    Page p;
    p.h = h;
    p.top = c.y, p.low = h - c.w;
    p.column = std::min(room * .97f, h * 1.55f) * float(z);
    const float middle = c.x + room / 2;
    // The texture of the landscape must reach both edges of the window.
    const float reach = std::max(middle, w - middle) / (kWide.x - .01f);
    p.land = std::max(std::min(room * 1.1f, h * 1.78f), reach) * float(z);
    p.middle = middle + float(side);
    return p;
}

double EvolutionSpace::pixels(double t, const Page &p) const {
    const double land = kLand * p.land;
    return t < 1 ? t * land : land + (t - 1) * p.column;
}

double EvolutionSpace::placeOf(double y, const Page &p) const {
    const double land = kLand * p.land;
    return y < land ? y / land : 1 + (y - land) / p.column;
}

float EvolutionSpace::yOf(float y) const {
    return float(kLand * now_.land + double(kTop + y) * now_.column - pixels(at, now_));
}

float EvolutionSpace::xOf(float x) const { return now_.middle + (x - .5f) * now_.column; }

// ---------------------------------------------------------------- texts about the place
std::string EvolutionSpace::timeText(double t) const {
    if (t < .75) return "Today, above the ground";
    const double y = t + .45 * now_.h / now_.column - 1 - kTop; // the middle of the window
    if (y < 0) return "Below the oak";
    if (y > life.length) return "Today";
    const double age = life.ageAt(float(y));
    const auto *b = life.bandAt(float(y));
    if (!b || age <= 0) return "Today";
    std::string text = lifeAge(age);
    text[0] = char(std::toupper(text[0]));
    return text + ", " + b->name;
}

std::string EvolutionSpace::rateText() const {
    char b[64];
    snprintf(b, sizeof b, "%.2g pages in a minute", rate * 60 * now_.column / std::max(now_.h, 1.f));
    return b;
}

// ---------------------------------------------------------------- the mouse
bool EvolutionSpace::wheel(const View &v, vec2 mouse, double turns, bool zoomKey) {
    throwing = 0;
    if (zoomKey)
        zoomTo(std::clamp(zoom * std::exp(turns * .16), 1., 3.5), mouse, v);
    else {
        // A turn moves the page by a part of the window, thus it feels the same at each size.
        const Page p = measure(v, zoom);
        want = std::clamp(placeOf(pixels(want, p) - turns * p.h * .16, p), 0., bottom);
    }
    return true;
}

// Changes the size of the page. The place below the mouse stays where it is.
void EvolutionSpace::zoomTo(double z, vec2 mouse, const View &v) {
    const Page a = measure(v, zoom), b = measure(v, z);
    const double y = placeOf(pixels(at, a) + mouse.y, a);
    const double x = (mouse.x - a.middle) / zoom;
    side += mouse.x - (b.middle + x * z);
    zoom = z;
    if (z <= 1.0001) side = 0;
    at = want = std::max(0., placeOf(pixels(y, b) - mouse.y, b));
}

bool EvolutionSpace::press(const View &, vec2 mouse) {
    pressed = last = mouse;
    dragging = true;
    dragged = throwing = 0;
    return true;
}

void EvolutionSpace::pull(const View &v, vec2 mouse) {
    const vec2 d = mouse - last;
    last = mouse;
    dragged += std::abs(d.x) + std::abs(d.y);
    if (dragged < 4) return; // it can still become a click
    const Page p = measure(v, zoom);
    want = std::clamp(placeOf(pixels(want, p) - d.y, p), 0., bottom);
    at = want;
    if (zoom > 1) side = std::clamp(side + d.x, -.5 * p.column, .5 * p.column);
    const double dt = std::max(engine.wall - wallBefore, 1e-3);
    throwing = throwing * .6 + .4 * d.y / std::min(dt, .1);
    wallBefore = engine.wall;
}

void EvolutionSpace::release(const View &, vec2 mouse) {
    dragging = false;
    if (dragged >= 4) return;
    throwing = 0;
    select(formAt(mouse), false);
}

void EvolutionSpace::hover(const View &, vec2 mouse, bool inside) {
    hovered = inside && !dragging ? formAt(mouse) : -1;
}

bool EvolutionSpace::cancel() {
    if (selected < 0) return false;
    select(-1, false);
    return true;
}

int EvolutionSpace::formAt(vec2 m) const {
    for (size_t i = 0; i < life.forms.size(); ++i) {
        const auto &q = life.forms[i];
        const float x = xOf(q.x), y = yOf(q.y), C = now_.column;
        if (std::abs(m.x - x) < q.cardW * C / 2 && m.y > y && m.y < y + q.cardH * C) return int(i);
    }
    return -1;
}

// Marks a form and its line back to the first cell. With `go` the page moves there.
void EvolutionSpace::select(int form, bool go) {
    lit.assign(life.forms.size(), false);
    selected = form;
    if (form < 0) {
        follow = 0;
        goal = -1;
        return;
    }
    // A form on the line that the page already shows keeps this line.
    bool on = false;
    if (goal >= 0)
        for (int i : life.line(goal)) on = on || i == form;
    if (!on) goal = form, follow = 0;
    for (int i : life.line(goal)) lit[i] = true;
    if (go) {
        const auto &q = life.forms[form];
        want = std::clamp(1. + kTop + q.y + q.cardH / 2 - .5 * now_.h / now_.column, 0., bottom);
        playing = false;
        throwing = 0;
    }
}

void EvolutionSpace::page(double screens) {
    want = std::clamp(placeOf(pixels(want, now_) + screens * now_.h, now_), 0., bottom);
    throwing = 0;
}

void EvolutionSpace::describe(Properties &p) {
    load();
    p.group("The line of a family");
    std::vector<std::string> choices;
    for (auto &l : kLines) choices.push_back(l.first);
    p.choice("follow", "Follow", follow, choices,
             {.help = "Shows the line from the first cell to this living form. All other lines become faint.",
              .wiki = "scene-evolution"});
    p.items.back().set = [this](const Value &v) { // a new choice also moves the page
        const int i = std::clamp(int(asNumber(v)), 0, int(std::size(kLines)) - 1);
        select(-1, false);
        if (i == 0) return;
        const int form = life.find(kLines[i].second);
        if (form < 0) return;
        goal = form;
        select(form, false);
        follow = i;
        choose(1);
        selected = life.line(form).front();
    };
    if (goal >= 0) {
        const auto line = life.line(goal);
        const int place = int(std::find(line.begin(), line.end(), selected) - line.begin());
        p.action(
            "earlier", "Earlier form", [this, line, place] { select(line[std::max(place - 1, 0)], true); },
            "Goes one step back to the first cell.");
        p.action(
            "later", "Later form",
            [this, line, place] { select(line[std::min(place + 1, int(line.size()) - 1)], true); },
            "Goes one step on to today.");
    }
    if (selected >= 0) {
        p.group("The selected life-form");
        const auto &q = life.forms[selected];
        p.fact("name", "Name", [&q] { return q.name; });
        p.fact("latin", "Scientific name", [&q] { return q.latin; });
        p.fact("age", "Age",
               [&q] { return q.alive() ? std::string("It lives today") : lifeAge(q.age, q.about); });
        p.fact("news", "What is new", [&q] { return q.news; });
        if (q.unsure) p.fact("unsure", "Its place", [] { return std::string("Not certain"); });
        if (q.guest >= 0)
            p.fact("guest", "Cell that moved in", [this, &q] { return life.forms[q.guest].name; });
        if (q.parent >= 0)
            p.fact("from", "Nearest line above", [this, &q] { return life.forms[q.parent].name; });
        p.fact("steps", "Steps from the first cell",
               [this] { return std::to_string(life.line(selected).size() - 1); });
        if (const auto *d = life.picture(q.picture)) {
            p.fact("drawing", "The drawing shows", [d] { return d->shows; });
            p.fact("author", "Drawing by", [d] { return d->author + " (" + d->licence + ")"; });
        }
    }
    p.group("The page");
    p.number(
        "zoom", "Size of the page", [this] { return zoom; },
        [this](double z) {
            const Page a = now_;
            const double k = std::clamp(z, 1., 3.5) / zoom;
            // The middle of the window stays where it is.
            Page b = a;
            b.land *= float(k), b.column *= float(k);
            const double y = placeOf(pixels(at, a) + a.h / 2, a);
            zoom = zoom * k;
            side *= zoom <= 1.0001 ? 0 : k;
            at = want = std::max(0., placeOf(pixels(y, b) - b.h / 2, b));
        },
        {.unit = "x",
         .least = 1,
         .most = 3.5,
         .help = "You can also hold Ctrl and turn the mouse wheel.",
         .format = "%.2f"});
    p.toggle("names", "Names", names);
    p.toggle("texts", "Explanations", texts);
    p.toggle("lines", "Lines of the families", lines);
    p.toggle("moving", "Small movements", moving, {.help = "Leaves in the wind, waves, and fish that swim."});
    p.measure("forms", "Life-forms on the page", [this] { return double(life.forms.size()); },
              {.format = "%.0f"});
}

// ---------------------------------------------------------------- the picture
// Makes the texture of the landscape, one strip for each picture of the game. Thus the game never stops.
void EvolutionSpace::bake() {
    constexpr int w = 3648, h = 960;
    if (!landTex) {
        glCreateTextures(GL_TEXTURE_2D, 1, &landTex);
        glTextureStorage2D(landTex, 3, GL_RGBA16F, w, h);
        glTextureParameteri(landTex, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTextureParameteri(landTex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTextureParameteri(landTex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTextureParameteri(landTex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glCreateFramebuffers(1, &landFbo);
        glNamedFramebufferTexture(landFbo, GL_COLOR_ATTACHMENT0, landTex, 0);
    }
    if (baked >= kStrips) return;
    auto &r = engine.r;
    glBindFramebuffer(GL_FRAMEBUFFER, landFbo);
    const int x0 = baked * w / kStrips, x1 = (baked + 1) * w / kStrips;
    glViewport(x0, 0, x1 - x0, h);
    landS.use();
    landS.set("uPart", vec4(float(x0) / w, 0, float(x1 - x0) / w, 1));
    landS.set("uWide", kWide);
    r.blend(0);
    r.fullscreen();
    glBindFramebuffer(GL_FRAMEBUFFER, r.framebuffer());
    glViewport(0, 0, r.w, r.h);
    if (++baked == kStrips) glGenerateTextureMipmap(landTex);
}

void EvolutionSpace::drawPage() {
    auto &r = engine.r;
    pageS.use();
    const float top = -float(pixels(at, now_));
    pageS.set("uTop", vec4(now_.middle, top, now_.land, top + kLand * now_.land));
    pageS.set("uWide", kWide);
    pageS.set("uColumn", now_.column);
    pageS.set("uSoil", vec4(kSoil, kPaper, shownLand, 0));
    pageS.set("uArrow", vec4(kTop + 1.5f, kTop + life.length + .42f, .27f, .85f));
    pageS.set("uSea", .412f);
    pageS.set("uCalm", moving ? 1.f : 0.f);
    vec4 band[20]{}, ground[16]{};
    int n = 0;
    for (auto &b : life.bands)
        if (!b.event && n < 20) band[n++] = vec4(kTop + b.y, linear(b.colour));
    pageS.set("uBand", band, 20);
    pageS.set("uBands", n);
    n = 0;
    for (auto &l : life.land)
        if (n < 16) ground[n++] = vec4(l.x, l.back, l.front, l.ground);
    pageS.set("uGround", ground, 16);
    pageS.set("uGrounds", n);
    glBindTextureUnit(0, landTex);
    r.blend(0);
    r.fullscreen();
}

void EvolutionSpace::body(const std::string &picture, vec2 middle, vec2 half, char kind, int pattern,
                          const uint32_t *colour, bool mirror, float motion, float air, float opacity,
                          float number) {
    if (middle.y + half.y < -20 || middle.y - half.y > now_.h + 20) return;
    Body b;
    b.box = vec4(middle, half);
    b.uv = vec4(0, 0, 1, 1);
    if (kind != 'G') {
        const auto *e = pictures->find(picture);
        if (!e) return;
        b.uv = e->uv;
    }
    b.kind = vec4(kindNumber(kind), float(pattern), mirror ? -1 : 1, motion);
    b.back = vec4(linear(colour[0]), opacity);
    b.belly = vec4(linear(colour[1]), air);
    b.marks = vec4(linear(colour[2]), number);
    bodies.push_back(b);
}

void EvolutionSpace::flushBodies() {
    if (bodies.empty()) return;
    bodyM.upload(bodies.data(), bodies.size());
    lifeS.use();
    lifeS.set("uCalm", moving ? 1.f : 0.f);
    glBindTextureUnit(0, pictures->texture);
    glBindTextureUnit(1, girlsTex);
    engine.r.blend(1);
    bodyM.draw(GL_TRIANGLE_STRIP);
    bodies.clear();
}

void EvolutionSpace::flushCurves(vec4 move) {
    if (curves.empty()) return;
    curveM.upload(curves.data(), curves.size());
    curveS.use();
    curveS.set("uMove", move);
    engine.r.blend(1);
    curveM.draw(GL_TRIANGLE_STRIP, 66);
    curves.clear();
}

// The oak, the animals and the girls
void EvolutionSpace::drawScenery() {
    const float S = now_.land, top = -float(pixels(at, now_));
    if (top + kLand * S < -10) return; // the page is below the landscape
    const float t = moving ? float(engine.wall) : 0;
    auto place = [&](vec2 p) { return vec2(now_.middle + p.x * S, top + p.y * S); };
    auto put = [&](const LifeScenery &q, float number) {
        const auto *e = pictures->find(q.picture);
        if (!e) return;
        vec2 half = vec2(std::min(1.f, e->aspect), std::min(1.f, 1 / e->aspect)) * q.size * .5f;
        vec2 p(q.x, q.y);
        if (q.stands) { // the lower edge of the picture stands on the land
            const auto l = life.landAt(q.x);
            p.y = l.back + (l.front - l.back) * q.y;
            // a dark, flat spot on the ground below it
            const vec2 a = place(p + vec2(-half.x * .8f, .0008f)),
                       b = place(p + vec2(half.x * 1.05f, .0012f));
            const float wide = std::min(half.x * .10f, .0035f) * S;
            if (q.size > .012f && q.motion == 's')
                curves.push_back({a, glm::mix(a, b, .33f), glm::mix(a, b, .66f), b, wide * 1.7f, wide * 1.7f,
                                  4, 0, vec4(.010f, .014f, .005f, .62f * (1 - q.air)),
                                  vec4(.010f, .014f, .005f, .42f * (1 - q.air))});
            p.y -= half.y * .97f;
        }
        float motion = 0;
        if (q.motion == 'f')
            p += vec2(.006f * std::sin(t * .21f + number * 9), .003f * std::sin(t * .5f + number * 30));
        if (q.motion == 'm') {
            p += vec2(.005f * std::sin(t * .25f + number * 9), .0012f * std::sin(t * .6f + number * 30));
            motion = .8f;
        }
        if (q.motion == 'w') motion = -1;
        body(q.picture, place(p), half * S, q.kind, q.pattern, q.colour, q.mirror, motion,
             std::max(q.air, .02f), 1, number);
    };
    // ---- first all that stands behind the oak
    const size_t n = life.scenery.size();
    for (size_t i = 0; i < n; ++i) put(life.scenery[i], float(i) / n);
    flushCurves();
    flushBodies();
    // ---- the oak
    const auto hill = life.landAt(0);
    const vec2 foot = place({.012f, hill.back + .020f});
    auto leaves = [&](size_t from, size_t count) {
        leafS.use();
        leafS.set("uTree", vec4(foot, S, moving ? 1.f : 0.f));
        engine.r.blend(1);
        glBindVertexArray(leafM.vao);
        glDrawArraysInstancedBaseInstance(GL_TRIANGLE_STRIP, 0, 4, GLsizei(count), GLuint(from));
    };
    leaves(0, oak->behind);
    for (Curve c : oak->wood) {
        for (vec2 *p : {&c.a, &c.b, &c.c, &c.d}) *p = vec2(foot.x + p->x * S, foot.y - p->y * S);
        c.from *= S, c.to *= S;
        curves.push_back(c);
    }
    flushCurves(vec4(foot, moving ? 1.f : 0.f, S * .3f));
    // Grass hides the line where the trunk goes into the ground
    Rng g{3};
    for (int i = 0; i < 150; ++i) {
        const float x = float(g.range(-.056, .056)),
                    high_ = float(g.range(.005, .013)) * (1.1f - std::abs(x) * 7);
        const vec2 a(foot.x + x * S, foot.y + float(g.range(.005, .0115)) * S),
            d = a + vec2(float(g.range(-.004, .004)), -high_) * S;
        const vec3 green = glm::mix(vec3(.040f, .085f, .012f), vec3(.115f, .175f, .030f), float(g.uniform()));
        curves.push_back({a, a + vec2(0, -high_ * .4f * S), d + vec2(0, high_ * .3f * S), d, .0009f * S,
                          .0002f * S, 0, 0, vec4(green, 1), vec4(green * 1.5f, 1)});
    }
    flushCurves();
    leaves(oak->behind, oak->leaves.size() - oak->behind);
    // ---- the three girls with their book
    const float high = .062f;
    const uint32_t none[3] = {};
    body("", place({-.040f, hill.back + .034f - high * .48f}), vec2(high * 1400 / 900, high) * .5f * S, 'G',
         0, none, false, 0, 0, 1, 0);
    flushBodies();
}

// The roots: they spread in the soil, and then they come together and become the arrow.
void EvolutionSpace::drawRoots() {
    const float S = now_.land, C = now_.column, top = -float(pixels(at, now_)), low = top + kLand * S;
    if (low + (kTop + 3.4f) * C < 0) return;
    Rng g{5};
    const vec3 bark(.150f, .100f, .060f);
    auto add = [&](vec2 a, vec2 b, vec2 c, vec2 d, float w0, float w1, float o0, float o1) {
        if (std::max(a.y, d.y) < -50 || std::min(a.y, d.y) > now_.h + 50) return;
        const vec3 tone = bark * float(.75 + .5 * (std::abs(std::sin(w0 * 91 + a.x))));
        curves.push_back({a, b, c, d, w0, w1, 1, std::sin(a.x * .01f), vec4(tone, o0), vec4(tone, o1)});
    };
    constexpr int kStrands = 15;
    for (int k = 0; k < kStrands; ++k) {
        const float u = (k + .5f) / kStrands * 2 - 1,
                    thick = float(g.range(.45, 1.3)) * (1.15f - .5f * std::abs(u));
        auto wave = [&](float s) { return float(g.range(-s, s)); };
        const vec2 p[5] = {
            {now_.middle + (.012f + u * .034f) * S, top + life.landAt(u * .04f).front * S - .004f * S},
            {now_.middle + (u * .36f + wave(.05f)) * C,
             low + (.16f + .16f * (1 - std::abs(u)) + wave(.09f)) * C},
            {now_.middle + (u * .52f + wave(.07f)) * C, low + (kTop + .35f + wave(.1f)) * C},
            {now_.middle + (u * .38f + wave(.06f)) * C, low + (kTop + 1.45f + wave(.1f)) * C},
            {now_.middle + (u * .25f + wave(.01f)) * C, low + (kTop + 2.9f) * C}};
        const float w[5] = {.0062f * S * thick, .0078f * C * thick, .0052f * C * thick, .0036f * C * thick,
                            .0015f * C};
        const float o[5] = {0, 1, .92f, .50f, 0};
        vec2 before{0, 1};
        before *= (p[1].y - p[0].y) * .5f;
        before.x = u * .05f * C;
        for (int i = 0; i < 4; ++i) {
            // The direction at each point comes from its neighbours, thus the parts join without a corner.
            const vec2 after = i < 3 ? (p[i + 2] - p[i]) * .32f : vec2(0, (p[4].y - p[3].y) * .35f);
            add(p[i], p[i] + before, p[i + 1] - after, p[i + 1], w[i], w[i + 1], o[i], o[i + 1]);
            // thin roots on both sides
            const int many = i == 0 ? 3 : i == 1 ? 6 : i == 2 ? 4 : 0;
            for (int j = 0; j < many; ++j) {
                const float t = (j + float(g.uniform())) / many, s = 1 - t;
                const vec2 b = p[i] + before, c = p[i + 1] - after;
                const vec2 q =
                    s * s * s * p[i] + 3 * s * s * t * b + 3 * s * t * t * c + t * t * t * p[i + 1];
                const float dir = g.uniform() < .5 ? -1.f : 1.f, len = float(g.range(.07, .22)) * C;
                const vec2 e = q + vec2(dir * len * float(g.range(.5, 1)), len * float(g.range(.35, .9)));
                add(q, q + vec2(dir * len * .1f, len * .3f), e - vec2(dir * len * .4f, wave(.2f) * len), e,
                    glm::mix(w[i], w[i + 1], t) * .42f, .0004f * C, glm::mix(o[i], o[i + 1], t),
                    .2f * o[i + 1]);
            }
            before = after;
        }
    }
    flushCurves();
}

// The lines of the families and the life-forms
void EvolutionSpace::drawTree() {
    const float C = now_.column, low = yOf(-kTop);
    // ---- cells between the stones
    const char *cells[] = {"own/coccus", "own/rod",   "own/spiro", "own/amoeba", "own/paramecium",
                           "own/diatom", "own/yeast", "own/phage", "own/cyano",  "own/hyphae"};
    for (size_t i = 0; i < crumbs.size(); ++i) {
        const auto &c = crumbs[i];
        const float y = low + c.y * C, fade = 1 - smooth01(kSoil, kPaper - .1f, c.y);
        if (y < -40 || y > now_.h + 40 || fade <= 0) continue;
        const vec3 s = glm::pow(c.colour, vec3(1 / 2.2f));
        auto hex = [](vec3 q) {
            return uint32_t(q.x * 255) << 16 | uint32_t(q.y * 255) << 8 | uint32_t(q.z * 255);
        };
        const uint32_t colour[3] = {hex(s), hex(glm::min(s * 1.35f, vec3(1))), hex(s * .55f)};
        const float t = moving ? float(engine.wall) * .3f + c.turn * 30 : 0;
        body(cells[c.picture],
             {now_.middle + c.x * C + std::sin(t) * .002f * C, y + std::cos(t * .8f) * .002f * C},
             vec2(c.size * C), 'm', 0, colour, c.turn < .5f, 0, .03f, .80f * fade, c.turn);
    }
    // ---- the lines
    const bool one = goal >= 0;
    if (lines || one)
        for (size_t i = 0; i < life.forms.size(); ++i) {
            const auto &q = life.forms[i];
            for (int from : {q.parent, q.guest}) {
                if (from < 0) continue;
                const auto &p = life.forms[from];
                const bool on = one && lit[i] && from == q.parent;
                if (!lines && !on) continue;
                const vec2 a(xOf(p.x), yOf(p.y + p.h * .55f)), d(xOf(q.x), yOf(q.y + q.h * .45f));
                if (d.y < -20 || a.y > now_.h + 20) continue;
                const float dy = d.y - a.y, hang = std::min(dy * .45f, .30f * C);
                const float wide = (.0010f + .00045f * std::log2(1.f + q.leaves)) * C;
                vec3 tone = glm::mix(linear(q.colour[0]), vec3(.16f, .09f, .04f), .45f);
                float strong = one ? .10f : .30f;
                if (on) tone = vec3(.62f, .16f, .03f), strong = .95f;
                const bool faint = q.unsure || from == q.guest;
                curves.push_back({a, a + vec2(0, hang), d - vec2(0, hang), d, wide * (on ? 1.25f : 1.15f),
                                  wide * (on ? 1.1f : .8f),
                                  on      ? 2.f
                                  : faint ? 3.f
                                          : 0.f,
                                  0, vec4(tone, strong), vec4(tone, strong)});
            }
        }
    // The mark of the selected form, and of the one below the mouse
    for (int i : {selected, hovered})
        if (i >= 0) {
            const auto &q = life.forms[i];
            const float x0 = xOf(q.x - q.cardW / 2), x1 = xOf(q.x + q.cardW / 2), y0 = yOf(q.y - .006f),
                        y1 = yOf(q.y + q.cardH);
            const vec4 c = i == selected ? vec4(.62f, .16f, .03f, .9f) : vec4(.25f, .15f, .07f, .5f);
            const vec2 p[5] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}, {x0, y0}};
            for (int k = 0; k < 4; ++k)
                curves.push_back({p[k], glm::mix(p[k], p[k + 1], .33f), glm::mix(p[k], p[k + 1], .66f),
                                  p[k + 1], .0011f * C, .0011f * C, 0, 0, c, c});
        }
    // The line above each period
    for (auto &b : life.bands) {
        const float y = yOf(b.y);
        if (y < -5 || y > now_.h + 5) continue;
        const float light = 1 - smooth01(kSoil, kPaper, kTop + b.y);
        const vec3 c = b.event ? vec3(.45f, .06f, .03f)
                               : glm::mix(vec3(.13f, .07f, .03f), vec3(.62f, .52f, .38f), light);
        const vec2 p(xOf(0), y), q(xOf(1), y);
        curves.push_back({p, glm::mix(p, q, .33f), glm::mix(p, q, .66f), q, .0009f * C, .0002f * C, 0, 0,
                          vec4(c, .8f), vec4(c, .1f)});
    }
    // A calm place behind the words: dark in the soil, light on the paper
    if (engine.ov.labels)
        for (auto &b : life.bands) { // the titles of the periods
            const float y = yOf(b.y + .048f), size = LifeTree::letters * (b.event ? 1.25f : 1.5f);
            if (y < -.1f * C || y > now_.h + .1f * C) continue;
            const bool dark = smooth01(kSoil, kPaper, kTop + b.y) < .42f;
            const float x0 = xOf(-.05f), x1 = xOf(std::min(1.f, .10f + b.text.size() * size * .47f)),
                        high = .062f * C;
            const vec4 c = dark ? vec4(.030f, .019f, .010f, .66f) : vec4(.60f, .50f, .35f, .50f);
            curves.push_back({{x0, y},
                              {glm::mix(x0, x1, .33f), y},
                              {glm::mix(x0, x1, .66f), y},
                              {x1, y},
                              high,
                              high,
                              4,
                              0,
                              c,
                              c});
        }
    if (names && engine.ov.labels)
        for (size_t i = 0; i < life.forms.size(); ++i) {
            const auto &q = life.forms[i];
            const float high = (q.cardH - q.h) * C, y = yOf(q.y + q.h) + high * .46f;
            if (y + high < 0 || y - high > now_.h) continue;
            const bool dark = smooth01(kSoil, kPaper, kTop + q.y) < .42f;
            const vec4 c = dark ? vec4(.030f, .019f, .010f, .72f) : vec4(.60f, .50f, .35f, .62f);
            const float x0 = xOf(q.x) - q.cardW * C * .56f, x1 = xOf(q.x) + q.cardW * C * .56f;
            curves.push_back({{x0, y},
                              {glm::mix(x0, x1, .33f), y},
                              {glm::mix(x0, x1, .66f), y},
                              {x1, y},
                              high * .78f,
                              high * .78f,
                              4,
                              0,
                              c,
                              c});
        }
    flushCurves();
    // ---- the forms
    for (size_t i = 0; i < life.forms.size(); ++i) {
        const auto &q = life.forms[i];
        const float y = yOf(q.y);
        if (y > now_.h + 20 || y + q.cardH * C < -20) continue;
        const float o = one && !lit[i] ? .38f : 1;
        const bool girls = q.picture == "own/girls";
        body(q.picture, {xOf(q.x), y + q.h * C / 2}, vec2(q.w, q.h) * C * .5f, girls ? 'G' : q.kind,
             q.pattern, q.colour, false, 0, 0, o, float(hash64(i) % 1000) / 1000);
    }
    flushBodies();
}

// ---------------------------------------------------------------- the words
void EvolutionSpace::note(vec2 p, float width, float size, std::string head, std::string small,
                          std::string text, bool light, bool centre, float strength) {
    PageText t;
    t.at = p;
    t.width = width, t.size = size;
    t.head = std::move(head), t.small = std::move(small), t.body = std::move(text);
    t.centre = centre;
    const int a = int(255 * strength);
    t.ink = light ? ink(246, 236, 216, a) : ink(38, 24, 12, a);
    t.soft = light ? ink(226, 190, 128, a) : ink(128, 62, 18, a);
    t.halo = light ? ink(14, 8, 4, a * 3 / 4) : ink(236, 222, 196, a * 3 / 5);
    engine.texts.push_back(std::move(t));
}

void EvolutionSpace::drawTexts() {
    if (!engine.ov.labels) return;
    const float C = now_.column, size = LifeTree::letters * C;
    const float seen = size / engine.r.renderScale; // the height of a letter on the screen
    auto light = [&](float y) { return smooth01(kSoil, kPaper, kTop + y) < .42f; };
    const bool one = goal >= 0;
    const float title = yOf(-.24f);
    if (title > -200 && title < now_.h)
        note({now_.middle - .36f * C, title}, .72f * C, size * 1.5f, "All life is one family", "",
             "Follow the roots down. The line goes from the first cell to each living thing of today.", true,
             true);
    if (names && seen > 5.5f)
        for (size_t i = 0; i < life.forms.size(); ++i) {
            const auto &q = life.forms[i];
            const float y = yOf(q.y + q.h + .003f);
            if (y > now_.h || y + (q.cardH - q.h) * C < 0) continue;
            const bool details = texts && seen > 7.5f;
            std::string age = q.alive() ? "" : lifeAge(q.age, q.about);
            if (q.unsure) age += age.empty() ? "place not certain" : " (place not certain)";
            note({xOf(q.x) - q.cardW * C * LifeTree::fill / 2, y}, q.cardW * C * LifeTree::fill, size, q.name,
                 details ? age : "", details ? q.news : "", light(q.y), true, one && !lit[i] ? .45f : 1);
        }
    for (auto &b : life.bands) {
        const float y = yOf(b.y + .008f);
        if (y > now_.h || y + .1f * C < 0) continue;
        char span[96] = "";
        auto number = [](double a) { // 66.0 -> "66", 486.85 -> "486.85"
            char s[24];
            snprintf(s, sizeof s, "%.5g", a);
            return std::string(s);
        };
        if (b.event)
            snprintf(span, sizeof span, "%s", lifeAge(b.from, b.from > 500).c_str());
        else if (b.from > 0)
            snprintf(span, sizeof span, "%s to %s million years ago", number(b.from).c_str(),
                     b.to > 0 ? number(b.to).c_str() : "0");
        note({xOf(.004f), y}, .97f * C, size * (b.event ? 1.25f : 1.5f), b.name, span, b.text, light(b.y));
        if (b.event) engine.texts.back().ink = light(b.y) ? ink(255, 176, 140) : ink(140, 24, 12);
    }
    for (auto &q : life.ending) {
        const float y = yOf(q.y);
        if (y > now_.h || y + q.h * C < 0) continue;
        note({xOf(q.x), y}, q.w * C, LifeTree::large * C, q.title, "", q.text, false);
    }
}

void EvolutionSpace::draw(const View &v) {
    load();
    auto &r = engine.r;
    r.exposure = 1;
    r.bloom = 0;
    r.ao = 0;
    r.vignette = .10f;
    r.contrast = 1.04f;
    r.saturation = 1.06f;
    now_ = measure(v, zoom);
    if (life.forms.empty()) return;
    bottom = std::max(1., placeOf(pixels(1. + kTop + life.end, now_) - now_.low, now_));
    at = std::min(at, bottom);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(0);
    bake();
    if (baked >= kStrips) shownLand = std::min(1.f, shownLand + .06f);
    drawPage();
    if (pictures && pictures->complete()) {
        drawRoots();
        drawScenery();
        drawTree();
    }
    drawTexts();
    r.blend(0);
    glDepthMask(1);
    glEnable(GL_DEPTH_TEST);
}
} // namespace qc
