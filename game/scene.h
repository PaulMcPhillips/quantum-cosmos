// The game "Quantum Cosmos": the data that its scenes share, and the base class of all scenes.
//
// The engine has the simulations and the pictures (see engine/world/space.h). The game adds the rest: the
// menus, the texts, the tools of the player, the missions, and the way from one scale to the next.
#pragma once
#include "engine/ui/inspector.h"
#include "engine/ui/menu.h"
#include "engine/ui/widgets.h"
#include "engine/world/stepped.h"

namespace qc {
// The scales, from small to large.
enum SceneId {
    SceneNucleus,
    SceneAtom,
    SceneWave,
    SceneMolecules,
    SceneProteins,
    SceneLife,
    SceneCell,
    SceneTissue,
    SceneWorm,
    SceneEvolution,
    SceneForge,
    SceneFormation,
    SceneEarth,
    SceneUniverse,
    SceneBlackHole,
    SceneMerger,
    SceneBuild,
    SceneCount
};

// The services of the engine, and the data that only the game needs.
struct App : Engine {
    using Engine::Engine;
    int request = -1;                              // the scene that must open next
    std::optional<CustomBody> toUniverse, toForge; // an object that the player takes to a different scene
    int forgeElement = 0;                          // an element that the player takes to a different scene
    bool singleRocks = false;                      // the scene "Planet formation" uses its slow, exact method
    std::string saves;                             // folder for the systems and the results of the player

    // Asks the main loop to open a different scene.
    void go(int scene) { request = scene; }
};

// The part of a scene that belongs to the game.
class Scene {
public:
    explicit Scene(App &a) : app(a) {}

    virtual ~Scene() = default;
    App &app;
    virtual Space &space() = 0; // the simulation and the picture
    virtual void panel() = 0;   // the menu on the right side

    virtual void overlayNote() {} // explains the overlay buttons at this scale

    virtual void keys() {} // more keys for this scene

    virtual const char *keyHelp() const { return ""; }

    virtual int zoomIn() const { return -1; }

    virtual int zoomOut() const { return -1; } // the next scene when the mouse wheel reaches the limit

    virtual bool hasPlates() const { return false; } // the button "Plates" has a function in this scene

    // Draws all settings, measurements and actions of the space. The space says what it has (describe()),
    // and the inspector makes the controls. The editor uses the same function.
    void inspectSpace() {
        Properties p;
        space().describe(p);
        ui::inspect(p);
    }

    // Draws the list of experiments. `names` gives the name and the explanation of each one.
    template <class List>
    void experiments(const List &list, int now, const std::function<void(int)> &pick) {
        ui::heading("Experiments");
        for (int i = 0; i < int(list.size()); ++i) {
            const bool on = i == now;
            if (ImGui::Selectable(list[i].name, on)) pick(i);
            if (on) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(ui::col::soft));
                ImGui::TextWrapped("%s", list[i].info);
                ImGui::PopStyleColor();
                ImGui::Dummy({0, 4 * ui::unit()});
            }
        }
    }
};

// A scene that adds a menu to a space of the engine. Example:
//   class MoleculeScene : public SceneOf<MoleculeSpace> { void panel() override { ... } };
template <class S>
class SceneOf : public S, public Scene {
public:
    explicit SceneOf(App &a) : S(a), Scene(a) {}

    Space &space() override { return *this; }
};

using ScenePtr = std::unique_ptr<Scene>;
ScenePtr makeNucleus(App &);
ScenePtr makeAtom(App &);
ScenePtr makeWave(App &);
ScenePtr makeMolecules(App &);
ScenePtr makeProteins(App &);
ScenePtr makeLife(App &);
ScenePtr makeCell(App &);
ScenePtr makeTissue(App &);
ScenePtr makeWorm(App &);
ScenePtr makeEvolution(App &);
ScenePtr makeForge(App &);
ScenePtr makeFormation(App &);
ScenePtr makeEarth(App &); // the Earth without the rest of the universe
ScenePtr makeUniverse(App &);
ScenePtr makeBlackHole(App &);
ScenePtr makeMerger(App &);
ScenePtr makeBuild(App &);
} // namespace qc
