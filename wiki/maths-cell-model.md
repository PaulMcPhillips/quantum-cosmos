title: The model of a living cell
section: Maths
order: 21
summary: JCVI-syn3A, the simplest cell that lives. Balance equations in minutes, and 90 000 bodies in microseconds.
see: scene-cell, maths-md, data-sources
tags: cell, syn3a, metabolism, ribosome, division, crowding, flux

The cell scene uses a real organism: **JCVI-syn3A**, a bacterium that was built in a laboratory with only
493 genes. It is the simplest thing that grows and divides, and almost all of its parts are known.

## Two clocks

| Part | Clock | What it holds |
|---|---|---|
| `CellLife` | minutes | Food, energy, ribosomes, proteins, the copy of the DNA, growth, division |
| `CellCrowd` | microseconds | 40 000 to 90 000 bodies and the DNA thread, moving because of heat |

The two run together: the slow part says how many ribosomes exist, and the fast part shows them in the
right numbers in the right space.

## The balance equations

The slow part is not a simulation of single molecules. It is a set of balance equations with measured
rates: food in, energy out, protein made, membrane built, DNA copied. The cell divides when it has enough
of everything, not after a fixed time.

This is why the time between divisions changes when you change the food. The real cell does the same.

## Crowding

The inside of a cell is not a thin solution. About 30 % of the volume is molecules. The fast part shows
this: a protein cannot go straight anywhere, and the DNA thread fills a large part of the cell. Crowding
changes the rates of everything, and that is a real effect, not a detail of the picture.

> The setting `per` controls how many samples the slow part calculates for each minute. Lower it to run the
cell faster at a small cost in exactness.
