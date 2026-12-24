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
        ui::title("Experiments");
        for (int i = 0; i < int(presets().size()); ++i)
            if (ImGui::Selectable(presets()[i].name, i == preset)) choose(i);
    }
};

// Makes the scene for the main program.
ScenePtr makeTissue(App &a) { return std::make_unique<TissueScene>(a); }
} // namespace qc
