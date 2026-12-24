title: The inside of stars and planets
section: Maths
order: 11
summary: Hydrostatic equilibrium with real equations of state gives the radius, the density and the limits of mass.
see: maths-fusion, scene-forge, maths-planet-structure, scene-universe
tags: star, structure, hydrostatic, white dwarf, neutron star, chandrasekhar, main sequence

Everything that is heavy enough to be round holds itself up by pressure against its own gravity. One
equation says it:

```
dP/dr = -G m(r) rho(r) / r^2
```

The program integrates this from the middle outward, with the right relation between pressure and density
for the material. The answer gives the radius, the density at each depth and the total mass.

## The kinds of object

| Object | What holds it up | Limit |
|---|---|---|
| Planet | The strength and the pressure of rock, ice or gas | – |
| Star | The heat of fusion | 0.08 solar masses to burn hydrogen |
| White dwarf | Electrons that cannot share a state | 1.44 solar masses (Chandrasekhar) |
| Neutron star | Neutrons, the same rule | about 2.05 solar masses |
| Black hole | Nothing | – |

For the white dwarf the program uses the equation of state of a degenerate electron gas; for the neutron
star it integrates the Tolman-Oppenheimer-Volkoff equation with the SLy matter model. Both limits come out
of the calculation, not from a table.

## Main-sequence stars

For a star that burns hydrogen the program uses the fits of Tout and others (1996) and Hurley and others
(2000): the radius, the light and the temperature from the mass and the composition.

| Mass | Light | Life |
|---|---|---|
| 0.5 Suns | 0.03 | 60 000 million years |
| 1 Sun | 1 | 10 000 million years |
| 10 Suns | 5000 | 30 million years |

The light goes about with M³·⁵, and the life goes with M/L, thus about M⁻²·⁵.

> This is why a heavy star is a short story. It has more fuel, but it burns it thousands of times faster.
