title: The scales and the zoom chain
section: Start
order: 2
summary: Nine scenes stand in one chain, from the quark to the galaxy. The wheel goes from one to the next.
see: start, game-controls, engine-spaces
tags: zoom, size, scale, chain, metre

The program covers 37 powers of ten. One simulation of all particles in a planet is not possible: the Earth
has about 10⁵⁰ atoms. Thus each scale has its own scene, with the equations that matter at that size.

## The chain

Nine scenes stand in one line. Turn the wheel at the limit of the zoom, and the next scene opens at the same
place in the story.

| Scene | Size | Its unit |
|---|---|---|
| [[scene-nucleus]] | 10⁻¹⁵ m | femtometre |
| [[scene-atom]] | 10⁻¹⁰ m | ångström |
| [[scene-molecules]] | 10⁻⁹ m | nanometre |
| [[scene-proteins]] | 10⁻⁹ m | nanometre |
| [[scene-life]] | 10⁻⁸ m | nanometre |
| [[scene-cell]] | 10⁻⁷ m | nanometre |
| [[scene-tissue]] | 10⁻⁴ m | micrometre |
| [[scene-worm]] | 10⁻⁴ m | micrometre |
| [[scene-evolution]] | a page through 4000 million years | one page |
| [[scene-universe]] | 10⁶ to 10²¹ m | kilometre |

Five scenes stand beside the chain, because they are not a step of it: [[scene-forge]] builds one object
from elements, [[scene-formation]] makes a planetary system, [[scene-earth]] shows the Earth alone, [[scene-blackhole]] bends light, and
[[scene-galaxies]] moves 40 960 particles. [[scene-build]] is the mini-game.

## Why the units change

A float number has about seven exact digits. One unit for all scales would lose the small things: in
kilometres, the width of an atom is 10⁻¹³, and the number cannot hold both. Thus every space names its own
unit with `metre()`, and the camera works in that unit. See [[engine-spaces]].

> A space also has its own clock. The cell counts minutes, the solar system counts days, and the star forge
counts millions of years. The time line shows the unit of the open scene. See [[game-time]].

## How a scene gives its result to the next

The scenes are not only pictures beside each other. Some of them hand an object over:

- [[scene-formation]] sends a finished planet to [[scene-forge]].
- [[scene-forge]] sends the planet into the solar system of [[scene-universe]].
- [[scene-universe]] sends a star to [[scene-forge]], to see its inside.
- [[scene-molecules]] gives its molecules to [[scene-life]] and [[scene-cell]].

In this way the chain is not only a change of the zoom, but also a change of the thing that you watch.
