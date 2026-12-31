#include "gravity.h"
#include <algorithm>

namespace qc {
GravitySpace::GravitySpace(Engine &e) : Space(e), view(e) {
    cam.maxDist = 1e14;
    cam.minDist = 1;
    cam.pitch = .6;
    cam.yaw = -1.1;
    cam.setDist(4e8);
    rate = 3600 * 24 * 4;
    view.load();
    line.onStep = [this](const Sandbox &w) { view.record(w); };
    line.onChange = [this](double t) { view.forget(t); };
}

// The types of objects of the editor. They are the same types that the sandbox of the game offers.
std::vector<ObjectType> GravitySpace::objectTypes() const {
    std::vector<ObjectType> out;
    const auto &types = launchTypes();
    for (size_t i = 0; i < types.size(); ++i) {
        const auto &t = types[i];
        ObjectType o;
        o.id = "body" + std::to_string(i);
        o.name = t.name;
        o.info = t.info;
        o.group = t.kind == Kind::Planet      ? "Planets and moons"
                  : t.kind == Kind::BlackHole ? "Dead stars"
                                              : "Stars";
        o.usual["type"] = std::string(t.name);
        o.usual["mass"] = t.usual;
        // A new object starts at one astronomical unit and goes around the centre.
        o.usual["place"] = dvec3(1.496e8, 0, 0);
        o.usual["speed"] = dvec3(0, 29.8, 0);
        out.push_back(std::move(o));
    }
    return out;
}

// The number of the type with this name, or 0.
static int typeNumber(const std::string &name) {
    const auto &types = launchTypes();
    for (size_t i = 0; i < types.size(); ++i)
        if (name == types[i].name) return int(i);
    return 0;
}

void GravitySpace::start() {
    Sandbox w;
    w.opt.gravity = asNumber(plan.values.count("gravity") ? plan.values["gravity"] : Value(1.));
    w.opt.relativity = plan.values.count("relativity") ? asSwitch(plan.values["relativity"]) : true;
    w.opt.tides = plan.values.count("tides") ? asSwitch(plan.values["tides"]) : true;
    w.opt.discs = plan.values.count("discs") ? asSwitch(plan.values["discs"]) : true;
    // Each object of the plan becomes one object of the simulation. The numbers agree, thus the editor can
    // find the object of a thing and the thing of an object.
    for (auto &o : plan.objects) {
        const int type = typeNumber(o.text("type", "Planet"));
        Thing t =
            makeLaunch(type, o.number("mass", launchTypes()[type].usual), o.name.empty() ? "Object" : o.name);
        t.r = o.point("place", dvec3(0));
        t.v = o.point("speed", dvec3(0));
        o.id = w.add(t);
    }
    line.begin(std::move(w));
    view.clear();
    view.prepare(line.sim, 0, 0, 0, true);
    told = 0;
    goal = -1;
    carry = 0;
    ready = true;
}

const Thing *GravitySpace::thing(uint32_t id) const { return line.sim.find(id); }

void GravitySpace::seek(double t) {
    goal = std::max(0., t);
    if (goal < line.now) {
        line.seek(goal, .045);
        told = line.now;
        if (std::abs(line.now - goal) < 1e-9) goal = -1;
    }
}

void GravitySpace::update(double dt) {
    if (!ready) start();
    bool jump = false;
    if (goal >= 0) { // the time slider: calculate until the wanted time
        if (line.seek(goal, .045)) goal = -1;
        jump = true;
        told = line.now;
    } else if (playing) {
        const double most = slowMotion ? line.sim.watchRate(line.now) : 1e300;
        const double add = std::min(rate, most) * dt + carry, next = line.now + add;
        carry = add - (next - line.now);
        line.run(next, .013);
        changesUntil(line.now);
    }
    if (line.now > horizon * .97) horizon *= 1.5;
    view.prepare(line.sim, line.now, dt, playing && goal < 0 ? rate : 0, jump);
    told = std::max(told, line.now);
}

std::string GravitySpace::timeText(double t) const { return qc::timeText(t); }

std::string GravitySpace::rateText() const { return qc::timeText(rate) + " per second"; }

void GravitySpace::draw(const View &v) {
    auto &r = engine.r;
    view.measure(v);
    view.draw(v, line.sim, line.now);
    if (selected) { // a ring around the selected object
        if (const SystemView::Shown *b = view.find(selected)) {
            const double size = std::max(b->radius, cam.dist * .012);
            for (int i = 0; i < 48; ++i) {
                const double a = i * 2 * k::pi / 48, c = (i + 1) * 2 * k::pi / 48;
                const dvec3 x = glm::normalize(glm::cross(dvec3(v.up), dvec3(v.fwd))), y = dvec3(v.up);
                r.line(v.rel(b->r + (x * std::cos(a) + y * std::sin(a)) * size * 1.6),
                       v.rel(b->r + (x * std::cos(c) + y * std::sin(c)) * size * 1.6), {1, .85f, .35f, .85f},
                       {1, .85f, .35f, .85f}, 1.6f);
            }
        }
    }
    r.flush();
}

void GravitySpace::click(const View &v, vec2 m) { selected = pick(v, m); }

uint32_t GravitySpace::pick(const View &v, vec2 m) const {
    const int i = view.pick(v, m, 26 * engine.r.renderScale); // 26 pixels of the window
    return i >= 0 && i < int(view.bodies.size()) ? view.bodies[i].t->id : 0;
}

bool GravitySpace::spot(uint32_t object, Spot &s) const {
    const SystemView::Shown *b = view.find(object);
    if (!b) return false;
    s.place = b->r;
    s.speed = b->v;
    s.radius = b->radius;
    s.moves = true;
    return true;
}

bool GravitySpace::changed(uint32_t, const std::string &) { return false; } // a change needs a new start

void GravitySpace::describe(Properties &p) {
    p.group("Physics");
    p.number(
        "gravity", "Strength of gravity", [this] { return line.sim.opt.gravity; },
        [this](double v) {
            line.sim.opt.gravity = v;
            plan.values["gravity"] = v;
        },
        {.least = .1,
         .most = 4,
         .help = "1 = the real constant of Newton",
         .wiki = "maths-gravity",
         .format = "%.2f",
         .start = true});
    p.toggle("relativity", "Correction of Einstein", line.sim.opt.relativity,
             {.help = "Turns the orbits near heavy objects, and sends gravitational waves",
              .wiki = "maths-relativity"});
    p.toggle("tides", "Tides break objects", line.sim.opt.tides, {.wiki = "maths-collisions"});
    p.toggle("discs", "Debris makes moons", line.sim.opt.discs, {.wiki = "maths-collisions"});
    p.group("Picture");
    p.toggle("trails", "Paths", view.trails);
    p.toggle("orbits", "Orbits", view.orbits);
    p.number("smallest", "Smallest object on the screen", view.smallest,
             {.unit = "px", .least = 0, .most = 12, .format = "%.1f"});
    p.number("fill", "Light on the night side", view.fill, {.least = 0, .most = 1, .format = "%.2f"});
    p.toggle("slow", "Slow motion at an event", slowMotion,
             {.help = "The clock becomes slower when two objects come near to each other"});
    p.group("Measurements");
    p.measure("objects", "Objects", [this] { return double(line.sim.s.things.size()); }, {.format = "%.0f"});
    p.measure("pieces", "Pieces of debris", [this] { return double(line.sim.s.pieces.size()); },
              {.format = "%.0f"});
    p.measure("mass", "Mass of all objects",
              [this] {
                  double m = 0;
                  for (auto &t : line.sim.s.things) m += t.mass;
                  return m;
              },
              {.unit = "kg"});
    p.measure("heat", "Heat from the collisions", [this] { return line.sim.s.heat * 1e6; }, {.unit = "J"});
    p.fact("events", "Last event", [this] {
        for (size_t i = line.sim.s.events.size(); i-- > 0;)
            if (line.sim.s.events[i].time <= line.now) return line.sim.s.events[i].text;
        return std::string("-");
    });
}

void GravitySpace::describe(Object &o, Properties &p) {
    const int type = typeNumber(o.text("type", "Planet"));
    const auto &t = launchTypes()[type];
    p.group("Object");
    p.text("name", "Name", o.name, {.start = true});
    p.number("mass", "Mass", o.number("mass", t.usual),
             {.unit = t.unitName,
              .least = t.least,
              .most = t.most,
              .log = t.most / std::max(1e-9, t.least) > 100,
              .help = t.info,
              .format = "%.4g",
              .start = true});
    p.point("place", "Place", o.point("place", dvec3(0)), {.unit = "km", .start = true});
    p.point("speed", "Speed", o.point("speed", dvec3(0)), {.unit = "km/s", .start = true});
    p.group("Now");
    const uint32_t id = o.id;
    p.fact("kind", "Kind", [this, id] {
        const Thing *q = thing(id);
        if (!q) return std::string("gone");
        const char *n[] = {"planet", "brown dwarf", "star", "white dwarf", "neutron star", "black hole"};
        return std::string(n[int(q->kind)]);
    });
    p.measure("radius", "Radius",
              [this, id] {
                  const Thing *q = thing(id);
                  return q ? q->radius : 0.;
              },
              {.unit = "km"});
    p.measure("distance", "Distance from the centre",
              [this, id] {
                  const Thing *q = thing(id);
                  return q ? glm::length(q->r) : 0.;
              },
              {.unit = "km"});
    p.measure("speednow", "Speed",
              [this, id] {
                  const Thing *q = thing(id);
                  return q ? glm::length(q->v) : 0.;
              },
              {.unit = "km/s"});
    p.measure("hits", "Impacts",
              [this, id] {
                  const Thing *q = thing(id);
                  return q ? double(q->hits) : 0.;
              },
              {.format = "%.0f"});
}
} // namespace qc
