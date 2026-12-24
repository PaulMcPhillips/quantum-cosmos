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
        ui::title("Experiments");
        for (int i = 0; i < int(presets().size()); ++i)
            if (ImGui::Selectable(presets()[i].name, i == preset)) choose(i);
    }
};

// Makes the scene for the main program.
ScenePtr makeProteins(App &a) { return std::make_unique<ProteinScene>(a); }
} // namespace qc
