#include "world.h"
#include "../spaces/atom.h"
#include "../spaces/blackhole.h"
#include "../spaces/cell.h"
#include "../spaces/disc.h"
#include "../spaces/evolution.h"
#include "../spaces/forge.h"
#include "../spaces/galaxies.h"
#include "../spaces/gravity.h"
#include "../spaces/membrane.h"
#include "../spaces/molecules.h"
#include "../spaces/nucleus.h"
#include "../spaces/proteins.h"
#include "../spaces/rocks.h"
#include "../spaces/tissue.h"
#include "../spaces/universe.h"
#include "../spaces/wave.h"
#include "../spaces/worm.h"
#include <algorithm>
#include <fstream>

namespace qc {
// All kinds of space that the engine offers. The editor shows this list in its library, and a file names a
// type with its id. An id must never change, else old files do not work any more.
const std::vector<SpaceType> &spaceTypes() {
    static const std::vector<SpaceType> list = {
        {"gravity", "Gravity", "Space",
         "Stars, planets and moons that attract each other. You can add objects.",
         [](Engine &e) { return SpacePtr(new GravitySpace(e)); }},
        {"universe", "Solar system", "Space",
         "The real planets, moons, comets and stars of our neighbourhood.",
         [](Engine &e) { return SpacePtr(new UniverseSpace(e)); }},
        {"rocks", "Planet formation", "Space", "A disc of rock and ice becomes planets.",
         [](Engine &e) { return SpacePtr(new RockSpace(e)); }},
        {"disc", "Planet formation (clusters)", "Space",
         "The same, with clusters of rocks. It runs millions of years in a minute.",
         [](Engine &e) { return SpacePtr(new DiscSpace(e)); }},
        {"blackhole", "Black hole", "Space",
         "Light and matter near a black hole, with the bent light of Einstein.",
         [](Engine &e) { return SpacePtr(new BlackHoleSpace(e)); }},
        {"galaxies", "Galaxies", "Space", "Two galaxies meet and build one.",
         [](Engine &e) { return SpacePtr(new GalaxySpace(e)); }},
        {"forge", "Star forge", "Matter", "The fusion in a star makes the chemical elements.",
         [](Engine &e) { return SpacePtr(new ForgeSpace(e)); }},
        {"nucleus", "Nucleus", "Matter", "Protons and neutrons, and the force that holds them.",
         [](Engine &e) { return SpacePtr(new NucleusSpace(e)); }},
        {"atom", "Atom", "Matter", "The electrons of one atom in their shells.",
         [](Engine &e) { return SpacePtr(new AtomSpace(e)); }},
        {"wave", "Quantum wave", "Matter", "One particle as a wave: tunnel, barrier and double slit.",
         [](Engine &e) { return SpacePtr(new WaveSpace(e)); }},
        {"molecules", "Molecules", "Life", "Atoms that bond and build molecules.",
         [](Engine &e) { return SpacePtr(new MoleculeSpace(e)); }},
        {"membrane", "Membrane", "Life", "Fat molecules that build the skin of a cell.",
         [](Engine &e) { return SpacePtr(new MembraneSpace(e)); }},
        {"proteins", "Proteins", "Life", "Chains that fold, and machines that build themselves.",
         [](Engine &e) { return SpacePtr(new ProteinSpace(e)); }},
        {"cell", "Living cell", "Life", "A complete cell with all its molecules.",
         [](Engine &e) { return SpacePtr(new CellSpace(e)); }},
        {"tissue", "Tissue", "Life", "Cells that build a sheet, a tube or an embryo.",
         [](Engine &e) { return SpacePtr(new TissueSpace(e)); }},
        {"worm", "Worm embryo", "Life", "The measured path of every cell of a worm embryo.",
         [](Engine &e) { return SpacePtr(new WormSpace(e)); }},
        {"evolution", "Evolution", "Life", "The tree of life on one long page, from the first cell to today.",
         [](Engine &e) { return SpacePtr(new EvolutionSpace(e)); }},
    };
    return list;
}

const SpaceType *findSpaceType(const std::string &id) {
    for (auto &t : spaceTypes())
        if (t.id == id) return &t;
    return nullptr;
}

// ---------------------------------------------------------------- the tree
Space *World::find(uint32_t id) {
    for (auto &s : spaces)
        if (s->plan.id == id) return s.get();
    return nullptr;
}

const Space *World::find(uint32_t id) const { return const_cast<World *>(this)->find(id); }

std::vector<Space *> World::children(uint32_t id) {
    std::vector<Space *> out;
    for (auto &s : spaces)
        if (s->plan.parent == id) out.push_back(s.get());
    return out;
}

uint32_t World::add(const std::string &type, uint32_t parent, const std::string &name) {
    const SpaceType *t = findSpaceType(type);
    if (!t) return 0;
    SpacePtr s = t->make(engine);
    s->plan.id = nextId++;
    s->plan.parent = parent;
    s->plan.type = type;
    s->plan.name = name.empty() ? t->name : name;
    const uint32_t id = s->plan.id;
    spaces.push_back(std::move(s));
    dirty = true;
    return id;
}

void World::remove(uint32_t id) {
    for (auto *c : children(id)) remove(c->plan.id); // the spaces inside it go too
    std::erase_if(spaces, [&](const SpacePtr &s) { return s->plan.id == id; });
    if (active == id) active = spaces.empty() ? 0 : spaces.front()->plan.id;
    dirty = true;
}

void World::clear() {
    spaces.clear();
    active = 0;
    nextId = 1;
    file.clear();
    past.clear();
    future.clear();
    dirty = false;
}

void World::start(const std::string &type) {
    clear();
    active = add(type);
    if (Space *s = now()) {
        s->start();
        s->ready = true;
    }
    dirty = false;
}

// ---------------------------------------------------------------- objects
uint32_t World::addObject(Space &s, const ObjectType &t, const std::string &name) {
    Object o;
    uint32_t id = 1;
    for (auto &q : s.plan.objects) id = std::max(id, q.id + 1);
    o.id = id;
    o.type = t.id;
    o.name = name.empty() ? t.name + " " + std::to_string(s.plan.objects.size() + 1) : name;
    o.values = t.usual;
    s.plan.objects.push_back(std::move(o));
    dirty = true;
    return id;
}

void World::removeObject(Space &s, uint32_t object) {
    std::erase_if(s.plan.objects, [&](const Object &o) { return o.id == object; });
    std::erase_if(s.plan.changes, [&](const Change &c) { return c.object == object; });
    dirty = true;
}

// ---------------------------------------------------------------- files
static Json writeValue(const Value &v) {
    if (std::holds_alternative<double>(v)) return Json(std::get<double>(v));
    if (std::holds_alternative<bool>(v)) return Json(std::get<bool>(v));
    if (std::holds_alternative<std::string>(v)) return Json(std::get<std::string>(v));
    const dvec3 p = std::get<dvec3>(v);
    Json j = Json::list();
    j.add(Json(p.x));
    j.add(Json(p.y));
    j.add(Json(p.z));
    return j;
}

static Value readValue(const Json &j) {
    if (j.is(Json::Bool)) return j.asBool();
    if (j.is(Json::Number)) return j.asNumber();
    if (j.is(Json::Text)) return j.asText();
    if (j.is(Json::List) && j.items.size() == 3)
        return dvec3(j.items[0].asNumber(), j.items[1].asNumber(), j.items[2].asNumber());
    return 0.;
}

static Json writeValues(const Values &v) {
    Json j = Json::table();
    for (auto &[name, value] : v) j[name] = writeValue(value);
    return j;
}

static Values readValues(const Json &j) {
    Values v;
    for (auto &[name, value] : j.fields) v[name] = readValue(value);
    return v;
}

Json World::write() const {
    Json j = Json::table();
    j["format"] = "quantum-cosmos-world";
    j["version"] = 1;
    Json list = Json::list();
    for (auto &s : spaces) {
        const Plan &p = s->plan;
        Json q = Json::table();
        q["id"] = double(p.id);
        q["type"] = p.type;
        q["name"] = p.name;
        if (p.parent) q["parent"] = double(p.parent);
        if (p.host) q["host"] = double(p.host);
        if (p.place != dvec3(0)) q["place"] = writeValue(p.place);
        if (p.rate > 0) q["rate"] = p.rate;
        if (!p.note.empty()) q["note"] = p.note;
        // The settings: everything that the space says about itself and that the user can change.
        Properties props;
        s->describe(props);
        Json values = Json::table();
        for (auto &item : props.items)
            if (item.setting()) values[item.id] = writeValue(item.get());
        for (auto &[name, value] : p.values)
            if (!values.has(name)) values[name] = writeValue(value);
        if (!values.fields.empty()) q["values"] = values;
        if (!p.objects.empty()) {
            Json objects = Json::list();
            for (auto &o : p.objects) {
                Json e = Json::table();
                e["id"] = double(o.id);
                e["type"] = o.type;
                e["name"] = o.name;
                if (!o.shown) e["shown"] = false;
                e["values"] = writeValues(o.values);
                objects.add(std::move(e));
            }
            q["objects"] = std::move(objects);
        }
        if (!p.changes.empty()) {
            Json changes = Json::list();
            for (auto &c : p.changes) {
                Json e = Json::table();
                e["time"] = c.time;
                if (c.object) e["object"] = double(c.object);
                e["item"] = c.item;
                e["value"] = writeValue(c.value);
                changes.add(std::move(e));
            }
            q["changes"] = std::move(changes);
        }
        list.add(std::move(q));
    }
    j["spaces"] = std::move(list);
    j["active"] = double(active);
    return j;
}

bool World::read(const Json &j, std::string &error) {
    if (j["format"].asText() != "quantum-cosmos-world") {
        error = "This file is not a world of Quantum Cosmos.";
        return false;
    }
    clear();
    for (auto &q : j["spaces"].items) {
        const std::string type = q["type"].asText();
        if (!findSpaceType(type)) {
            error = "Unknown kind of space: " + type;
            continue;
        }
        SpacePtr s = findSpaceType(type)->make(engine);
        Plan &p = s->plan;
        p.id = uint32_t(q["id"].asNumber());
        p.type = type;
        p.name = q["name"].asText(type);
        p.parent = uint32_t(q["parent"].asNumber());
        p.host = uint32_t(q["host"].asNumber());
        // asPoint() also takes a value of a wrong kind. Such a file must not stop the editor.
        if (q.has("place")) p.place = asPoint(readValue(q["place"]));
        p.rate = q["rate"].asNumber();
        p.note = q["note"].asText();
        p.values = readValues(q["values"]);
        for (auto &e : q["objects"].items) {
            Object o;
            o.id = uint32_t(e["id"].asNumber());
            o.type = e["type"].asText();
            o.name = e["name"].asText();
            o.shown = e["shown"].asBool(true);
            o.values = readValues(e["values"]);
            p.objects.push_back(std::move(o));
        }
        for (auto &e : q["changes"].items) {
            Change c;
            c.time = e["time"].asNumber();
            c.object = uint32_t(e["object"].asNumber());
            c.item = e["item"].asText();
            c.value = readValue(e["value"]);
            p.changes.push_back(std::move(c));
        }
        std::sort(p.changes.begin(), p.changes.end(),
                  [](const Change &a, const Change &b) { return a.time < b.time; });
        nextId = std::max(nextId, p.id + 1);
        spaces.push_back(std::move(s));
    }
    active = uint32_t(j["active"].asNumber());
    if (!find(active) && !spaces.empty()) active = spaces.front()->plan.id;
    // Each space starts, and then it takes the settings of the file.
    for (auto &s : spaces) {
        s->start();
        s->ready = true;
        Properties props;
        s->describe(props);
        for (auto &item : props.items)
            if (item.setting() && s->plan.values.count(item.id)) item.set(s->plan.values[item.id]);
        s->settingsAt(s->now());
    }
    dirty = false;
    return true;
}

bool World::save(const std::string &path) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f << write().write(2) << "\n";
    if (!f) return false;
    file = path;
    dirty = false;
    return true;
}

bool World::open(const std::string &path, std::string &error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = "The file does not open.";
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    Json j = Json::read(text, &error);
    if (!error.empty()) return false;
    if (!read(j, error)) return false;
    file = path;
    dirty = false;
    return true;
}

// ---------------------------------------------------------------- undo
World::Step World::state(const std::string &what) const { return {what, write().write(0), active}; }

void World::restore(const Step &s) {
    std::string error;
    Json j = Json::read(s.text, &error);
    const std::string keep = file;
    // read() starts a new world and empties the history. Undo and redo must keep it.
    auto keepPast = std::move(past);
    auto keepFuture = std::move(future);
    read(j, error);
    past = std::move(keepPast);
    future = std::move(keepFuture);
    file = keep;
    active = s.active;
    dirty = true;
}

void World::mark(const std::string &what) {
    past.push_back(state(what));
    if (past.size() > 60) past.erase(past.begin());
    future.clear();
    dirty = true;
}

bool World::undo() {
    if (past.empty()) return false;
    Step s = past.back();
    past.pop_back();
    future.push_back(state(s.what));
    restore(s);
    return true;
}

bool World::redo() {
    if (future.empty()) return false;
    Step s = future.back();
    future.pop_back();
    past.push_back(state(s.what));
    restore(s);
    return true;
}
} // namespace qc
