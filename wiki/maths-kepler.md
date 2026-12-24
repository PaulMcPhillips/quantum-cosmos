title: Kepler orbits
section: Maths
order: 4
summary: Six numbers hold a whole orbit. The equation of Kepler turns a time into a place.
see: maths-gravity, maths-ephemeris, scene-universe
tags: kepler, orbit, ellipse, anomaly, elements, two-body

Two bodies alone move on an ellipse, a parabola or a hyperbola. This is the only case of gravity with an
exact solution, and the program uses it everywhere a full calculation is not needed.

## The six elements

| Element | What it means |
|---|---|
| a | half of the long axis: the size |
| e | how flat the ellipse is. 0 is a circle, near 1 is a long cigar |
| i | the tilt of the plane |
| Ω | where the orbit crosses the reference plane |
| ω | where the nearest point lies inside the plane |
| M | where the body is now on the orbit |

## The equation of Kepler

The place on the ellipse does not follow the time in a simple way: a body moves fast near the star and slow
far from it. The link is

```
M = E - e sin E
```

`M` grows with the time in a straight line, but `E` gives the place. The equation cannot be turned around
on paper, thus the program solves it with the method of Newton, which needs three or four steps.

## Universal variables

An ellipse, a parabola and a hyperbola have different equations in the school books. The program uses
**universal variables**, where one equation covers all three. This matters for a comet, whose orbit can
change from an ellipse to a hyperbola after a near pass at Jupiter.

> A Kepler orbit is exact for two bodies. With three bodies there is no solution on paper, and the program
calculates every step. See [[maths-gravity]].
