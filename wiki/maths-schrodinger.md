title: The Schrödinger equation on a grid
section: Maths
order: 17
summary: The split-operator method with a fast Fourier transform. The total probability stays exactly 1.
see: scene-wave, maths-orbitals, maths-units
tags: schrodinger, split operator, fft, quantum, probability, grid

The scene [[scene-wave]] solves the time-dependent Schrödinger equation in two dimensions:

```
i dpsi/dt = ( -1/2 laplacian + V ) psi        (atomic units: hbar = m_e = e = 1)
```

on a grid of 256 × 256 points in a box of 80 Bohr radii.

## The split-operator method

The equation has two parts. The potential `V` is easy in **position** space, where it is only a
multiplication. The kinetic part is easy in **momentum** space, where the laplacian is also only a
multiplication. The method therefore does three steps:

1. Half a step of `V` in position space.
2. A fast Fourier transform, a full step of the kinetic part, and the transform back.
3. Half a step of `V` again.

Each part is a multiplication by a complex number of length 1, thus the **total probability does not
change**. This is not approximately true; it is exactly true, to the last digit of the float.

## What the picture shows

The brightness is `|psi|²`, the chance to find the particle there. The colour is the phase of `psi`. The
phase is what makes interference: two waves add as numbers with a direction, not as brightnesses.

## The edge

A wave that reaches the edge of the box would come back and spoil the picture. An absorbing layer at the
edge takes it away, as a real detector would.

> The grid sets the limits: a wave shorter than two grid points cannot be shown. Thus a very fast particle
needs a smaller box or more points.
