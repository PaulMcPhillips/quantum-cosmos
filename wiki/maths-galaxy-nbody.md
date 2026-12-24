title: Galaxies: many bodies at once
section: Maths
order: 24
summary: 40 960 particles, a tree for the far ones, and a field for the Milky Way itself.
see: scene-galaxies, maths-gravity, scene-universe
tags: galaxy, nbody, tree code, dark matter, milky way, rotation curve

40 960 particles have 839 million pairs. At 60 pictures in a second that is 50 thousand million forces in
each second, which no computer does. Two ideas make it possible.

## A tree

Far particles do not need to be counted one by one. A group of particles that is far away pulls like one
body at its centre of mass. The program sorts the particles into a tree of boxes and uses a box as one body
when it is small enough on the sky. The cost falls from n² to n log n.

The error is controlled by one angle. A smaller angle is more exact and slower.

## Softening

Two particles that pass very near would get an enormous force. Each particle stands for millions of real
stars, thus a close pass is not real anyway. A softening length takes the singularity away. See
[[maths-gravity]].

## The Milky Way

The Milky Way in [[scene-universe]] is a different calculation. The stars there move in a **fixed field**
that is fitted to the measurements:

```
bulge + Miyamoto-Nagai disc + dark-matter halo
sun at R = 8.178 kpc, v0 = 229 km/s, bar pattern speed 28 km/s/kpc
```

Each star then moves on its own orbit in that field. This is far cheaper than 100 thousand million bodies,
and it gives the right rotation curve, the right spiral and the right bar.

## Dark matter

Without a halo of dark matter, a galaxy turns too slowly at its edge, and a merger does not make the long
tails that we see. The halo is in the model because the measurements need it.
