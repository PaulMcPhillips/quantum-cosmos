// Draws the controls for any object that has a describe() function (see world/properties.h).
//
// The space says which settings it has. This file makes the menu from that list. Thus a new space gets a
// complete menu in the game and in the editor without any menu code.
#pragma once
#include "../world/properties.h"
#include <string>

namespace qc::ui {
struct InspectResult {
    std::string changed; // id of the setting that the user changed, or ""
    std::string ran;     // id of the action that the user started, or ""
    Value value;         // the new value

    explicit operator bool() const { return !changed.empty() || !ran.empty(); }
};

// Draws all items, in their groups. `only` draws only the items of one group ("" = all of them).
InspectResult inspect(Properties &p, const char *only = "");

// Draws one item.
bool inspectItem(Properties::Item &item, Value *newValue = nullptr);

// The names of the groups, in their order.
std::vector<std::string> groupsOf(const Properties &p);
} // namespace qc::ui
