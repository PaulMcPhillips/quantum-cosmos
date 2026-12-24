title: Space: Gravity (editor)
section: Scenes
order: 16
summary: The simplest space of the editor: objects that attract each other, with real units and no story.
see: maths-gravity, maths-collisions, editor-start, scene-build
tags: gravity space, editor, newton, objects, orbit

**A space of the editor, not a scene of the game. Its unit is the kilometre.**

The space `Gravity` is the empty sheet of the editor. It holds objects that attract each other and nothing
else: no plates, no chemistry, no story. Use it to build a system with your own numbers.

## What it calculates

- The attraction of every object on every other object, with the law of Newton.
- A correction from Einstein, which turns the long axis of an orbit near a heavy body. See
  [[maths-relativity]].
- Collisions: objects that touch become one or break apart, by their speed and their mass. See
  [[maths-collisions]].
- Tides, which can break a body that comes too near a heavy one.

## The settings

| Setting | What it does |
|---|---|
| Strength of gravity | A factor on G. 1 is the real universe |
| Correction of Einstein | Switches the relativistic term on or off |
| Tides break objects | Allows the breaking of a body inside the Roche limit |
| Debris makes moons | Allows the pieces of a collision to build a moon |
| Smallest object on the screen | Draws small bodies at least this large, in pixels |

> Drag objects from the **Library** into this space: asteroid, comet, moon, rocky planet, ocean planet and
ice giant all come with real masses and radii. See [[editor-world]].
