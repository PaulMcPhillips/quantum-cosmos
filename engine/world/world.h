// A world: a tree of spaces, their objects and all changes on the time line. This is the document that the
// editor writes and that the game can play.
//
// A world knows no menus. It holds the plan (see space.h), it makes the simulations from it, it writes and
// reads files, and it keeps the steps for "undo".
#pragma once
#include "../core/json.h"
#include "space.h"
#include <functional>

namespace qc {
// One kind of space that a program can make. The list is in spaceTypes().
struct SpaceType {
    std::string id, name, group, info;
    std::function<SpacePtr(Engine &)> make;
};

const std::vector<SpaceType> &spaceTypes();
const SpaceType *findSpaceType(const std::string &id);

class World {
public:
    explicit World(Engine &e) : engine(e) {}

    Engine &engine;
    std::vector<SpacePtr> spaces;
    uint32_t active = 0; // Plan::id of the space that the user sees
    std::string file;    // the path of the open file, or ""
    bool dirty = false;  // there are changes that no file has

    // ---- The tree
    Space *find(uint32_t id);
    const Space *find(uint32_t id) const;

    Space *now() { return find(active); } // the space that the user sees

    uint32_t add(const std::string &type, uint32_t parent = 0, const std::string &name = "");
    void remove(uint32_t id);
    std::vector<Space *> children(uint32_t id);
    void clear();

    // ---- Objects
    uint32_t addObject(Space &s, const ObjectType &t, const std::string &name = "");
    void removeObject(Space &s, uint32_t object);

    // ---- Files
    Json write() const;
    bool read(const Json &j, std::string &error);
    bool save(const std::string &path);
    bool open(const std::string &path, std::string &error);

    // ---- Undo. The world saves its complete text before each change.
    void mark(const std::string &what); // call it before a change
    bool undo();
    bool redo();

    bool canUndo() const { return !past.empty(); }

    bool canRedo() const { return !future.empty(); }

    std::string lastStep() const { return past.empty() ? "" : past.back().what; }

    // A new, empty world with one space of this type.
    void start(const std::string &type);

private:
    struct Step {
        std::string what, text;
        uint32_t active;
    };

    Step state(const std::string &what) const;
    void restore(const Step &s);
    std::vector<Step> past, future;
    uint32_t nextId = 1;
};
} // namespace qc
