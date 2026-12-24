title: The correction of Einstein
section: Maths
order: 6
summary: A term of the order 1/c² turns the orbit of Mercury. A term of the order 1/c⁵ makes two dense bodies spiral together.
see: maths-gravity, scene-blackhole, maths-blackhole-light
tags: relativity, einstein, mercury, precession, gravitational waves, post-newtonian

Newton is not wrong; he is incomplete. Near a heavy body the orbit of a planet is not a closed ellipse: the
long axis turns slowly.

## The first correction

The program adds the **first post-Newtonian** term for every pair where one body is a star or heavier:

```
a = -GM n / r^2
    - GM / (c^2 r^2) [ n ((1+3eta) v^2 - 2(2+eta) GM/r - 1.5 eta rdot^2) - 2(2-eta) rdot v ]
```

with `eta = m1 m2 / (m1+m2)^2`, `n` the unit vector between the bodies, and `rdot` the speed along the
line. The term is smaller than the Newton term by about (v/c)², which is 10⁻⁸ for Mercury.

That small number is enough: the long axis of Mercury turns by 43 arcseconds in a century. This was the
first proof of general relativity, and the program gives the same number.

## Gravitational waves

For two very dense bodies (two neutron stars, two black holes) the program adds a term of the order 1/c⁵.
It takes energy out of the orbit, and the two bodies spiral together. For ordinary planets this term is
smaller than 10⁻²⁰ and does nothing.

## Where it is switched off

The gravity space has a switch **Correction of Einstein**. Switch it off and watch the long axis of a close
orbit stop turning.

> Light near a black hole needs the full metric, not a correction. That is a different calculation. See
[[maths-blackhole-light]].
