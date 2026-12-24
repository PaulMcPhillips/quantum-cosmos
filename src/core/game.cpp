// The rules of the mini-game, part 1: objects to launch, timeline, forecast and files.
// The start systems are in systems.cpp, and the missions are in missions.cpp.
#include "game.h"
#include "constants.h"
#include <charconv>
#include <chrono>

namespace qc {
// Seconds of real time since `start`.
static double elapsed(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// ------------------------------------------------------------------ 1. Objects

// The list of the objects in the menu "Launch": name, type, composition, and the limits of the mass.
const std::vector<LaunchType> &launchTypes() {
    constexpr double moon = 7.342e22;
    constexpr Layers gas{0, 0, 0, 1}, giant{.02, .04, .02, .92};
    static const std::vector<LaunchType> list{
        {"Asteroid",
         "A rock without air. It has a diameter of some kilometres.",
         Kind::Planet,
         1,
         .001,
         1e6,
         1e15,
         "x 10\u00b9\u2075 kg",
         {.15, .85, 0, 0}},
        {"Comet",
         "Ice and dust. Near a star, the ice becomes gas, and a tail grows.",
         Kind::Planet,
         1,
         .01,
         1e5,
         1e13,
         "x 10\u00b9\u00b3 kg",
         {0, .3, .7, 0}},
        {"Moon",
         "A small world of rock. 1 = our Moon.",
         Kind::Planet,
         1,
         .001,
         3,
         moon,
         "Moons",
         {.03, .97, 0, 0}},
        {"Rocky planet",
         "An iron core and a mantle of rock. 1 = the Earth.",
         Kind::Planet,
         1,
         .02,
         10,
         k::Mearth,
         "Earths",
         {.325, .6745, .0005, 0}},
        {"Ocean planet",
         "40 % of its mass is water.",
         Kind::Planet,
         2,
         .1,
         15,
         k::Mearth,
         "Earths",
         {.2, .4, .4, 0}},
        {"Ice giant",
         "Water, ammonia and methane with a layer of hydrogen. Uranus has 14.5 Earths.",
         Kind::Planet,
         15,
         5,
         60,
         k::Mearth,
         "Earths",
         {.07, .24, .61, .08}},
        {"Gas giant", "Hydrogen and helium. 1 = Jupiter.", Kind::Planet, 1, .1, 12.9, k::Mjup, "Jupiters",
         giant},
        {"Brown dwarf", "Too heavy for a planet, too light for a star. Above 78 Jupiters, fusion starts.",
         Kind::BrownDwarf, 40, 13, 77, k::Mjup, "Jupiters", gas},
        {"Star", "Light, size and colour follow from the mass. 1 = the Sun.", Kind::Star, 1, .08, 120,
         k::Msun, "Suns", gas},
        {"White dwarf",
         "The hot core of a dead star. It has the size of the Earth.",
         Kind::WhiteDwarf,
         .6,
         .2,
         1.43,
         k::Msun,
         "Suns",
         {0, .3, .7, 0}},
        {"Neutron star",
         "The core of an exploded star. It has a radius of 12 km.",
         Kind::NeutronStar,
         1.4,
         1.1,
         2.04,
         k::Msun,
         "Suns",
         {1, 0, 0, 0}},
        {"Black hole",
         "Nothing can leave it, not even light.",
         Kind::BlackHole,
         10,
         3,
         1e9,
         k::Msun,
         "Suns",
         {1, 0, 0, 0}},
        {"Ring of debris",
         "Many small bodies around the nearest heavy object. Moons can grow in it.",
         Kind::Planet,
         .5,
         .0001,
         100,
         moon,
         "Moons",
         {.05, .75, .2, 0},
         true}};
    return list;
}

Thing makeLaunch(int type, double amount, const std::string &name) {
    const LaunchType &l = launchTypes()[type];
    return makeThing(l.kind, std::clamp(amount, l.least, l.most) * l.unit, l.mix, name);
}

// ------------------------------------------------------------------ 3. Timeline

void Timeline::begin(Sandbox start) {
    sim = std::move(start);
    sim.load(sim.s);
    now = sim.s.t;
    actions.clear();
    done = 0;
    frames.clear(0);
    every = 4;
    save();
}

// Saves the present state. When the list is full, the recorder removes each second state. Then the distance
// between two states is twice as long, also for the next ones.
void Timeline::save() {
    if (frames.add(sim.s.t, {sim.s, sim.opt, done})) every *= 2;
    steps = 0;
}

void Timeline::begin(const Setup &s) {
    begin(startSystem(s));
    if (s.event) actions.push_back({s.later, s.laterName, s.event, true, false});
}

// Changes the end of the last step: the state is then exactly at the time t. The player can act at any time,
// but the simulation selects the length of its steps. Thus the last step must be calculated again.
void Timeline::stopAt(double t) {
    if (sim.s.t <= t) return;
    sim.load(sim.before);
    for (int i = 0; i < 100000 && sim.s.t < t; ++i) sim.step(t);
    sim.load(sim.s);
}

bool Timeline::run(double until, double seconds) {
    auto start = std::chrono::steady_clock::now();
    for (;;) {
        bool waits = done < actions.size(); // there is one more action
        if (waits && actions[done].time <= sim.s.t && actions[done].time <= until) {
            actions[done++].run(sim);
            sim.load(sim.s);
            continue;
        }
        if (sim.s.t >= until) break;
        sim.step(1e300); // always the longest possible step, thus a second calculation gives the same steps
        if (waits && sim.s.t > actions[done].time) stopAt(actions[done].time);
        if (onStep) onStep(sim);
        if (++steps >= every && sim.s.t > frames.last()) save();
        if (elapsed(start) > seconds) break;
    }
    now = std::clamp(until, sim.before.t, sim.s.t);
    return sim.s.t >= until;
}

bool Timeline::seek(double t, double seconds) {
    t = std::max(0., t);
    double at = 0;
    const Frame *f = frames.find(t, at);
    // Load a saved state to go back, and also if it is nearer to the target than the present state.
    if (f && (t < sim.before.t || at > sim.s.t)) {
        sim.opt = f->opt;
        sim.load(f->state);
        done = f->done;
        steps = 0;
    }
    return run(t, seconds);
}

void Timeline::act(const std::string &name, std::function<void(Sandbox &)> run, bool launch) {
    insert({now, name, std::move(run), false, launch, false});
}

void Timeline::automatic(const std::string &name, std::function<void(Sandbox &)> run) {
    insert({now, name, std::move(run), false, false, true});
}

// Does an action at the time `now` and adds it to the list.
void Timeline::insert(Action a) {
    // The future changes now. Later actions of the player are not correct any more.
    for (size_t i = actions.size(); i-- > done;)
        if (!actions[i].planned) actions.erase(actions.begin() + i);
    if (onChange) onChange(now);
    stopAt(now);
    frames.removeIf([&](double t, const Frame &f) { return t > now || f.done > done; });
    actions.insert(actions.begin() + done, std::move(a));
    actions[done++].run(sim);
    sim.load(sim.s);
}

double Timeline::undo(double seconds) {
    size_t i = actions.size();
    while (i > 0 && (actions[i - 1].planned || actions[i - 1].automatic)) --i;
    if (i == 0) return -1;
    double t = actions[--i].time, at = 0;
    // Later automatic actions were a result of this action, thus they go too.
    for (size_t j = actions.size(); j-- > i;)
        if (!actions[j].planned) actions.erase(actions.begin() + j);
    frames.removeIf([&](double, const Frame &f) { return f.done > i; });
    const Frame *f = frames.find(t, at);
    if (!f) return -1;
    if (onChange) onChange(t);
    sim.opt = f->opt;
    sim.load(f->state);
    done = f->done;
    steps = 0;
    run(t, seconds);
    return t;
}

// How many objects the player launched up to the present time. The missions count them for the stars.
int Timeline::launches() const {
    int n = 0;
    for (size_t i = 0; i < done; ++i) n += actions[i].launch;
    return n;
}

bool Timeline::canUndo() const {
    return std::any_of(actions.begin(), actions.end(),
                       [](const Action &a) { return !a.planned && !a.automatic; });
}

int Timeline::laterActions() const {
    int n = 0;
    for (size_t i = done; i < actions.size(); ++i) n += !actions[i].planned && !actions[i].automatic;
    return n;
}

Sandbox Timeline::at(double t) const {
    Sandbox c;
    c.opt = sim.opt;
    c.load(sim.s.t <= t ? sim.s : sim.before);
    for (int i = 0; i < 100000 && c.s.t < t; ++i) c.step(t);
    c.load(c.s);
    return c;
}

// ------------------------------------------------------------------ 4. Forecast

bool zoneAround(const Sandbox &w, const Home &h, double &inner, double &outer) {
    // The stars of the group. The zone uses the light of all stars and the colour of the brightest star.
    Thing sum;
    double brightest = 0;
    for (auto &t : w.s.things) {
        bool member = h.index >= 0 && (&t == &w.s.things[h.index] ||
                                       (h.members > 1 && t.mass > .01 * w.s.things[h.index].mass));
        if (!member || t.light <= 0 || t.kind == Kind::BlackHole) continue;
        sum.light += t.light;
        if (t.light > brightest) sum.temperature = t.temperature;
        brightest = std::max(brightest, t.light);
    }
    if (sum.light <= 0) return false;
    habitableZone(sum, inner, outer);
    return true;
}

void Forecaster::begin(const Sandbox &now, const Thing &t) {
    f = {};
    c = Sandbox{};
    c.opt = now.opt;
    c.opt.discs = false;
    c.opt.maxPieces = 0;
    c.s.t = start = now.s.t;
    c.s.next = now.s.next;
    c.s.blasts = now.s.blasts;
    Home h = now.around(t.r);
    uint32_t host = h.index < 0 ? 0 : now.s.things[h.index].id;
    double reach = h.index < 0 ? 0 : glm::distance(t.r, now.s.things[h.index].r);

    // A moon needs small steps. If the new object does not orbit the planet of this moon, the calculation is
    // much faster with only one body for the planet and its moon.
    std::vector<Thing> list = now.s.things;
    std::vector<char> gone(list.size(), 0);
    for (size_t i = 0; i < list.size(); ++i) {
        int p = now.parent(i);
        if (p < 0 || list[p].id == host || list[i].id == host || gone[p] || list[i].mass > .1 * list[p].mass)
            continue;
        Thing &a = list[p], &b = list[i];
        double m = a.mass + b.mass;
        a.r = (a.mass * a.r + b.mass * b.r) / m;
        a.v = (a.mass * a.v + b.mass * b.v) / m;
        a.mass = a.sized = m;
        gone[i] = 1;
    }
    // The 14 heaviest objects are sufficient.
    std::vector<double> masses;
    for (size_t i = 0; i < list.size(); ++i)
        if (!gone[i]) masses.push_back(list[i].mass);
    std::sort(masses.begin(), masses.end(), std::greater<>());
    double least = masses.size() > 14 ? masses[13] : 0;
    for (size_t i = 0; i < list.size(); ++i)
        if (!gone[i] && (list[i].mass >= least || list[i].id == host)) c.s.things.push_back(list[i]);
    id = c.add(t);

    // The centre of the path: the host, and the heavy objects that are near to it.
    centre.clear();
    for (auto &o : c.s.things)
        if (o.id == host || (h.members > 1 && o.id != id && o.mass >= .01 * now.s.things[h.index].mass &&
                             glm::distance(o.r, now.s.things[h.index].r) <= .5 * reach))
            centre.push_back(o.id);
    f.host = host;
    limit = 1e300;
    if (h.index >= 0) {
        dvec3 x = t.r - h.r, u = t.v - h.v;
        double mu = kmG * c.opt.gravity * (h.mass + t.mass);
        far = 40 * glm::length(x);
        if (mu > 0 && .5 * glm::dot(u, u) < mu / glm::length(x)) {
            Elements e = elementsFromState(mu, x, u);
            f.orbits = true;
            f.nearest = e.a * (1 - e.e);
            f.farthest = e.a * (1 + e.e);
            f.period = 2 * k::pi * std::sqrt(e.a * e.a * e.a / mu);
            limit = 2.5 * f.period;
        }
    } else
        far = 1e300;
    complete = false;
    sample(0);
}

// Adds one place of the path. x = 0..1 is the time in the last step.
void Forecaster::sample(double x) {
    double t = c.before.t + x * (c.s.t - c.before.t);
    auto place = [&](uint32_t which, dvec3 &r) {
        for (size_t i = 0; i < c.before.things.size(); ++i)
            if (c.before.things[i].id == which) {
                dvec3 v;
                c.between(i, t, r, v);
                return c.before.things[i].mass;
            }
        return 0.;
    };
    dvec3 me, middle(0), r;
    double mass = 0;
    if (place(id, me) == 0) return;
    for (uint32_t q : centre) {
        double m = place(q, r);
        middle += m * r;
        mass += m;
    }
    if (mass > 0) middle /= mass;
    f.path.push_back(me - middle);
    f.time.push_back(t - start);
    // The nearest approach to the other objects, relative to the radius in which they hold a satellite
    for (auto &o : c.before.things) {
        if (o.id == id || o.id == f.host || mass == 0) continue;
        place(o.id, r);
        double d = glm::distance(r, me), hill = glm::distance(r, middle) * std::cbrt(o.mass / (3 * mass));
        if (d < 2.5 * hill && (f.passes == 0 || d / hill < score)) {
            score = d / hill;
            f.passes = o.id;
            f.passTime = t - start;
            f.passDistance = d;
            f.passAt = r - middle;
        }
    }
}

bool Forecaster::grow(double seconds) {
    auto begin = std::chrono::steady_clock::now();
    while (!complete) {
        c.step(1e300);
        for (int i = 1; i <= 5; ++i) sample(i / 5.);
        const Thing *t = c.find(id);
        for (auto &q : c.s.touches)
            if (q.a == id || q.b == id) f.hits = q.a == id ? q.b : q.a;
        if (!t && !f.hits) f.hits = f.host; // two very dense objects become one immediately
        if (t && t->strain > 5.25) {        // the tides are too strong, see Sandbox::tides()
            f.breaks = true;
            double strongest = 0;
            for (auto &o : c.s.things) {
                double w = o.id == id ? 0 : o.mass / std::pow(glm::distance(o.r, t->r), 3);
                if (w > strongest) strongest = w, f.hits = o.id;
            }
        }
        f.hitTime = c.s.t - start;
        dvec3 last = f.path.empty() ? dvec3(0) : f.path.back();
        complete = f.hits || !t || f.hitTime > limit || glm::length(last) > far || f.path.size() > 6000 ||
                   c.s.things.size() < 2;
        if (t) f.leaves = !f.orbits && !f.hits && c.bond(t->r, t->v, id) > 0;
        if (elapsed(begin) > seconds) break;
    }
    return complete;
}

Forecast forecast(const Sandbox &now, const Thing &t, double seconds) {
    Forecaster x;
    x.begin(now, t);
    x.grow(seconds);
    return x.f;
}

// ------------------------------------------------------------------ 6. Files

// Writes a simple text file with commas. Each line is one object. %.17g writes a number without any loss.
// false: the file cannot be written.
bool saveSystem(const Sandbox &w, const std::string &file, const FileView &v) {
    auto clean = [](std::string name) { // these characters have a special function in the file
        for (char &c : name)
            if (c == ',' || c == '"' || c == '\n' || c == '\r') c = ' ';
        return name;
    };
    FILE *f = fopen(file.c_str(), "w");
    if (!f) return false;
    fprintf(f, "QuantumCosmos system, version 1. Units: kg, km, km/s, K\n");
    fprintf(f, "options,%.17g,%d,%d,%d\n", w.opt.gravity, w.opt.relativity, w.opt.tides, w.opt.discs);
    if (v.clock > 0 && v.width > 0)
        fprintf(f, "view,%s,%.17g,%.17g\n", clean(v.focus).c_str(), v.clock, v.width);
    for (auto &t : w.s.things) {
        fprintf(f, "thing,%s,%d", clean(t.name).c_str(), int(t.kind));
        for (double x :
             {t.mass,     t.radius,       t.r.x,           t.r.y,           t.r.z,    t.v.x,
              t.v.y,      t.v.z,          t.spin.x,        t.spin.y,        t.spin.z, t.turn,
              t.mix.iron, t.mix.rock,     t.mix.water,     t.mix.gas,       t.light,  t.temperature,
              t.heat,     double(t.seed), double(t.minor), double(t.player)})
            fprintf(f, ",%.17g", x);
        fprintf(f, "\n");
    }
    for (auto &p : w.s.pieces) {
        if (p.mass <= 0) continue; // only for the picture
        fprintf(f, "piece,%d", int(p.stuff));
        for (double x : {p.mass, double(p.radius), double(p.heat), p.r.x, p.r.y, p.r.z, p.v.x, p.v.y, p.v.z})
            fprintf(f, ",%.17g", x);
        fprintf(f, "\n");
    }
    for (auto &b : w.s.blasts) { // the gas of exploded stars
        fprintf(f, "gas");
        for (double x : {b.mass, b.speed, b.size, w.s.t - b.time, b.r.x, b.r.y, b.r.z, b.v.x, b.v.y, b.v.z})
            fprintf(f, ",%.17g", x);
        fprintf(f, "\n");
    }
    return fclose(f) == 0;
}

// A file can come from a different person, or it can be damaged. Thus this function checks each value.
bool loadSystem(const std::string &file, Sandbox &w, FileView *v) {
    Sandbox n;
    FileView seen;
    std::vector<double> x;
    std::vector<Blast> gas;
    bool known = false; // the file has the line with the options. A system without objects is correct, too
    // Changes the texts from the column `first` into numbers. false: a text is not a normal number.
    auto numbers = [&](const std::vector<std::string> &row, size_t first, size_t count) {
        if (row.size() != first + count) return false;
        x.resize(count);
        for (size_t i = 0; i < count; ++i) {
            const std::string &t = row[first + i];
            auto r = std::from_chars(t.data(), t.data() + t.size(), x[i]);
            if (r.ec != std::errc() || r.ptr != t.data() + t.size() || !std::isfinite(x[i])) return false;
        }
        return true;
    };
    // Checks a mass, a radius, a place and a speed. Debris falls to a black hole with the simple formula of
    // Paczynski & Wiita, and it can be a little faster than light there. Thus the limit is higher.
    auto sane = [](double mass, double radius, dvec3 r, dvec3 v) {
        return mass > 0 && mass < 1e43 && radius > 0 && radius < 1e14 && glm::length(r) < 1e18 &&
               glm::length(v) < 3 * k::c_km;
    };
    for (auto &row : readCsv(file)) {
        if (row.empty()) continue;
        if (row[0] == "options") {
            if (!numbers(row, 1, 4) || x[0] < 0 || x[0] > 100) return false;
            known = true;
            n.opt.gravity = x[0];
            n.opt.relativity = x[1] != 0;
            n.opt.tides = x[2] != 0;
            n.opt.discs = x[3] != 0;
        } else if (row[0] == "view") {
            if (!numbers(row, 2, 2) || x[0] <= 0 || x[0] > 1e15 || x[1] <= 0 || x[1] > 1e18) return false;
            seen = {x[0], x[1], row[1].substr(0, 60)};
        } else if (row[0] == "thing") {
            // More objects than the player can launch: fragments and new moons need some space, too.
            if (!numbers(row, 2, 23) || x[0] < 0 || x[0] > int(Kind::BlackHole) ||
                n.s.things.size() >= mostThings + 100)
                return false;
            Thing t;
            t.name = row[1].substr(0, 60);
            t.kind = Kind(int(x[0]));
            t.mass = t.sized = x[1];
            t.radius = x[2];
            t.r = {x[3], x[4], x[5]};
            t.v = {x[6], x[7], x[8]};
            t.spin = {x[9], x[10], x[11]};
            t.turn = std::fmod(x[12], 2 * k::pi);
            t.mix = {x[13], x[14], x[15], x[16]};
            t.light = x[17];
            t.temperature = std::clamp(x[18], 0., 1e8);
            t.heat = std::clamp(x[19], 0., 7000.);
            t.seed = float(x[20]);
            t.minor = x[21] != 0;
            t.player = x[22] != 0;
            // The light of a black hole follows from the gas that falls in, see measure(). The file only has
            // the light. Thus calculate the gas (kg/s) from it.
            if (t.kind == Kind::BlackHole) t.feed = t.light * k::Lsun / (.1 * k::c * k::c);
            double parts = t.mix.iron + t.mix.rock + t.mix.water + t.mix.gas;
            // The surface of a turning object cannot be faster than light (with some reserve), and nothing is
            // smaller than a black hole with the same mass.
            double most = 10 * t.mass * t.radius * k::c_km, hole = 2 * kmG * t.mass / (k::c_km * k::c_km);
            if (!sane(t.mass, t.radius, t.r, t.v) || t.radius < .99 * hole || t.light < 0 || t.light > 1e16 ||
                std::max({std::abs(t.spin.x), std::abs(t.spin.y), std::abs(t.spin.z)}) > most ||
                std::min({t.mix.iron, t.mix.rock, t.mix.water, t.mix.gas}) < 0 || std::abs(parts - 1) > .02)
                return false;
            n.add(t);
        } else if (row[0] == "piece") {
            if (!numbers(row, 1, 10) || x[0] < 0 || x[0] > int(Piece::Gas) ||
                int(n.s.pieces.size()) >= n.opt.maxPieces)
                return false;
            Piece p;
            p.stuff = uint8_t(x[0]);
            p.mass = x[1];
            p.radius = float(x[2]);
            p.heat = float(std::clamp(x[3], 0., 1e6));
            p.r = {x[4], x[5], x[6]};
            p.v = {x[7], x[8], x[9]};
            p.id = n.s.next++;
            if (!sane(p.mass, p.radius, p.r, p.v)) return false;
            n.s.pieces.push_back(p);
        } else if (row[0] == "gas") {
            if (!numbers(row, 1, 10) || gas.size() >= 100) return false;
            Blast b{-x[3], x[0], x[1], x[2], {x[4], x[5], x[6]}, {x[7], x[8], x[9]}};
            // The loaded system starts at the time 0, thus the explosion was before.
            if (!sane(b.mass, b.size, b.r, b.v) || b.speed <= 0 || b.speed > k::c_km || x[3] < 0 ||
                x[3] > 1e18)
                return false;
            gas.push_back(b);
        } else
            return false;
    }
    if (!known) return false;
    n.load(n.s);
    for (auto &b : gas) n.addBlast(b);
    w = std::move(n);
    if (v) *v = seen;
    return true;
}
} // namespace qc
