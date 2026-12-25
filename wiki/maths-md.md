title: Molecular dynamics and bonds
section: Maths
order: 19
summary: Morse bonds, angle terms, Lennard-Jones and charges. Reactions come from collision energy, not from rules.
see: scene-molecules, scene-life, maths-integrators, maths-random, maths-thermal
tags: molecular dynamics, morse, lennard-jones, bonds, thermostat, reactions

The scene [[scene-molecules]] moves each atom with the law of Newton. The chemistry is in the forces.

## The forces

| Term | What it does |
|---|---|
| **Morse** | The bond between two atoms, with the measured bond energy and length |
| **Angle** | Holds the angle at an atom, for example 104.5° in water (VSEPR) |
| **Lennard-Jones** | The weak pull of all atoms, and the hard push when they touch (UFF parameters) |
| **Charges** | Partial charges give hydrogen bonds and hold salt together |

Units: ångström, femtosecond, electronvolt, atomic mass unit.

## Why Morse and not a spring

A spring never breaks. The Morse curve flattens at large distance, thus a bond with enough energy simply
comes apart. This single choice is what lets the model do chemistry instead of only vibration.

## Reactions

A reaction is not a rule in a table. Two atoms react when they meet with more energy along the line between
them than the barrier, and the barrier itself follows from the bond energies. This is **line-of-centres
collision theory**, and it gives the right dependence on temperature by itself.

## The heat bath

A **Langevin thermostat** holds the temperature: a small friction takes energy out, and a random kick puts
energy in. The two are tied together, thus the box settles at the temperature you ask for.

## The neighbour list

Most pairs of atoms are too far apart to matter. The program keeps a **Verlet list** of the neighbours
within a range plus a margin, and builds it again only when an atom has moved further than the margin. This
turns an n² problem into an n problem.

> The step is velocity Verlet, which is symplectic. See [[maths-integrators]].
