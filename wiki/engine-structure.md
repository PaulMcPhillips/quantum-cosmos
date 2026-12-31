title: The three libraries
section: Inside the engine
order: 1
summary: Physics without graphics, an engine with graphics, and two programs on top of it.
see: engine-spaces, engine-tests, editor-extend
tags: structure, libraries, cmake, layers, architecture

The code is in three layers. Each layer may use the layer under it and never the layer above it.

| Layer | Folders | What it may use |
|---|---|---|
| `qc_physics` | `engine/core`, `engine/physics` | Only the standard library and GLM |
| `qc_engine` | `engine/render`, `engine/world`, `engine/spaces`, `engine/platform`, `engine/ui` | `qc_physics`, OpenGL, GLFW, Dear ImGui |
| Programs | `game/`, `editor/`, `tests/` | Both libraries |

## Why the physics has no graphics

`qc_physics` knows nothing about a window, a shader or a mouse. This has three results:

1. The tests run the physics with **no graphics card** and no window. 48 groups of tests need about a minute.
   See [[engine-tests]].
2. The same physics runs in the game and in the editor, with no copy.
3. A bug in the picture can never be a bug in the physics, and the other way round.

## The programs

| Program | What it is |
|---|---|
| `QuantumCosmos` | The game: one scene, full screen, the menus of the player |
| `CosmosEditor` | The editor: panels, handles, files |
| `qc_tests` | The tests of the physics, without a window |

## Building

```
cmake -B build -G Ninja
cmake --build build
ctest --test-dir build
```

`build.ps1` does the same on Windows and sets up the compiler. `-Portable` builds a package for other
people, with no path to the source folder inside it.

> The wiki itself follows the same rule: the reader of the files (`engine/core/wikitext.cpp`) has no
graphics, thus a test can check every article. The drawing is in `engine/ui/wiki.cpp`.
