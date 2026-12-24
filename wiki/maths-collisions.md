title: Collisions
section: Maths
order: 7
summary: Merge, hit-and-run, erosion or shatter. The result comes from fits to published simulations.
see: maths-gravity, scene-build, scene-formation, maths-accretion
tags: collision, impact, merge, moon, roche, debris, shatter

Two bodies that touch do not always become one. What happens follows from four numbers: the two masses,
the speed at contact and the angle.

## The four results

| Result | When |
|---|---|
| **Merge** | Slow and nearly head-on. One body remains |
| **Hit and run** | Grazing. Both bodies continue, with damage |
| **Accretion or erosion** | The target grows or loses mass |
| **Shatter** | Very fast. The largest piece holds less than 10 % of the mass |

The borders between them come from fits to many published computer simulations: Leinhardt and Stewart
(2012) for the size of the pieces, Genda and others (2012) for the largest speed of a merge, Canup (2008)
for the mass that goes into orbit after a giant impact.

## The angle

`b` is the sine of the impact angle: 0 is head-on and 1 is a touch of the surfaces only. A grazing hit is
much less destructive, because only a part of each body meets the other. Most real hits are near 45°,
because that is the most probable angle of a random hit.

## The Moon

A slow giant impact throws a disc of melted rock into orbit. The mass in the disc, and the mass of the moon
that grows out of it, follow the fits of Canup and of Ida and others. The sandbox has a mission for this.

## Tides

A body that comes inside the **Roche limit** of a heavy body is pulled apart by the difference of the
gravity across it, without a hit at all:

```
d = 1.26 R (rho_M / rho_m)^(1/3)        for a rigid body
```

> The debris of a collision can collect into a moon again. The gravity space has a switch for it.
