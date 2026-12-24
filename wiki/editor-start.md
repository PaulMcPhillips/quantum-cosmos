title: The editor: the first world
section: The editor
order: 1
summary: What the editor is, which panels it has, and how you build a world in five steps.
see: editor-world, editor-inspector, editor-timeline, start
tags: editor, panels, start, world, begin

`CosmosEditor.exe` is the same physics as the game, but with the hands of a builder. The game gives you 15
finished scenes. The editor gives you the pieces and lets you put them together, with no C++.

## The panels

| Panel | What it holds |
|---|---|
| **World** | The tree of your spaces and their objects. See [[editor-world]] |
| **Library** | Objects and spaces to drop into the world |
| **View** | The picture, with handles on the selected object. See [[editor-view]] |
| **Inspector** | Every setting of the selected thing. See [[editor-inspector]] |
| **Time line** | The clock, and the changes over time. See [[editor-timeline]] |
| **Charts** | Measurements while the simulation runs. See [[editor-charts]] |
| **Console** | Messages, and the command palette. See [[editor-console]] |
| **Wiki** | This book |

Drag a panel by its tab to put it somewhere else. **View → Place the panels again** gives the first layout
back.

## Build a world in five steps

1. **File → New**, then press **Add a space** in the World panel and take `Gravity`.
2. Open the **Library**, group `Planets and moons`, and drag `Rocky planet` into the view.
3. Select the planet. The **Inspector** now shows its mass, its radius and its speed. Change the speed and
   watch the orbit in the view.
4. Press **Space** to start the clock, or use the **Time line**.
5. **Ctrl+S** saves the world as a JSON file. See [[editor-files]].

> The editor never changes the physics of a space. It only changes the numbers that go into it. Thus a
world that you build follows the same equations as the game.
