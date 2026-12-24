// The scene "Worm": the menu for the embryo of C. elegans.
#include "game/scene.h"
#include "engine/spaces/worm.h"

namespace qc {
class WormScene : public SceneOf<WormSpace> {
public:
    using SceneOf::SceneOf;

    int zoomIn() const override { return SceneTissue; }

    int zoomOut() const override { return SceneUniverse; }

    void panel() override {
        ui::title("Experiments");
        for (int i = 0; i < int(presets().size()); ++i)
            if (ImGui::Selectable(presets()[i].name, i == preset)) choose(i);
    }
};

// Makes the scene for the main program.
ScenePtr makeWorm(App &a) { return std::make_unique<WormScene>(a); }
} // namespace qc
