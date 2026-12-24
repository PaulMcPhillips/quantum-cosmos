#include "systemview.h"
#include <algorithm>
#include <numeric>

namespace qc {
// Without a star, this lamp gives light. The direction is fixed in space, thus the planets have a night side.
static const dvec3 lampWay = glm::normalize(dvec3(-.55, -.65, .42));

// Temperature of the surface of a small piece after some time. Sandbox::step() uses the same formula.
static float coolPiece(float T, double seconds) {
    return T > 0 ? float(std::pow(std::pow(double(T), -3.) + 1e-15 * seconds, -1. / 3)) : 0.f;
}

// From the axes of the turning object to the axes of space, for a different angle of its rotation.
static mat3 rotation(const Thing &t, double turn) {
    double a = turn - t.turn;
    return mat3(orientation(t) * dmat3(cos(a), sin(a), 0, -sin(a), cos(a), 0, 0, 0, 1));
}

// Does this object make its own light?
static bool shines(const Thing &t) { return t.kind != Kind::Planet && t.kind != Kind::BlackHole; }

void SystemView::load() {
    sky.load();
    for (auto &b : loadPlanets(findPath("data"))) realMass[b.name] = b.gm / kmG;
    glCreateVertexArrays(1, &vao);
}

void SystemView::clear() {
    trail.clear();

    slip.clear();
    gap.clear();
    flash.clear();
    for (auto &q : rings) glDeleteTextures(1, &q.map);
    rings.clear();
    bodies.clear();
}

const SystemView::Shown *SystemView::find(uint32_t id) const {
    for (auto &b : bodies)
        if (b.t->id == id) return &b;
    return nullptr;
}

// The debris of a broken object. The number is the number of the old object. The result is nullptr if there
// is none.
const SystemView::Swarm *SystemView::cloud(uint32_t id) const {
    for (auto &c : clouds)
        if (c.id == id) return &c;
    return nullptr;
}

bool SystemView::lit() const {
    return std::any_of(bodies.begin(), bodies.end(), [](const Shown &b) { return b.t->light > 0; });
}

// ------------------------------------------------------------------ Before the picture

// The number of the object in the centre of the orbit, or 0. A star next to a star with a similar mass has no
// centre here: the two paths around the common centre of mass are easier to understand.
static uint32_t centreOf(const Sandbox &w, const Thing &t) {
    double most = 0;
    for (auto &o : w.s.things) most = std::max(most, o.mass);
    return t.mass > .1 * most ? 0 : t.host;
}

// The times of two steps can be different by a rounding error.
static double rounding(double t) { return 1e-12 * std::abs(t) + 1e-9; }

bool SystemView::Trail::has(double from, double to) const {
    double e = rounding(to);
    return std::any_of(known.begin(), known.end(),
                       [&](auto &k) { return k.first <= from + e && k.second >= to - e; });
}

void SystemView::Trail::cut(double t) {
    const double e = rounding(t);
    while (!points.empty() && points.back().t > t + e) points.pop_back();
    while (!way.empty() && way.back().t > t + e) way.pop_back();
    while (!known.empty() && known.back().first >= t) known.pop_back();
    if (!known.empty()) known.back().second = std::min(known.back().second, t);
}

size_t SystemView::Trail::part(double t) const {
    size_t i = 0;
    while (i < known.size() && t > known[i].second + rounding(t)) ++i;
    return i;
}

void SystemView::forget(double t) {
    for (auto &[id, q] : trail) q.cut(t);
}

// The place of a thing at an earlier time. The list has a new entry when the thing leaves its straight way.
dvec3 SystemView::where(uint32_t id, double t) const {
    auto it = trail.find(id);
    if (it == trail.end() || it->second.way.empty()) return dvec3(0);
    auto &q = it->second.way;
    auto b = std::upper_bound(q.begin(), q.end(), t, [](double x, const Moment &m) { return x < m.t; });
    if (b == q.begin()) return b->r + b->v * (t - b->t);
    auto a = b - 1;
    if (b == q.end()) return a->r + a->v * (t - a->t);
    // A cubic curve with the correct places and speeds at both ends (Hermite)
    double H = b->t - a->t, x = (t - a->t) / H, y = 1 - x;
    return a->r * (y * y * (1 + 2 * x)) + b->r * (x * x * (1 + 2 * y)) +
           (a->v * (y * y * x) - b->v * (x * x * y)) * H;
}

// Writes the paths. A point of a trail is relative to the centre of the orbit. Thus the trail of a moon goes
// around its planet, and it does not make a wave around the star.
void SystemView::record(const Sandbox &w) {
    const auto &A = w.before.things, &B = w.s.things;
    double t0 = w.before.t, H = w.s.t - t0;
    if (H <= 0) return;
    for (size_t i = 0; i < B.size(); ++i) {
        const Thing &t = B[i];
        if (t.minor) continue;
        auto &path = trail[t.id];
        if (path.has(t0, w.s.t)) continue; // after a jump back in time, the same step comes again
        path.cut(t0);
        if (!path.known.empty() && path.known.back().second >= t0 - rounding(t0))
            path.known.back().second = w.s.t;
        else
            path.known.push_back({t0, w.s.t}); // the start, or a gap after a jump forward
        // The time of the oldest points that remain. Very long lists lose their first part.
        auto shorten = [&](double start) {
            while (!path.known.empty() && path.known.front().second <= start)
                path.known.erase(path.known.begin());
            if (!path.known.empty()) path.known.front().first = std::max(path.known.front().first, start);
        };
        auto &old = path.way;
        if (old.empty() ||
            glm::distance(old.back().r + old.back().v * (w.s.t - old.back().t), t.r) > old.back().limit) {
            double near_ = 1e300;
            for (auto &o : B)
                if (o.id != t.id && !o.minor) near_ = std::min(near_, glm::distance(o.r, t.r));
            old.push_back({w.s.t, .003 * near_, t.r, t.v});
            if (old.size() > 6000) {
                old.erase(old.begin(), old.begin() + 2000);
                shorten(old.front().t);
            }
        }
        uint32_t home = centreOf(w, t);
        size_t a = i;
        if (a >= A.size() || A[a].id != t.id)
            for (a = 0; a < A.size() && A[a].id != t.id;) ++a;
        if (a >= A.size()) continue; // it is new
        auto &list = path.points;
        dvec3 way = glm::length(t.v) > 0 ? glm::normalize(t.v) : dvec3(1, 0, 0);
        double turns = 1; // change since the last point. A new point is necessary at 1
        if (!list.empty() && list.back().home == home) {
            const Sample &l = list.back();
            auto angle = [](dvec3 x, dvec3 y) {
                return std::atan2(glm::length(glm::cross(x, y)), glm::dot(x, y));
            };
            if (home) {
                double d = glm::length(t.way), was = glm::length(l.r);
                turns = std::max(angle(l.r, t.way) / .05, std::abs(d / std::max(was, 1e-9) - 1) / .05);
            } else {
                double near_ = 1e300;
                for (auto &o : B)
                    if (o.id != t.id && !o.minor) near_ = std::min(near_, glm::distance(o.r, t.r));
                turns = std::max(angle(l.way, way) / .05, glm::distance(l.r, t.r) / (.08 * near_));
            }
        }
        if (turns < 1) continue;
        Home h;
        size_t host = A.size();
        if (home) {
            h = w.home(i);
            for (size_t j = 0; j < A.size(); ++j)
                if (A[j].id == t.host) host = j;
        }
        int n = std::clamp(int(turns), 1, 24);
        for (int q = 1; q <= n; ++q) {
            double time = t0 + H * q / n;
            dvec3 r, v, c(0), cv;
            w.between(a, time, r, v);
            if (home && h.members > 1)
                c = h.r - h.v * (w.s.t - time);
            else if (host < A.size()) {
                w.between(host, time, c, cv);
                // Both objects go around the common centre of mass. For a planet, this is almost the star.
                c += (r - c) * (t.mass / (t.mass + A[host].mass));
            }
            list.push_back({time, r - c, home, glm::length(v) > 0 ? glm::normalize(v) : way});
        }
        if (list.size() > 700) {
            list.erase(list.begin(), list.begin() + 200);
            shorten(list.front().t);
        }
    }
}

void SystemView::prepare(const Sandbox &w, double time, double dt, double rate, bool jump) {
    const auto &T = w.before.things;
    double after = time - w.before.t;
    bodies.clear();
    bodies.reserve(T.size());
    for (size_t i = 0; i < T.size(); ++i) {
        Shown b;
        b.t = &T[i];
        b.index = i;
        w.between(i, time, b.r, b.v);
        b.heat = cooled(T[i], after);
        auto real = realMass.find(T[i].name);
        b.real = T[i].kind == Kind::Planet && real != realMass.end() &&
                 std::abs(T[i].mass / real->second - 1) < .02;
        // If the clock is fast, a planet turns many times in one second, and the picture would only
        // flicker. Then the picture shows a slower rotation. `slip` is the difference to the real angle. When
        // the clock is slow again, the difference goes back to zero. Then a crater is at the correct place.
        double I = inertia(T[i]), spin = I > 0 ? glm::length(T[i].spin) / I : 0, fast = spin * rate;
        double &s = slip[T[i].id];
        const double most = 1.2; // radians in one real second
        if (fast > most)
            s = std::remainder(s + (most - fast) * dt, 2 * k::pi);
        else if (rate > 0)
            s -= std::clamp(s, -1.5 * dt, 1.5 * dt);
        b.turn = T[i].turn + spin * after + s;
        bodies.push_back(b);
    }
    // The light of the stars at each object
    for (auto &b : bodies) {
        double best = 0, next = 0, sum = 0;
        for (size_t j = 0; j < bodies.size(); ++j) {
            const Thing &s = *bodies[j].t;
            if (s.light <= 0 || &bodies[j] == &b) continue;
            dvec3 x = bodies[j].r - b.r;
            double f = s.light / std::max(glm::dot(x, x), s.radius * s.radius);
            sum += f;
            if (f > best) {
                next = best;
                b.second = b.sun;
                best = f;
                b.sun = int(j);
            } else if (f > next) {
                next = f;
                b.second = int(j);
            }
        }
        b.warm = 278.6 * std::pow(sum * k::au_km * k::au_km, .25);
        b.dark = sum <= 0;
        // Without a star, the lamp gives as much light as the Sun gives to a place outside of the Earth.
        if (b.dark) b.warm = 262;
    }
    findClouds(w, time);
    // New events make a flash.
    if (jump)
        flash.clear();
    else
        for (auto &e : w.s.events)
            if (e.time > last && e.time <= time) flash.push_back({app.wall, e});
    // A flash disappears after some seconds, or if "Undo" goes to a time before it.
    std::erase_if(flash, [&](const Flash &f) { return app.wall - f.start > 4 || f.event.time > time; });
    last = time;
}

// The centre and the size of the debris of each broken object
void SystemView::findClouds(const Sandbox &w, double time) {
    clouds.clear();
    const auto &P = w.before.pieces;
    for (auto &c : w.before.clouds) {
        Swarm q{c.id, "Debris of " + c.name};
        std::vector<std::pair<dvec3, double>> list; // place, mass
        for (size_t i = 0; i < P.size(); ++i)
            if (P[i].id >= c.first && P[i].id <= c.last) {
                list.push_back({w.pieceBetween(i, time), P[i].mass});
                q.v += P[i].v;
                q.mass += P[i].mass;
            }
        q.count = int(list.size());
        if (q.count < 4) continue;
        q.v /= double(q.count);
        // The mean place of all pieces. The second time without the pieces that are far away.
        double limit = 1e300;
        for (int again = 0; again < 2; ++again) {
            dvec3 sum(0);
            double n = 0, spread = 0;
            for (auto &[r, m] : list)
                if (glm::distance(r, q.r) < limit) sum += r, ++n;
            if (n == 0) break;
            sum /= n;
            for (auto &[r, m] : list)
                if (glm::distance(r, q.r) < limit) spread += glm::dot(r - sum, r - sum);
            q.r = sum;
            q.size = std::sqrt(spread / n);
            limit = 2.5 * q.size;
        }
        // Later the pieces are on all sides of the planet or of the star. Then they are not one cloud.
        double near_ = 1e300;
        for (auto &b : bodies)
            if (!b.t->minor) near_ = std::min(near_, glm::distance(b.r, q.r));
        if (q.size < .3 * near_) clouds.push_back(q);
    }
}

uint32_t SystemView::pickCloud(const View &v, vec2 mouse, float reach) const {
    for (auto &c : clouds) {
        vec2 s;
        double d = glm::distance(c.r, v.eye);
        if (v.project(c.r, s) && d > c.size && glm::distance(s, mouse) < reach + v.pixels(c.size, d))
            return c.id;
    }
    return 0;
}

bool SystemView::centre(const Sandbox &w, const Shown &b, double time, dvec3 &r, dvec3 &v,
                        double &mass) const {
    // The state at the end of the step knows the centre of each orbit.
    for (size_t i = 0; i < w.s.things.size(); ++i) {
        if (w.s.things[i].id != b.t->id) continue;
        Home h = w.home(i);
        if (h.index < 0) return false;
        mass = h.mass;
        const Shown *host = h.members == 1 ? find(w.s.things[h.index].id) : nullptr;
        r = host ? host->r : h.r - h.v * (w.s.t - time);
        v = host ? host->v : h.v;
        return true;
    }
    return false;
}

void SystemView::measure(const View &v) {
    for (auto &b : bodies) {
        double d = std::max(glm::distance(b.r, v.eye), 1e-6);
        float px = std::max(v.pixels(b.t->radius, d), 1e-20f),
              want = b.t->minor ? 1.2f : smallest * (shines(*b.t) ? 1.4f : 1.f);
        b.radius = b.t->radius * std::max(1.f, want / px);
    }
    // An object that is larger than in reality must not cover its neighbours.
    for (auto &b : bodies) {
        for (auto &o : bodies)
            if (&o != &b && !(o.t->minor && !b.t->minor))
                b.radius = std::min(b.radius, glm::distance(b.r, o.r) * (b.t->mass < o.t->mass ? .25 : .4));
        b.radius = std::max(b.radius, b.t->radius);
        b.pixels = v.pixels(b.radius, std::max(glm::distance(b.r, v.eye), 1e-6));
    }
    eye.begin();
    for (auto &b : bodies) {
        if (shines(*b.t)) {
            eye.sun(v, b.r, b.radius);
            continue;
        }
        if (b.t->kind == Kind::BlackHole) continue;
        dvec3 sun = b.sun >= 0 ? glm::normalize(bodies[b.sun].r - b.r) : lampWay;
        double day = .5 + .5 * glm::dot(glm::normalize(v.eye - b.r), sun);
        const SurfaceMap *m = b.real ? surfaceMap(b.t->name) : nullptr;
        eye.body(v, b.r, b.radius, day, m ? m->albedo : b.heat > 900 ? .6 : b.t->mix.gas > .5 ? .42 : .27);
    }
    eye.end(app.wall);
}

int SystemView::pick(const View &v, vec2 mouse, float reach) const {
    int best = -1;
    float least = reach;
    for (size_t i = 0; i < bodies.size(); ++i) {
        vec2 s;
        if (!v.project(bodies[i].r, s)) continue;
        float d = glm::distance(s, mouse) - bodies[i].pixels + (bodies[i].t->minor ? 4.f : 0.f);
        // Of two objects at the same place, select the smaller one. The larger one is easier to find.
        d += std::min(bodies[i].pixels, 200.f) * .02f;
        if (d < least) {
            least = d;
            best = int(i);
        }
    }
    return best;
}

vec3 SystemView::colour(const Shown &b) const {
    if (shines(*b.t)) return glm::mix(blackbodyColour(b.t->temperature), vec3(1), .45f);
    if (b.t->kind == Kind::BlackHole) return {.75f, .6f, 1};
    if (const BodyInfo *i = b.real ? infoFor(b.t->name) : nullptr) {
        vec3 c = i->colour / std::max({i->colour.x, i->colour.y, i->colour.z});
        return glm::mix(c, vec3(1), .25f);
    }
    static const vec3 list[] = {{.45f, .75f, 1}, {1, .72f, .4f},   {.55f, .95f, .6f}, {.98f, .55f, .6f},
                                {.75f, .65f, 1}, {.95f, .9f, .5f}, {.5f, .92f, .92f}, {.92f, .7f, .88f}};
    return list[b.t->id % std::size(list)];
}

// ------------------------------------------------------------------ Planets

// The look of a planet without a map. Its temperature and its mass decide about air, seas, ice and clouds.
void SystemView::world(PlanetLook &p, const Shown &b) const {
    const Thing &t = *b.t;
    double T = b.dark && t.mix.gas > .02 ? 100 : b.warm, earths = t.mass / k::Mearth;
    auto part = [](double x, double from, double to) { // 0 to 1 between two limits
        return float(std::clamp((x - from) / (to - from), 0., 1.));
    };
    float vary = float(hash64(uint64_t(t.seed * 1000) + 17) % 1000) / 1000; // each planet is different
    p.seed = std::fmod(t.seed, 97.f);
    p.airHeight = .0016f;
    // The spin makes a planet flat. The factor comes from the Earth, Jupiter and Saturn.
    double I = inertia(t), spin = I > 0 ? glm::length(t.spin) / I : 0;
    p.flat = float(
        std::min(.3, spin * spin * std::pow(t.radius, 3) / (kmG * t.mass) * (t.mix.gas > .02 ? .68 : .97)));
    if (t.mix.gas > .02) { // giant planets

        // Their clouds depend on the temperature (classes of Sudarsky and others, 2000): ammonia, water,
        // no clouds, dark gas with sodium, and drops of rock.
        struct Class {
            double T;
            vec3 colour;
        };

        static const Class gas[] = {
            {0, {.80f, .66f, .50f}},     {150, {.80f, .66f, .50f}},  {210, {.84f, .84f, .83f}},
            {330, {.66f, .74f, .84f}},   {550, {.20f, .33f, .60f}},  {900, {.15f, .16f, .20f}},
            {1300, {.13f, .11f, .105f}}, {1900, {.36f, .28f, .22f}}, {1e9, {.36f, .28f, .22f}}};
        size_t i = 1;
        while (T > gas[i].T) ++i;
        p.colour = glm::mix(gas[i - 1].colour, gas[i].colour, part(T, gas[i - 1].T, gas[i].T));
        if (t.mix.gas > .5)
            p.colour *= glm::mix(vec3(1), vec3(1.08f, 1.12f, 1.12f), vary * part(T, 230, 150));
        else // ice giants: methane takes the red light away
            p.colour = glm::mix(glm::mix(vec3(.28f, .50f, .80f), vec3(.55f, .76f, .82f), vary), p.colour,
                                part(T, 140, 330));
        p.kind = 2;
        p.airHeight = .0012f;
        p.airDensity = .4f;
        p.light = .85f;
        p.heat = float(std::max(T > 850 ? T : 0., b.heat));
        return;
    }
    // Does the planet hold its air? The escape speed must be 6 times higher than the speed of nitrogen.
    double escape = std::sqrt(2 * kmG * t.mass / t.radius) * 1000,
           molecule = 29.85 * std::sqrt(std::max(T, 60.));
    bool air = escape > 6 * molecule && t.mass > 2e22, wet = t.mix.water > .0002, ocean = t.mix.water > .1;
    bool runaway = T > 296; // the seas boil, and the steam makes the planet hotter and hotter
    p.heat = float(std::max(T > 850 ? T * 1.05 : 0., b.heat));
    if (air && wet && p.heat < 600 && (!runaway || ocean)) { // seas, or ice
        p.kind = 1;
        p.airDensity = float(std::clamp(earths, .25, 1.4));
        p.seaLevel = ocean ? .5f : .10f * (vary - .5f) - .14f * part(T, 284, 296);
        // The ice comes down from the poles when the planet is cold. Below 215 K it covers everything.
        p.iceFrom =
            T > 279 ? glm::mix(.93f, 1.4f, part(T, 279, 292)) : glm::mix(-.2f, .93f, part(T, 215, 279));
        p.plants = ocean || b.dark ? 0.f : part(T, 245, 262) * part(T, 296, 288);
        p.clouds = glm::mix(.35f, 1.f, part(T, 215, 250));
        p.ozone = p.plants;
        if (runaway) { // an ocean below thick clouds of steam
            p.haze = .55f + .4f * part(T, 296, 330);
            p.colour = {.82f, .84f, .86f};
        }
        return;
    }
    if (air && runaway && earths > .3 && p.heat < 600) { // as Venus: thick clouds, very hot below
        p.haze = .93f;
        p.colour = glm::mix(vec3(.80f, .70f, .50f), vec3(.78f, .60f, .42f), vary);
        p.airColour = {.55f, .6f, .75f};
        p.airDensity = .9f;
        return;
    }
    // Rock or ice without seas. The iron, the age and the sulphur give different colours.
    static const vec3 rocks[] = {
        {.42f, .385f, .345f}, {.50f, .37f, .27f}, {.33f, .32f, .315f}, {.46f, .42f, .33f}};
    p.colour = rocks[int(vary * 3.999f)];
    p.colour += vec3(.10f, -.02f, -.05f) * float(std::max(0., t.mix.iron - .35) * 2);
    if (t.mix.water > .25) p.colour = T < 175 ? vec3(.74f, .77f, .80f) : vec3(.40f, .38f, .36f);
    if (t.mass < 1e19) p.colour *= t.mix.water > .25 ? .22f : .5f; // comets and asteroids are dark
    p.craters = !air;
    p.airDensity = air ? float(std::clamp(earths * .8, .05, 1.)) : 0.f;
}

// All numbers for the planet shader.
PlanetLook SystemView::look(const View &v, const Shown &b) {
    const Thing &t = *b.t;
    PlanetLook p;
    p.centre = vec3((b.r - v.eye) / b.radius);
    p.unit = float(b.radius);
    p.rot = rotation(t, b.turn);
    p.fill = fill;
    bool backward = false;
    if (b.real) {
        const BodyInfo *i = infoFor(t.name);
        p.seed = std::fmod(t.seed, 97.f);
        p.flat = i ? float(i->flattening) : 0.f;
        // Venus, Uranus and Pluto turn backward. Their maps use the other pole as north.
        backward = i && i->wRate < 0;
        if (backward) p.rot = p.rot * mat3(1, 0, 0, 0, -1, 0, 0, 0, -1);
        realLook(p, app.r.textures, t.name, i ? i->radius : t.radius, b.pixels > 4, true);
        p.heat = float(b.heat);
        if (p.heat > 1400) p.day = p.heightMap = p.night = p.cloudMap = 0, p.earth = false; // no old ground
    } else
        world(p, b);

    // The light: the brightest star, and a second star
    dvec3 toSun = lampWay * 1e13;
    if (b.sun >= 0) {
        const Shown &s = bodies[b.sun];
        toSun = s.r - b.r;
        p.sunAngle = float(std::min(.5, s.t->radius / glm::length(toSun)));
        // The camera adapts to the colour of the light, as an eye does. Thus a red star gives only a
        // slightly red light.
        vec3 c = blackbodyColour(s.t->temperature) / blackbodyColour(5772);
        c = glm::mix(vec3(1), c, .55f);
        p.sunColour = c / glm::dot(c, vec3(.2126f, .7152f, .0722f));
        if (b.second >= 0) {
            const Shown &q = bodies[b.second];
            dvec3 d = q.r - b.r;
            double a = s.t->light / glm::dot(toSun, toSun), e = q.t->light / glm::dot(d, d);
            p.shineDir = vec3(glm::normalize(d));
            p.shine = glm::mix(vec3(1), blackbodyColour(q.t->temperature), .5f) * float(e / a);
        }
    }
    p.sun = vec3(glm::normalize(toSun));
    if (b.pixels < 3) return p;

    // Shadows of other objects (eclipses), and the light that a large planet reflects to its moon
    double R = t.radius, brightest = p.shine.x;
    for (auto &o : bodies) {
        if (&o == &b || shines(*o.t) || o.t->kind == Kind::BlackHole) continue;
        dvec3 d = o.r - b.r;
        double far_ = glm::length(d), size = o.t->radius;
        if (p.shadows < 6 && size > .02 * R && glm::dot(d, toSun) > 0 &&
            glm::length(glm::cross(vec3(p.sun), vec3(d))) < 2 * (R + size) + far_ * p.sunAngle)
            p.shadow[p.shadows++] = vec4(glm::transpose(p.rot) * vec3(d / R), size / R);
        double a = std::acos(std::clamp(glm::dot(-d / far_, dvec3(p.sun)), -1., 1.)),
               phase = (std::sin(a) + (k::pi - a) * std::cos(a)) / k::pi,
               shine = .35 * phase * size * size / (far_ * far_);
        // A planet that glows after an impact also gives light. 5772 K = as bright as the Sun.
        if (o.heat > 900) shine += size * size / (far_ * far_) * std::pow(o.heat / 1700, 4) * .8;
        if (shine > brightest) {
            brightest = shine;
            p.shineDir = vec3(d / far_);
            p.shine = (o.heat > 900 ? blackbodyColour(o.heat) : vec3(1)) * float(std::min(shine, 1.5));
        }
    }

    // The places where something hit it
    bool gas = p.kind > 1.5f;
    double after = b.heat > 0 ? std::clamp((b.heat - 900) / 600, 0., 1.) : 0; // molten rock has no craters
    for (auto &s : t.scars) {
        double age = last - s.time;
        if (s.size <= 0 || age < 0 || p.scars >= 6) continue;
        // A large lake of molten rock needs more time until its surface is dark.
        double T = std::pow(std::pow(2300., -3.) + 1e-15 / (1 + 30 * s.size) * age, -1. / 3);
        double fade = (gas ? std::exp(-age / (60 * k::day)) : 1.) * (1 - after);
        if (fade < .02) continue;
        vec3 at = glm::normalize(vec3(s.at));
        if (backward) at = vec3(at.x, -at.y, -at.z); // the map uses the other pole as north
        p.scar[p.scars] = vec4(at, std::min(s.size, 1.4f));
        p.scarNow[p.scars++] = vec4(float(T), float(fade), 0, 0);
    }
    return p;
}

// ------------------------------------------------------------------ Stars and black holes

// A star. Near to the camera it is a sphere with a surface. Far away it is only a bright point.
void SystemView::star(const View &v, const Shown &b) {
    const Thing &t = *b.t;
    double d = glm::distance(b.r, v.eye), far_ = d / b.radius;
    float strong = t.kind == Kind::Star ? 1.f : t.kind == Kind::BrownDwarf ? .35f : .8f;
    if (far_ < 9000) {
        // Near to the star the camera uses a dark filter. Far away, the star is a bright light.
        float power = strong * float(glm::mix(1.1, 24., std::clamp(std::log10(far_ / 8) / 1.5, 0., 1.)));
        drawStar(app, sunS, v, b.r, b.radius, t.temperature, power, rotation(t, b.turn),
                 t.name == "Sun" ? app.r.textures.get("8k_sun.jpg") : 0);
    }
    if (b.pixels < 40)
        app.r.points.push_back({v.rel(b.r),
                                float(std::clamp(60. / std::max(1., std::log10(d / t.radius)), 9., 26.)),
                                vec4(blackbodyColour(t.temperature), 5 * strong)});
}

// Bends the light behind a black hole. The shader reads the finished picture, thus this is one of the last
// steps.
void SystemView::hole(const View &v, const Shown &b) {
    auto &r = app.r;
    const Thing &t = *b.t;
    // The disc has its full brightness at 1 % of the Eddington limit (33 000 Suns for each solar mass).
    double part = t.light / (330. * t.mass / k::Msun);
    float gas = part > 1e-6 ? float(std::clamp(1 + std::log10(part) / 5, .12, 1.)) : 0.f;
    dvec3 z = glm::length(t.spin) > 0 ? glm::normalize(t.spin) : dvec3(0, 0, 1),
          x = glm::normalize(glm::cross(std::abs(z.z) < .9 ? dvec3(0, 0, 1) : dvec3(1, 0, 0), z));
    r.copyPicture();
    r.blend(0);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(1);
    holeS.use();
    float outer = gas > 0 ? 15.f : 11.f;
    holeS.set("uCentre", vec3((b.r - v.eye) / b.radius));
    holeS.set("uUnit", float(b.radius));
    holeS.set("uOuter", outer);
    holeS.set("uDisc", mat3(dmat3(x, glm::cross(z, x), z)));
    holeS.set("uGas", gas);
    // The real disc of a light black hole shines in X-rays. The picture shows visible colours.
    holeS.set("uTemp", float(std::clamp(t.temperature, 4500., 9000.)));
    holeS.set("uTime", float(app.wall));
    holeS.set("uSkyLight", float(.035 * (1 - .95 * eye.dark)));
    glBindTextureUnit(0, r.copyTex);
    glBindTextureUnit(1, r.copyDepth);
    glBindTextureUnit(2, sky.milky.cube());
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

// The growing sphere of gas after a supernova or a hard collision.
void SystemView::explosion(const View &v, const Blast &b, double time) {
    double age = time - b.time, R = b.radius(time), grown = R / std::max(b.size, 1e-9);
    if (age <= 0) return;
    dvec3 c = b.r + b.v * age;
    double d = std::max(glm::distance(c, v.eye), 1e-6);
    // The gas becomes thin. When the camera is deep inside of the sphere, the sky becomes clear again.
    double thin = std::pow(std::clamp(1 - std::log10(std::max(1., R / d / .7)) / 1.5, 0., 1.), 2.);
    if (thin <= 0) return;
    float young = float(std::clamp(1 - std::log10(grown) / 2.4, 0., 1.));
    auto &r = app.r;
    r.blend(1);
    glDisable(GL_DEPTH_TEST);
    novaS.use();
    novaS.set("uCentre", vec3((c - v.eye) / R));
    novaS.set("uOuter", 1.16f);
    novaS.set("uUnit", float(R));
    novaS.set("uSeed", float(std::fmod(b.mass / 1e28, 91.)));
    novaS.set("uYoung", young);
    novaS.set("uBright", float(thin * glm::mix(.55f, 5.f, young * young)));
    glBindTextureUnit(1, r.copyDepth);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    r.blend(0);
    glEnable(GL_DEPTH_TEST);
}

// ------------------------------------------------------------------ Debris

// All pieces of debris. Rock and ice are small bodies. Gas is a cloud: each piece is one soft spot, and the
// spot is so large that it touches its neighbours.
void SystemView::debris(const View &v, const Sandbox &w, double time) {
    const auto &P = w.before.pieces;
    const int N = int(P.size());
    if (!N) return;
    double after = time - w.before.t;
    std::vector<vec3> place(N);
    std::vector<char> gone(N); // these pieces hit something before this time
    parallelFor(
        N,
        [&](int a, int b) {
            for (int i = a; i < b; ++i) {
                place[i] = v.rel(w.pieceBetween(i, time));
                gone[i] = w.pieceGone(i, time);
            }
        },
        200);

    // How near are the neighbours? The size of a cloud follows from this. In each picture, only one of eight
    // pieces gets a new value, because each piece must look at all others.
    std::vector<float> space(N);
    std::vector<char> fresh(N, 0);
    for (int i = 0; i < N; ++i) {
        auto g = gap.find(P[i].id);
        if (g != gap.end()) space[i] = g->second;
        fresh[i] = g == gap.end() || (P[i].id + frame) % 8 == 0;
    }
    parallelFor(
        N,
        [&](int a, int b) {
            for (int i = a; i < b; ++i) {
                if (!fresh[i]) continue;
                float n1 = 1e38f, n2 = 1e38f, n3 = 1e38f, n4 = 1e38f; // the 4 smallest squares of distances
                for (int j = 0; j < N; ++j) {
                    vec3 d = place[j] - place[i];
                    float q = glm::dot(d, d);
                    if (q >= n4 || j == i) continue;
                    n4 = q;
                    if (n4 < n3) std::swap(n3, n4);
                    if (n3 < n2) std::swap(n2, n3);
                    if (n2 < n1) std::swap(n1, n2);
                }
                float g = N > 4 ? std::sqrt(n4) : 0.f;
                space[i] = space[i] > 0 ? glm::mix(space[i], g, .5f) : g;
            }
        },
        100);
    if (gap.size() > size_t(N) * 3 + 100) gap.clear(); // forget old pieces
    for (int i = 0; i < N; ++i)
        if (fresh[i]) gap[P[i].id] = space[i];

    // Black holes make the gas near to them hot.
    struct Heater {
        vec3 r;
        float size;
    };

    std::vector<Heater> holes;
    for (auto &b : bodies)
        if (b.t->kind == Kind::BlackHole) holes.push_back({v.rel(b.r), float(b.t->radius)});
    std::vector<float> warm(N, 0), wide(N, 0);
    for (int i = 0; i < N; ++i) {
        warm[i] = coolPiece(P[i].heat, after);
        if (P[i].stuff == Piece::Gas)
            for (auto &h : holes)
                warm[i] =
                    std::max(warm[i], 30000 / std::sqrt(glm::distance(h.r, place[i]) / (3 * h.size) + 1));
    }
    streams(v, w, place, gone, warm, wide);

    static const vec3 colours[] = {{.42f, .37f, .32f}, {.78f, .82f, .86f}, {.36f, .33f, .31f}, {1, .8f, .6f}};
    std::vector<Grain> rocks, dust, gas;
    rocks.reserve(N);
    dust.reserve(N);
    float mostPixels = v.h * .13f; // a larger cloud needs too much time, and it hides too much
    float widest = 0;
    for (auto &b : bodies)
        if (!shines(*b.t) && b.t->kind != Kind::BlackHole)
            widest = std::max(widest, .6f * float(b.t->radius));
    for (int i = 0; i < N; ++i) {
        if (gone[i]) continue;
        const Piece &p = P[i];
        float T = warm[i], d = std::max(glm::length(place[i]), 1e-6f), far_ = v.pixels(1, d),
              random = float(hash64(p.id) % 4096) / 4096;
        if (p.stuff == Piece::Gas) {
            float size = std::max(.95f * space[i], p.radius);
            // Gas that expands becomes thin, and then it is transparent.
            float clear = std::pow(std::min(1.f, 5 * p.radius / size), .7f);
            if (wide[i] > 0) { // a part of a stream: the clouds are as large as its width
                size = std::max(1.2f * wide[i], p.radius);
                clear = .16f;
            }
            float px = size * far_;
            if (px > mostPixels) {
                size *= mostPixels / px;
                clear *= mostPixels / px;
            }
            if (px < 2.5f) clear *= std::max(.4f, px / 2.5f);
            if (clear < .01f) continue;
            vec3 c =
                blackbodyColour(std::clamp(T, 3200.f, 16000.f)) * (.45f + .55f * std::min(T / 6000, 2.f));
            gas.push_back({vec4(place[i], size), vec4(c, 0), vec4(random, 2.5f, .26f * clear, 0)});
            continue;
        }
        rocks.push_back(
            {vec4(place[i], p.radius), vec4(colours[p.stuff], T), vec4(random * 91, 1.15f, 1, 0)});
        // Dust between the pieces, but not between the asteroids of a wide belt
        float size = 1.1f * space[i], px = size * far_;
        if (px > 3 && size < widest) {
            if (px > mostPixels) size *= mostPixels / px;
            dust.push_back(
                {vec4(place[i], size), vec4(colours[p.stuff], T), vec4(random, 2, T > 700 ? .12f : .07f, 0)});
        }
    }

    // Light and shadows for the debris: the brightest star at the middle of the debris
    vec3 middle(0), sun = vec3(lampWay * 1e13), sunColour(1);
    for (auto &x : place) middle += x / float(N);
    double best = 0;
    for (auto &b : bodies) {
        if (b.t->light <= 0) continue;
        vec3 q = v.rel(b.r);
        double f = b.t->light / std::max(1e-9, double(glm::dot(q - middle, q - middle)));
        if (f > best) {
            best = f;
            sun = q;
            vec3 c = glm::mix(vec3(1), blackbodyColour(b.t->temperature) / blackbodyColour(5772), .55f);
            sunColour = c / glm::dot(c, vec3(.2126f, .7152f, .0722f));
        }
    }
    std::vector<const Shown *> large;
    for (auto &b : bodies)
        if (!shines(*b.t)) large.push_back(&b);
    std::sort(large.begin(), large.end(), [](auto *a, auto *b) { return a->t->radius > b->t->radius; });
    vec4 block[6];
    int blocks = int(std::min<size_t>(6, large.size()));
    for (int i = 0; i < blocks; ++i) block[i] = vec4(v.rel(large[i]->r), large[i]->t->radius);

    auto draw = [&](Shader &s, std::vector<Grain> &list) {
        if (list.empty()) return;
        s.use();
        s.set("uSunPos", sun);
        s.set("uSunColour", sunColour);
        s.set("uBlocks", blocks);
        if (blocks) s.set("uBlock", block, blocks);
        grainM.upload(list.data(), list.size());
        grainM.draw(GL_TRIANGLE_STRIP);
    };
    glEnable(GL_DEPTH_TEST);
    app.r.blend(1);
    draw(rockS, rocks);
    glDepthMask(0); // clouds do not hide what is behind them
    puffS.set("uGas", 0);
    draw(puffS, dust);
    puffS.set("uGas", 1);
    draw(puffS, gas);
    glDepthMask(1);
    app.r.blend(0);
}

// The gas of a broken star becomes a long and thin stream. All pieces come from the same place, thus their
// order along the stream is the order of their energies. The function draws a smooth line through the middle
// of the pieces in this order. For a piece in such a stream, `wide` gets half of the width of the stream. In
// a thick cloud it stays 0.
void SystemView::streams(const View &v, const Sandbox &w, const std::vector<vec3> &place,
                         const std::vector<char> &gone, const std::vector<float> &warm,
                         std::vector<float> &wide) {
    const auto &P = w.before.pieces;

    struct Node { // the middle of a group of pieces
        vec3 r;
        float side, heat; // half of the width, temperature
        bool thin;        // the stream is much longer than wide at this place
        float dense;      // number of pieces for each km of length
    };

    for (auto &c : w.before.clouds) {
        const Shown *host = find(c.host);
        if (!host) continue;
        double mu = kmG * host->t->mass * w.opt.gravity,
               hole = host->t->kind == Kind::BlackHole ? host->t->radius : 0;
        std::vector<std::pair<double, int>> list; // energy, number of the piece
        for (size_t i = 0; i < P.size(); ++i) {
            if (P[i].stuff != Piece::Gas || P[i].id < c.first || P[i].id > c.last || gone[i]) continue;
            dvec3 x = P[i].r - host->t->r, u = P[i].v - host->t->v;
            double d = glm::length(x);
            list.push_back({.5 * glm::dot(u, u) - mu / std::max(d - hole, .1 * d), int(i)});
        }
        int n = int(list.size());
        if (n < 24) continue;
        std::sort(list.begin(), list.end());
        auto middle = [&](int a, int count, float *spread) {
            vec3 sum(0);
            for (int q = a; q < a + count; ++q) sum += place[list[q].second] / float(count);
            if (spread) {
                float s2 = 0;
                for (int q = a; q < a + count; ++q) {
                    vec3 x = place[list[q].second] - sum;
                    s2 += glm::dot(x, x) / count;
                }
                *spread = std::sqrt(s2);
            }
            return sum;
        };
        std::vector<Node> nodes;
        int first = list[0].second, last = list[n - 1].second;
        for (int a = 0; a < n;) {
            // Make the group larger until the distance to the next group is larger than the width.
            int count = std::min(4, n - a);
            Node k_{};
            for (;; count = std::min(count * 3 / 2, n - a)) {
                float spread = 0, step = 0;
                k_.r = middle(a, count, &spread);
                int next = std::min(count, n - a - count);
                if (next > 0) step = glm::distance(k_.r, middle(a + count, next, nullptr));
                k_.side = std::sqrt(std::max(0.f, spread * spread - step * step / 12));
                k_.dense = count / std::max(step, 1e-3f);
                k_.thin = spread < .42f * step;
                if (k_.thin || count > 120 || next < count) break;
            }
            for (int q = a; q < a + count; ++q) {
                k_.heat += warm[list[q].second] / count;
                if (k_.thin) wide[list[q].second] = std::max(k_.side, 1e-3f);
            }
            nodes.push_back(k_);
            a += count;
        }
        // The line starts at the first piece and ends at the last piece.
        nodes.insert(nodes.begin(), {place[first], 0, warm[first], nodes[0].thin, 0});
        nodes.push_back({place[last], 0, warm[last], nodes.back().thin, 0});
        int N = int(nodes.size());
        // A group has only some pieces, thus its middle is not exactly on the middle line of the stream. Move
        // each point halfway to the line between its neighbours.
        for (int pass = 0; pass < 2; ++pass)
            for (int q = 1; q + 1 < N; ++q) {
                if (!nodes[q - 1].thin || !nodes[q].thin || !nodes[q + 1].thin) continue;
                float a = glm::distance(nodes[q - 1].r, nodes[q].r),
                      b = glm::distance(nodes[q].r, nodes[q + 1].r);
                if (a + b > 0)
                    nodes[q].r =
                        glm::mix(nodes[q].r, glm::mix(nodes[q - 1].r, nodes[q + 1].r, a / (a + b)), .5f);
            }
        float most = 0;
        for (auto &k_ : nodes) most = std::max(most, k_.thin ? k_.dense : 0);
        // Gas that is pulled apart becomes thin and dark. The eye sees the logarithm, thus a small exponent.
        auto shine = [&](const Node &k_) { return .62f * std::pow(k_.dense / std::max(most, 1e-20f), .3f); };
        for (int q = 0; q + 1 < N; ++q) {
            const Node &B = nodes[q], &E = nodes[q + 1];
            if (!B.thin || !E.thin) continue;
            // A centripetal Catmull-Rom curve: it goes through B and E, and its directions there (m, n)
            // follow from the neighbours. The square roots of the distances prevent loops and waves.
            vec3 b = B.r, e = E.r, old = b, m = e - b, n_ = m;
            float d1 = std::sqrt(glm::length(m)), d0 = q ? std::sqrt(glm::distance(nodes[q - 1].r, b)) : 0,
                  d2 = q + 2 < N ? std::sqrt(glm::distance(nodes[q + 2].r, e)) : 0;
            if (d1 <= 0) continue;
            if (d0 > .05f * d1)
                m = d1 * ((b - nodes[q - 1].r) / d0 - (e - nodes[q - 1].r) / (d0 + d1) + (e - b) / d1);
            if (d2 > .05f * d1)
                n_ = d1 * ((e - b) / d1 - (nodes[q + 2].r - b) / (d1 + d2) + (nodes[q + 2].r - e) / d2);
            float T = (B.heat + E.heat) / 2, d = std::max(glm::length((b + e) * .5f), 1e-6f);
            vec3 hot =
                blackbodyColour(std::clamp(T, 3400.f, 16000.f)) * (.7f + 1.1f * std::min(T / 9000, 2.f));
            float px = std::clamp(v.pixels((B.side + E.side) / 4, d), 1.6f, 2.6f);
            int parts = std::clamp(int(v.pixels(glm::distance(b, e), d) / 12), 1, 12);
            float s0 = shine(B), s1 = shine(E), before = s0;
            for (int z = 1; z <= parts; ++z) {
                float x = z / float(parts);
                float y = 1 - x;
                vec3 now = y * y * (1 + 2 * x) * b + x * x * (3 - 2 * x) * e + x * y * (y * m - x * n_);
                float bright = glm::mix(s0, s1, x);
                app.r.line(old, now, vec4(hot, before), vec4(hot, bright), px);
                app.r.line(old, now, vec4(hot, .16f * before), vec4(hot, .16f * bright), px * 3);
                old = now, before = bright;
            }
        }
    }
}

// Thousands of small bodies on flat and almost circular orbits look like one thin disc. This function counts
// how many pieces are at each distance from a planet. The shader ring.frag then draws a continuous ring.
void SystemView::findRings(const Sandbox &w) {
    const int bins = 1024;
    const double farthest = 12; // planet radii
    for (auto &q : rings) q.used = false;

    struct Orbit {
        double inner, outer;
        dvec3 up;
        uint8_t stuff;
    };

    std::vector<Orbit> list;
    for (auto &b : bodies) {
        const Thing &t = *b.t;
        if (t.minor || shines(t) || t.kind == Kind::BlackHole || w.before.pieces.size() < 60) continue;
        double mu = kmG * t.mass * w.opt.gravity, R = t.radius;
        dvec3 up(0), middle(0);
        list.clear();
        for (auto &p : w.before.pieces) {
            dvec3 x = p.r - t.r, u = p.v - t.v;
            double d = glm::length(x), E = .5 * glm::dot(u, u) - mu / d;
            if (d > farthest * R || E >= 0 || p.stuff == Piece::Gas) continue;
            dvec3 h = glm::cross(x, u);
            double a = -mu / (2 * E), e = std::sqrt(std::max(0., 1 - glm::dot(h, h) / (mu * a)));
            if (e > .3 || a * (1 - e) < 1.03 * R || a * (1 + e) > farthest * R) continue;
            list.push_back({a * (1 - e) / R, a * (1 + e) / R, glm::normalize(h), p.stuff});
            up += list.back().up;
            middle += x / d;
        }
        if (list.size() < 60) continue;
        up = glm::normalize(up);
        std::erase_if(list, [&](const Orbit &o) { return glm::dot(o.up, up) < .99; });
        if (list.size() < 60) continue;

        auto it = std::find_if(rings.begin(), rings.end(), [&](const Ring &q) { return q.host == t.id; });
        if (it == rings.end()) {
            rings.push_back({t.id, up});
            it = rings.end() - 1;
            it->table.assign(bins, vec4(0));
            glCreateTextures(GL_TEXTURE_2D, 1, &it->map);
            glTextureStorage2D(it->map, 1, GL_RGBA16F, bins, 1);
            glTextureParameteri(it->map, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(it->map, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        }
        it->used = true;
        it->up = glm::normalize(it->up * .8 + up * .2);
        // Each piece is somewhere between its nearest and its farthest point. Spread it over this distance.
        std::vector<vec4> sum(bins, vec4(0));
        static const vec3 colours[] = {{.46f, .40f, .34f}, {.86f, .84f, .80f}, {.38f, .34f, .31f}, {0, 0, 0}};
        for (auto &o : list) {
            int a = std::clamp(int((o.inner - 1) / (farthest - 1) * bins) - 3, 0, bins - 1),
                e = std::clamp(int((o.outer - 1) / (farthest - 1) * bins) + 3, 0, bins - 1);
            for (int i = a; i <= e; ++i) sum[i] += vec4(colours[o.stuff], 1) / float(e - a + 1);
        }
        double all = 0, area = 0;
        for (int i = 0; i < bins; ++i) {
            float r = 1 + (i + .5f) / bins * float(farthest - 1);
            sum[i] = sum[i].a > 0 ? vec4(vec3(sum[i]) / sum[i].a, sum[i].a / r) : vec4(0);
            if (sum[i].a > 0) all += sum[i].a * sum[i].a, area += sum[i].a;
        }
        // Young debris is only on one side of the planet. It needs some turns until it is a ring.
        double oneSide = glm::length(middle) / list.size();
        float mean = float(all / area), thick = 1.3f * std::min(1.f, list.size() / 700.f) *
                                                float(std::clamp((.45 - oneSide) / .35, 0., 1.));
        for (int i = 0; i < bins; ++i) {
            vec4 q(vec3(sum[i]), 1 - std::exp(-thick * sum[i].a / mean));
            vec4 &old = it->table[i];
            if (old.a < .01f) old = vec4(vec3(q), old.a);
            old = glm::mix(old, q.a > 0 ? q : vec4(vec3(old), 0), .2f);
        }
    }
    for (auto &q : rings) {
        q.inner = q.outer = 0;
        for (int i = 0; i < bins; ++i) {
            if (!q.used) q.table[i].a *= .5f; // the debris is gone: the ring disappears in one second
            if (q.table[i].a > .01f) q.outer = 1 + (i + 1.) / bins * (farthest - 1);
        }
        glTextureSubImage2D(q.map, 0, 0, 0, bins, 1, GL_RGBA, GL_FLOAT, q.table.data());
    }
    std::erase_if(rings, [](const Ring &q) {
        if (q.outer == 0) glDeleteTextures(1, &q.map);
        return q.outer == 0;
    });
}

// A dense disc of debris as one thin surface. The table of the ring has the colour for each distance.
void SystemView::ring(const View &v, const Ring &q) {
    const Shown *b = find(q.host);
    if (!b || b->radius > b->t->radius * 1.5) return; // too small on the screen
    dvec3 z = q.up, x = glm::normalize(glm::cross(std::abs(z.z) < .9 ? dvec3(0, 0, 1) : dvec3(1, 0, 0), z));
    ringS.use();
    ringS.set("uCentre", vec3((b->r - v.eye) / b->t->radius));
    ringS.set("uUnit", float(b->t->radius));
    ringS.set("uOuter", float(q.outer * 1.02));
    ringS.set("uEdge", vec2(1, 12));
    ringS.set("uRot", mat3(dmat3(x, glm::cross(z, x), z)));
    ringS.set("uSun", vec3(b->sun >= 0 ? glm::normalize(bodies[b->sun].r - b->r) : lampWay));
    ringS.set("uSunColour", vec3(1));
    glBindTextureUnit(0, q.map);
    app.r.blend(1);
    glDepthMask(0);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDepthMask(1);
    app.r.blend(0);
}

// ------------------------------------------------------------------ Light effects

// While two objects overlap, the rock or the gas at the contact is very hot. The two surfaces meet in a
// circle. Many points of light on this circle show the shock.
void SystemView::contacts(const View &v, const Sandbox &w) {
    for (auto &c : w.before.touches) {
        const Shown *A = find(c.a), *B = find(c.b);
        if (!A || !B) continue;
        dvec3 x = B->r - A->r;
        double d = glm::length(x), Ra = A->t->radius, Rb = B->t->radius;
        if (d > Ra + Rb || d < 1e-6) continue;
        double h = std::clamp((d * d + Ra * Ra - Rb * Rb) / (2 * d), -Ra, Ra), R = std::sqrt(Ra * Ra - h * h);
        if (R <= 0) R = .3 * Rb;
        dvec3 n = x / d,
              e = glm::normalize(glm::cross(std::abs(n.z) < .9 ? dvec3(0, 0, 1) : dvec3(1, 0, 0), n)),
              f = glm::cross(n, e), m = A->r + n * h;
        bool stars = shines(*A->t);
        vec3 hot = blackbodyColour(stars ? 16000 : 3400);
        float strong = std::min(1.f, float(R / (.5 * Rb))), away = float(glm::distance(m, v.eye));
        for (int i = 0; i < 90; ++i) {
            Rng g{uint64_t(i) * 977 + uint64_t(app.wall * 20) * 131};
            double a = (i + g.uniform()) * 2 * k::pi / 90, r = R * (1 + .16 * g.uniform());
            dvec3 p = m + (e * cos(a) + f * sin(a)) * r + n * (Rb * .12 * g.normal());
            app.r.points.push_back({v.rel(p), std::clamp(v.pixels(R * .34, away), 2.f, 160.f),
                                    vec4(hot, strong * float(.35 + .5 * g.uniform()))});
        }
        app.r.points.push_back(
            {v.rel(m), std::clamp(v.pixels(R * 4.5, away), 6.f, 900.f), vec4(hot, .5f * strong)});
    }
}

// The short light of an impact. "nova" selects the explosions of stars, which come later in the picture.
void SystemView::flashes(const View &v, bool nova) {
    for (auto &f : flash) {
        const Event &e = f.event;
        if ((e.type == Event::Nova) != nova) continue;
        double age = app.wall - f.start;
        dvec3 p = e.at;
        if (e.id) {
            const Shown *b = find(e.id);
            if (!b) continue;
            p += b->r;
        }
        float px = v.pixels(std::max(e.size, 1.), glm::distance(p, v.eye)), size = 0, power = 0;
        vec3 c(1, .82f, .6f);
        switch (e.type) {
        case Event::Hit:
            size = std::clamp(px * 14, 60.f, 700.f);
            power = float(3.2 * std::exp(-age * 3.2));
            break;
        case Event::Merge:
        case Event::Shatter:
            size = std::clamp(px * 9, 70.f, 900.f);
            power = float(1.6 * std::exp(-age * 2.4));
            break;
        case Event::Swallow:
            size = std::clamp(px * 8, 40.f, 400.f);
            power = float(1.2 * std::exp(-age * 2.5));
            break;
        case Event::Nova:
            size = float(v.h * 2.2);
            power = float(9 * std::exp(-age * 1.7));
            c = {.8f, .88f, 1};
            break;
        case Event::Waves:
            size = std::clamp(px * 20, 60.f, 500.f);
            power = float(1.5 * std::exp(-age * 2.));
            c = {.6f, .7f, 1};
            break;
        default:
            continue;
        }
        app.r.points.push_back({v.rel(p), size, vec4(c, power)});
        // Two black holes are one now: rings of gravitational waves go away. Light needs less than a second
        // for this distance, thus the rings are slower than in reality.
        if (e.type == Event::Waves)
            for (int q = 0; q < 5; ++q) {
                double r = (age - q * .13) * 14 * std::max(e.size, 1.);
                if (r > 0)
                    circleLine(app, v, p, r,
                               vec4(.6f, .72f, 1, float(.8 * std::exp(-age * 1.3) / (1 + q * .4))));
            }
    }
}

// The trails and the ellipses of the present orbits.
void SystemView::lines(const View &v, const Sandbox &w, double time) {
    float weak = float(1 - .7 * eye.dark); // next to a bright planet, the paths of the others are weaker
    double most = 0;
    for (auto &b : bodies) most = std::max(most, b.t->mass);
    // Three or more objects with similar masses have no simple ellipses.
    bool wild = std::count_if(bodies.begin(), bodies.end(),
                              [&](const Shown &b) { return b.t->mass > .1 * most; }) > 2;
    // The object that stands still in the picture: the camera follows it, or its star.
    uint32_t root = still;
    for (int up = 0; up < 8; ++up) {
        const Thing *t = w.find(root);
        uint32_t next = t ? centreOf(w, *t) : 0;
        if (!next) break;
        root = next;
    }
    const Shown *fixed = find(root);
    if (orbits)
        for (auto &b : bodies) {
            if (b.t->minor || (wild && b.t->mass > .1 * most)) continue;
            dvec3 r, u;
            double m;
            if (!centre(w, b, time, r, u, m)) continue;
            // The motion around the common centre of mass has the same shape as the motion around the host.
            // It is smaller by the factor f. The host moves on the opposite side.
            double mu = kmG * w.opt.gravity * (m + b.t->mass), f = m / (m + b.t->mass), g = 1 - f;
            dvec3 x = b.r - r, y = b.v - u, middle = r + x * g;
            orbitLine(app, v, middle, mu * f * f * f, x * f, y * f, vec4(colour(b), .34f * weak), 1.2f);
            if (g > .04)
                orbitLine(app, v, middle, mu * g * g * g, -x * g, -y * g, vec4(colour(b), .34f * weak), 1.2f);
        }
    if (!trails) return;
    for (auto it = trail.begin(); it != trail.end();) {
        auto &q = it->second;
        const Shown *b = find(it->first);
        if (b) q.colour = colour(*b);
        size_t n = q.points.size();
        while (n > 0 && q.points[n - 1].t > time) --n; // the last points can be in the future
        if (n == 0) {
            it = !b && q.points.empty() ? trail.erase(it) : std::next(it);
            continue;
        }
        double span = std::max(time - q.points.front().t, 1e-30), fade = 1;
        if (!b) { // the object is gone: its trail slowly disappears
            fade = 1 - (time - q.points[n - 1].t) / (.6 * std::max(q.points[n - 1].t - q.points[0].t, 1e-30));
            if (fade <= 0) {
                ++it;
                continue;
            }
        }
        // The centre of the present orbit. Points with a different centre use the place of that object now.
        uint32_t home = 0;
        dvec3 c(0), u;
        double m;
        if (b && centre(w, *b, time, c, u, m)) {
            size_t members = 1;
            for (size_t i = 0; i < w.s.things.size(); ++i)
                if (w.s.things[i].id == it->first) {
                    home = centreOf(w, w.s.things[i]);
                    members = w.home(i).members;
                }
            if (members == 1) c += (b->r - c) * (b->t->mass / (b->t->mass + m)); // see record()
        }
        auto place = [&](const Sample &s, dvec3 &x) {
            if (s.home == 0)
                x = !fixed ? s.r : it->first == root ? fixed->r : s.r - where(root, s.t) + fixed->r;
            else if (s.home == home)
                x = c + s.r;
            else if (const Shown *h = find(s.home))
                x = h->r + s.r;
            else
                return false;
            return true;
        };
        dvec3 x, y;
        for (size_t i = 1; i <= n; ++i) {
            const Sample &s = q.points[i - 1];
            if (!place(s, x)) continue;
            if (i < n) {
                if (q.points[i].home != s.home || !place(q.points[i], y)) continue;
                if (q.known.size() > 1 && q.part(s.t) != q.part(q.points[i].t)) continue; // a gap
            } else if (b && s.home == home && q.part(s.t) == q.part(time))
                y = b->r;
            else
                continue;
            // The newest part is bright. `old` = 1 is the start of the trail.
            float old = float((time - s.t) / span), index = float(n - i) / 420;
            float a = std::pow(std::max(0.f, 1 - std::max(old * .8f, index)), 1.6f) * float(fade) * weak;
            if (a < .01f) continue;
            vec4 k_(q.colour, .85f * a);
            app.r.line(v.rel(x), v.rel(y), k_, k_, 1.7f);
        }
        ++it;
    }
}

// ------------------------------------------------------------------ The picture

void SystemView::draw(const View &v, const Sandbox &w, double time) {
    auto &r = app.r;
    r.exposure = float(1.12 * eye.exposure);
    r.bloom = float(glm::mix(.06, .012, eye.dark)); // little glow: space has no air that scatters light
    r.vignette = .2f;
    r.contrast = float(glm::mix(1.06, 1.2, eye.dark));
    sky.draw(r, eye);
    ++frame;

    // Stars and planets from far to near, because their air and their light are transparent.
    std::vector<int> order(bodies.size());
    std::iota(order.begin(), order.end(), 0);
    auto away = [&](int i) { return glm::distance(bodies[i].r, v.eye); };
    std::sort(order.begin(), order.end(), [&](int a, int b) { return away(a) > away(b); });
    for (int i : order) {
        const Shown &b = bodies[i];
        if (b.t->kind == Kind::BlackHole) continue;
        if (shines(*b.t)) {
            star(v, b);
            continue;
        }
        if (b.pixels > .4f) painter.draw(r, look(v, b));
        if (b.pixels < 5 && !b.t->minor) // a small planet is easier to see with some light around it
            r.points.push_back({v.rel(b.r), 10, vec4(colour(b), .5f)});
        // Ice near a star becomes gas: the coma and the tails of a comet
        if (b.t->mix.water > .3 && b.t->mass < 1e20 && b.sun >= 0 && b.warm > 140) {
            const Shown &s = bodies[b.sun];
            dvec3 x = (b.r - s.r) / k::au_km, u = (b.v - s.v) * (86400 / k::au_km);
            const double sun = 2.9591220828559093e-4; // G * mass of the Sun in au^3 / day^2
            double suns = s.t->mass / k::Msun, near_ = 278.6 / b.warm;
            cometTail(app, v, s.r, x, u, sun * suns, s.t->light / suns,
                      std::clamp(std::pow(3.2 / (near_ * near_), 2.5), 0., 30.), int(b.t->id));
        }
    }
    if (frame % 8 == 1) findRings(w);
    for (auto &q : rings) ring(v, q);
    debris(v, w, time);
    contacts(v, w);
    flashes(v, false);
    r.flush();

    // The last steps read the finished picture: bent light near black holes, and the gas of exploded stars.
    for (int i : order)
        if (bodies[i].t->kind == Kind::BlackHole) hole(v, bodies[i]);
    // The paths are not real light, thus the black holes do not bend them.
    if (app.ov.paths) {
        lines(v, w, time);
        r.flush();
    }
    if (!w.before.blasts.empty()) {
        r.copyPicture();
        for (auto &b : w.before.blasts) explosion(v, b, time);
    }
    flashes(v, true); // the light of a supernova is stronger than everything else
    r.flush();
}
} // namespace qc
