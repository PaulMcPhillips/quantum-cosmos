// The missions of the scene "Sandbox". A mission is a task with a rule that tells when it is complete. This
// file has no graphics code. Thus the tests can play all missions without a window.
#pragma once
#include "engine/physics/timeline.h"

namespace qc {
struct Mission {
    const char *name, *task, *hint, *setup;
    int par; // number of launches for three stars
    // Returns true when the mission is complete. `text` tells how far the player is.
    bool (*check)(const Sandbox &w, std::string &text);
};

const std::vector<Mission> &missions();
int starsFor(const Mission &m, int launches); // 1 to 3
// Adds the start systems that only the missions use to the list of the engine. Call it once, at the program
// start.
void addMissionSystems();
} // namespace qc
