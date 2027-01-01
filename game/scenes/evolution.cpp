// The scene "Evolution": the menu for the page with the tree of life.
#include "engine/spaces/evolution.h"
#include "game/scene.h"

namespace qc {
class EvolutionScene : public SceneOf<EvolutionSpace> {
public:
    using SceneOf::SceneOf;

    void panel() override {
        experiments(presets(), preset, [this](int i) { choose(i); });
        inspectSpace();
    }

    void keys() override {
        // The keys that each reader of a long page knows
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) page(.15);
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) page(-.15);
        if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) page(.8);
        if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) page(-.8);
        if (ImGui::IsKeyPressed(ImGuiKey_Home)) page(-1e3);
        if (ImGui::IsKeyPressed(ImGuiKey_End)) page(1e3);
    }

    const char *keyHelp() const override {
        return "Wheel or arrow keys: go along the page\nPage Up, Page Down, Home, End: larger steps\nCtrl + "
               "wheel: size of the "
               "page\nDrag: move the page\nClick on a life-form: show its line\nEsc: show all lines again\n";
    }
};

// Makes the scene for the main program.
ScenePtr makeEvolution(App &a) { return std::make_unique<EvolutionScene>(a); }
} // namespace qc
