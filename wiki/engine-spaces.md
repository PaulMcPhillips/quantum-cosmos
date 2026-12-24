title: What a space is
section: Inside the engine
order: 2
summary: One class with a clock, a unit, a camera and a draw function. Everything else in the program builds on it.
see: editor-extend, engine-properties, scales, engine-structure
tags: space, class, api, clock, unit, scene, interface

A **space** is one simulation. The class `Space` in `engine/world/space.h` is the border between the engine
and the physics: everything that the engine needs from a simulation stands in it, and nothing more.

## What a space must say

| Function | What it gives |
|---|---|
| `name()`, `info()`, `scale()` | Words for the menus |
| `metre()` | How long its unit is in metres |
| `second()` | How long one unit of its clock is in seconds |
| `update(dt)` | One step, with the real time since the last picture |
| `now()`, `tMin()`, `tMax()`, `seek(t)` | The clock and the time line |
| `draw(renderer)` | The picture |
| `describe(properties)` | Its settings and measurements |

## Two kinds of clock

Some spaces can **jump**: ask for a time, and they calculate the answer. A Kepler orbit is one. Others must
**step**: the state at minute 500 only exists after 500 minutes of steps. The time line knows the
difference and shows `calculating...` for the second kind.

A space with steps also says how long its time line is with `tMax()`. The spaces of this program grow their
limit when the clock comes near it, thus no simulation has a wall at the end. See [[game-time]].

## Place in the world

A space carries a `Plan`: its type, its name, its settings, its objects, its changes over time, and where
it sits inside a larger space. The editor writes the plan into the world file, and the plan alone is enough
to build the space again. See [[editor-files]].

## The unit

The camera works in the unit of the space. A cell space uses nanometres and a solar system uses kilometres,
thus both keep their exactness. The renderer gets places **relative to the camera**, because a float has
only 7 digits. See [[engine-rendering]].
