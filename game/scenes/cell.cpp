// The scene "Cell": the menu for the living cell.
#include "game/scene.h"
#include "engine/spaces/cell.h"

namespace qc {
class CellScene : public SceneOf<CellSpace> {
public:
    using SceneOf::SceneOf;

    int zoomIn() const override { return SceneLife; }

    int zoomOut() const override { return SceneTissue; }

    void panel() override {
        experiments(presets(), preset, [this](int i) { choose(i); });
        inspectSpace();
    }
};

// Makes the scene for the main program.
ScenePtr makeCell(App &a) { return std::make_unique<CellScene>(a); }
} // namespace qc
