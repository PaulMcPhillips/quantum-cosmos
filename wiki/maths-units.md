title: Units and constants
section: Maths
order: 1
summary: Each scale uses its own units, because one unit for all 37 powers of ten loses the small things.
see: scales, engine-spaces, maths-gravity
tags: units, constants, si, atomic units, au, precision

A double number holds about 16 exact digits, a float about 7. The program covers 37 powers of ten. Thus one
unit for everything would lose either the atom or the galaxy.

## The unit of each scale

| Scale | Length | Time | Energy |
|---|---|---|---|
| Nucleus | femtometre (10⁻¹⁵ m) | fm/c = 3.3·10⁻²⁴ s | MeV |
| Atom, wave | Bohr radius (5.29·10⁻¹¹ m) | 24.19 attoseconds | hartree |
| Molecules | ångström (10⁻¹⁰ m) | femtosecond | electronvolt |
| Cell | nanometre | minute (life), microsecond (motion) | – |
| Planets | kilometre | second or day | joule |
| Star forge | metre (SI) | million years | joule |
| Galaxies | kiloparsec | million years | – |

Each space names its own unit with `metre()`, and the camera works in that unit. See [[engine-spaces]].

## The constants

All constants stand in one file, `engine/core/constants.h`, with the values of CODATA and the IAU:

```
c    = 299 792 458 m/s          exact
G    = 6.674 30e-11
h    = 6.626 070 15e-34         exact
kB   = 1.380 649e-23            exact
au   = 149 597 870.7 km         exact
GM_Sun = 132 712 440 041.939 38 km^3/s^2
```

> `GM` of the Sun is known far better than `G` and the mass of the Sun each on their own. Thus the program
uses `GM` as one number wherever it can, and never multiplies `G` by a mass of the Sun.
