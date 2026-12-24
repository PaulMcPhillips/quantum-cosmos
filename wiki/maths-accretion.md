title: How planets grow
section: Maths
order: 13
summary: Two models: every rock as one body, or rings of average growth that run millions of years in a minute.
see: scene-formation, maths-collisions, maths-gravity, maths-integrators
tags: accretion, disc, growth, runaway, oligarchic, isolation mass, clusters

The disc around a young star holds 10²⁰ rocks. No computer can move them all, thus the program uses two
models with different costs.

## Model 1: single rocks

Thousands of bodies orbit the star, pull each other and merge when they touch. The step is a leapfrog, and
the units are au, solar mass and year, where `G = 4π²`. Exact, but slow: about 50 years in one second.

This model shows the real steps: **runaway growth**, where the largest body grows fastest because its
gravity reaches further, and then **oligarchic growth**, where a few large bodies each clear their own
ring.

## Model 2: rings

One particle stands for many rocks on similar orbits. The growth of each ring follows the average
equations of accretion, and the particles only show where the mass is. This runs **millions of years in a
minute**.

The two models agree on the large picture: the same number of planets at the same distances. Only the
single collisions are lost.

## The isolation mass

A body grows until it has eaten everything within its reach, about 4 Hill radii to each side:

```
R_Hill = a (m / 3M)^(1/3)
M_iso  = (8 pi a^2 Sigma)^(3/2) / sqrt(3M)
```

This is why a ring of a given surface density gives a planet of a given size, and why the planets stand far
apart.

## The ice line

Outside the distance where water freezes, the solid material is about four times more, because the ice also
counts. Thus the bodies there grow much faster and become the cores of the gas giants.

> Open the chart of the number of bodies in the editor: it falls from thousands to some tens, and the
shape of that curve is the story of the solar system.
