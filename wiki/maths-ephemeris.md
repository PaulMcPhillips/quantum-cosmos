title: The ephemeris: where the planets really are
section: Maths
order: 5
summary: Start data from NASA JPL, then an N-body calculation forward and backward in two threads.
see: maths-gravity, maths-kepler, data-sources, game-time
tags: ephemeris, jpl, planets, dates, threads, accuracy

The solar system scene does not invent its planets. It starts from measured places and speeds and
calculates from there.

## The start

The start values are the state vectors of NASA JPL for the epoch J2000 (1 January 2000, 12:00): a place in
kilometres and a speed in kilometres per second for the Sun, the planets, the large moons, the dwarf
planets and a list of comets and asteroids.

## The calculation

From the start, the program solves the full N-body problem with the correction of Einstein and an adaptive
integrator. Steps of one to two days are sufficient for the planets. See [[maths-integrators]].

Two background threads run from the start time: one forward, one backward. The time line can then jump to
any date without a wait, because the answer is already there. The scene says `calculating...` only when you
ask for a date that the threads have not reached.

## How exact is it

A test in the program compares the result with the JPL tables: the error for the Earth after 100 years
stays small enough that the date of an eclipse is still right. The errors grow with the time, because the
solar system is chaotic: a small error doubles about every 5 million years.

> The program also keeps the **collisions**: when two bodies touch, the heavier one swallows the lighter
one, and the list of the bodies changes from that time on. The time line knows which bodies exist at which
date.
