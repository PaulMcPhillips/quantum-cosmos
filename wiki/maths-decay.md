title: Radioactive decay
section: Maths
order: 9
summary: Three kinds of decay, one law of chance, and half-lives from the measured tables.
see: scene-nucleus, maths-nuclear, game-overlays
tags: decay, alpha, beta, gamma, half-life, radiation, chance

A nucleus with too many or too few neutrons changes. Which change it makes depends on what is out of
balance.

| Kind | What leaves | What changes |
|---|---|---|
| Alpha | A helium nucleus (2 protons, 2 neutrons) | Z−2, N−2 |
| Beta minus | An electron and an antineutrino | A neutron becomes a proton |
| Beta plus | A positron and a neutrino | A proton becomes a neutron |
| Gamma | A photon | Nothing: the nucleus only loses energy |

## The law

A nucleus has no age and no memory. The chance to decay in the next second is the same for a new nucleus
and for an old one:

```
N(t) = N0 exp(-t / tau)        half-life T = tau ln 2
```

The program draws a random number for each nucleus in each step with the measured half-life. Thus a single
nucleus in the scene decays at a time that you cannot predict, while a thousand of them follow the curve
exactly.

## What you see

The overlay **Radiation** (key R) draws the particles that leave: alpha as a thick line, beta as a thin
one, gamma as a straight ray. Carbon-14 shows beta decay with a half-life of 5700 years; the scene runs
the clock fast enough to see it.

> The half-lives go from 10⁻²¹ seconds to 10¹⁹ years: 47 powers of ten. No other quantity in physics has
such a range from one law.
