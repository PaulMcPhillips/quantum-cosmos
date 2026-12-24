// The part "Plate tectonics" of the menu of the universe scene.
#pragma once
#include "engine/render/plates.h"

namespace qc {
// `rotation` is the present orientation of the planet. The result is true when the player starts or stops the
// geological clock.
bool platePanel(Tectonics &t, const std::string &planet, const mat3 &rotation);
} // namespace qc
