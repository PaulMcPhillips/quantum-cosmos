title: Gravity
section: Maths
order: 3
summary: Newton for every pair, a correction from Einstein for heavy bodies, and softening when two bodies touch.
see: maths-integrators, maths-relativity, maths-collisions, scene-universe
tags: gravity, newton, force, nbody, softening, orbit, escape

Gravity works in every large scene. The law is the law of Newton, with two additions that matter.

## The law

```
a_i = sum over j of  G m_j (x_j - x_i) / |x_j - x_i|^3
```

Each body feels every other body. For n bodies this is n(n-1)/2 pairs in every step. With 1000 bodies that
is 500 000 pairs; with 40 960 it is 839 million, which is why the galaxies need another method. See
[[maths-galaxy-nbody]].

## The useful numbers

| What | Equation |
|---|---|
| Speed for a circle | v = √(GM/r) |
| Speed to escape | v = √(2GM/r) |
| Time of one orbit | T = 2π √(a³/GM) |
| Energy of an orbit | E = −GMm/2a |

The third line is the law of Kepler. A body at 1 au around a star of one solar mass needs one year,
whatever its own mass is.

## Softening

When two bodies come very near, `1/r²` goes to infinity and the step of the integrator explodes. The
program then uses a **softened** force inside the radius of the bodies:

```
a = -GM x / D^3 * min(1, D^3 / r^3)      D = the radius where the softening starts
```

Inside `D` the force grows in a straight line from the middle, as it does inside a real ball of matter. This
is not a trick: it is the correct force inside a body of constant density.

## What the program adds

- **Einstein**: a correction of the order 1/c² for pairs with a star or something heavier. It turns the long
  axis of an orbit. See [[maths-relativity]].
- **Gravitational waves**: a term of the order 1/c⁵ for two very dense bodies. They lose energy and spiral
  together.
- **Collisions**: when two bodies touch. See [[maths-collisions]].

> The overlay **Gravity** (key G) draws the same field that the equation gives: the depth of the net is the
potential, and the arrows are the force.
