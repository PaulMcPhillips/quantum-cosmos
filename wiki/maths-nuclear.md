title: The nuclear force and binding energy
section: Maths
order: 8
summary: The Reid potential, Pauli repulsion and the Coulomb force. Binding energies come from the AME2020 table.
see: scene-nucleus, maths-decay, maths-fusion
tags: nuclear force, binding, reid, pauli, ame2020, iron

The nucleus scene moves protons and neutrons as classical balls with three forces.

## The three forces

1. **The nuclear force**: the Reid soft-core potential (1968), a fit to the measurements of the scattering
   of two nucleons. It pulls at about 1 fm and pushes hard below 0.5 fm.
2. **Pauli repulsion**: two particles of the same kind and the same spin cannot be in the same state. In a
   classical model this becomes a repulsive term.
3. **The Coulomb force**: every pair of protons pushes with `k q² / r²`. This force has no limit of range,
   thus it grows with Z² while the nuclear force grows only with the number of neighbours.

Units: femtometre, MeV and fm/c, where 1 fm/c = 3.3·10⁻²⁴ s.

## Binding energy

A classical model cannot give the binding energy, because binding is a quantum effect. The program
therefore reads the measured values from the **AME2020** table of atomic masses. The curve of the binding
energy for each particle has its maximum at iron-56, about 8.8 MeV.

This one curve explains two things:

- **Fusion** gives energy for everything lighter than iron. See [[maths-fusion]].
- **Fission** gives energy for everything heavier.

That is why a star stops at iron, and why uranium splits. See [[scene-forge]].

> The balance of the two forces also explains the shape of the valley of stability: a heavy nucleus needs
more neutrons than protons, because the neutrons add nuclear force without adding electric repulsion.
