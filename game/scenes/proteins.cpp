// The scene "Proteins": the menu for the folding of chains and for machines that build themselves.
#include "game/scene.h"
#include "engine/spaces/proteins.h"

namespace qc {
class ProteinScene : public SceneOf<ProteinSpace> {
public:
    using SceneOf::SceneOf;

    int zoomIn() const override { return SceneMolecules; }

    int zoomOut() const override { return SceneLife; }

    void panel() override {
        experiments(presets(), preset, [this](int i) { choose(i); });
        inspectSpace();
    }
};

// Makes the scene for the main program.
ScenePtr makeProteins(App &a) { return std::make_unique<ProteinScene>(a); }
} // namespace qc
