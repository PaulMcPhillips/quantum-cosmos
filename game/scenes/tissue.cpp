// The scene "Tissue": the menu for the embryo and for other groups of cells.
#include "game/scene.h"
#include "engine/spaces/tissue.h"

namespace qc {
class TissueScene : public SceneOf<TissueSpace> {
public:
    using SceneOf::SceneOf;

    int zoomIn() const override { return SceneCell; }

    int zoomOut() const override { return SceneWorm; }

    void panel() override {
        experiments(presets(), preset, [this](int i) { choose(i); });
        inspectSpace();
    }
};

// Makes the scene for the main program.
ScenePtr makeTissue(App &a) { return std::make_unique<TissueScene>(a); }
} // namespace qc
