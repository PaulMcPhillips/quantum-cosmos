title: Integrators: how a step forward works
section: Maths
order: 2
summary: Symplectic methods keep the energy over millions of steps. The program uses leapfrog, PEFRL and an adaptive method.
see: maths-gravity, editor-charts, maths-units
tags: integrator, leapfrog, symplectic, verlet, pefrl, energy, step

An equation of motion gives the acceleration. The **integrator** turns it into the next place and the next
speed. The choice of the integrator decides whether an orbit holds for a million turns or falls apart.

## Why not the simple method

The simple method (Euler) adds `v·dt` to the place and `a·dt` to the speed. The error of each step is small,
but the errors all point the same way: the energy grows, and after some thousand turns the planet has left
the system. The error is not random; it is a drift.

## Symplectic methods

A **symplectic** method keeps a value that is very near the true energy. The error of the energy then goes
up and down, but it never drifts. The program uses three of them:

| Method | Forces for each step | Where |
|---|---|---|
| Leapfrog (kick, drift, kick) | 1 | Planet formation, molecules, lipids |
| PEFRL, order 4 | 4 | The sandbox and the gravity space |
| Adaptive (Bulirsch-Stoer) | many | The planets of the solar system |

```
leapfrog:  v += a(x) dt/2 ;  x += v dt ;  v += a(x) dt/2
```

PEFRL (Omelyan and others, 2002) uses four forces for each step with carefully chosen weights. It gives the
error of a method of order four at the cost of four forces, and it stays symplectic.

## The adaptive method

The solar system needs more: the error after 1000 years must be smaller than a kilometre. There the program
uses an adaptive method that calculates each step with several step sizes and takes the limit. It makes the
step small when two bodies come near each other, and large when nothing happens.

> Open the chart of the energy in the editor to test your own world. A line that falls or rises steadily
means the step is too large. See [[editor-charts]].
