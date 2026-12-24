title: Scene: Galaxies
section: Scenes
order: 14
summary: Two galaxies of 40 960 particles meet, throw out tails and build one galaxy.
see: maths-galaxy-nbody, scene-universe, maths-gravity
tags: galaxies, merger, nbody, tails, dark matter, collision

**Size: 10²² m (tens of kiloparsecs). The largest scene of the program.**

Two galaxies come near each other and fall together. Each galaxy is a disc of stars with a bulge in the
middle and a halo of dark matter around it. The scene moves 40 960 particles under their own gravity.

## What you can change

- **Distance** and **speed** at the start, which decide whether the galaxies pass or merge.
- **Angle** of the two discs.
- **Stars for each particle** and **soft light**: how the picture is drawn, not the physics. A particle
  stands for millions of stars, thus the program draws several small stars for each particle to break the
  grain of the simulation.

## What to look for

- **Tidal tails**: long thin arms of stars thrown out by the first pass. The near side of a disc feels a
  stronger pull than the far side, and the difference pulls the disc apart.
- The galaxies almost never pass once. They lose energy to the stars and fall back together.
- The end is a ball, not a disc. A merger of two spirals makes an elliptical galaxy.
- Stars almost never hit each other. The space between them is far larger than they are.

> The calculation uses a tree code: far groups of particles act as one. Without it, 40 960 particles would
need 1.6 thousand million pairs in every step. See [[maths-galaxy-nbody]].
