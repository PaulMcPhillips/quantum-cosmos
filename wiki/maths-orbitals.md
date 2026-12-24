title: Orbitals of the atom
section: Maths
order: 18
summary: The exact solutions for one electron: Laguerre polynomials times spherical harmonics.
see: scene-atom, maths-schrodinger, scene-molecules
tags: orbital, hydrogen, laguerre, spherical harmonic, shells, quantum numbers

One electron near a nucleus is the rare case where the Schrödinger equation has an exact answer on paper.
The answer splits into a radial part and an angular part:

```
psi(n,l,m) = R_nl(r) * Y_lm(theta, phi)
R = N e^(-x/2) x^l L(x)        with x = 2 Z r / n
```

`L` is an associated Laguerre polynomial, which the program calculates with its recurrence; `Y` is a
spherical harmonic.

## The rules

The three numbers are not free:

```
n = 1, 2, 3, ...        l = 0 ... n-1        m = -l ... +l
```

These rules are not a choice of the model. They are the only values for which the equation has an answer
that does not blow up. Everything in the periodic table follows from them: 2 states in the first shell, 8
in the second, 18 in the third.

## Energy and size

```
E = -13.6 eV * Z^2 / n^2          <r> grows with n^2 / Z
```

The energy of hydrogen is 13.6 eV in the ground state, and that number is the Rydberg energy. The light
that an atom sends out is the difference of two of these levels, which is why each element has its own set
of lines.

## Transitions

The program also calculates how fast an atom falls from one state to another by sending a photon, with the
electric dipole rate

```
A = (4 alpha w^3 / 3 c^2) * (max(l1,l2) / (2 l1 + 1)) * I^2
```

where `I` is the radial integral. The rule `l` must change by exactly 1 comes out of `I`: for any other
pair the integral is zero, and the transition does not happen.
