title: Scene: Atom
section: Scenes
order: 2
summary: The exact solutions of the Schrödinger equation for one electron. The cloud shows where it can be.
see: maths-orbitals, maths-schrodinger, scene-nucleus, scene-molecules
tags: atom, electron, orbital, shell, quantum numbers, hydrogen

**Size: about 10⁻¹⁰ m (ångström).**

The scene draws the **orbitals** of one atom: the exact solutions of the Schrödinger equation for an
electron near a nucleus. The cloud is not a track. It shows where the electron can be found, and the colour
shows the phase of the wave.

## The three numbers

| Number | Name | What it decides |
|---|---|---|
| n | principal | The shell, and the energy |
| l | angular | The shape: s is a ball, p is two lobes, d has four |
| m | magnetic | The direction of the shape in space |

Change n, l and m in the panel and watch the shape change. The rules `0 ≤ l < n` and `-l ≤ m ≤ l` come
from the equation itself, not from a choice of the program. See [[maths-orbitals]].

## What to look for

- The **node planes**: surfaces where the electron is never found. Their number is l.
- The shell 2p is much larger than 1s, and 3d larger again. The size grows with n².
- The chemistry of an element comes from the electrons in the outer shell alone. This is the first step to
  [[scene-molecules]].

> The hydrogen atom is one of the few problems of quantum mechanics with an exact solution on paper. Larger
atoms need a calculation; this scene uses the hydrogen shapes with a screened charge.
