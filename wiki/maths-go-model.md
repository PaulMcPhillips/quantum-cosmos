title: The Go model of protein folding
section: Maths
order: 20
summary: Each amino acid is one ball, and only the contacts of the real structure attract. The shape of the end guides the way.
see: scene-proteins, maths-md, data-sources
tags: folding, go model, protein, contacts, funnel, native

Folding a protein atom by atom would take years of computer time for one second of real folding. The Go
model (Clementi, Nymeyer and Onuchic, 2000) makes it possible in a moment.

## The idea

- Each amino acid is **one ball**, not twenty atoms.
- Two balls attract each other **only if they touch in the measured structure**.
- Everything else only pushes.

The measured structure comes from the Protein Data Bank. See [[data-sources]].

## Why this is allowed

It looks like cheating: the model knows the answer. But the question is not "what is the shape?" The
question is "**how does the chain find it?**", and the model answers that without being told the way.

The result is the **funnel**: many starting shapes, all leading down to one. The model gives the right
order of the steps for many small proteins, the right sudden change from unfolded to folded, and the right
behaviour with temperature.

## What it cannot do

- It cannot predict a shape that nobody has measured.
- It cannot show a protein that folds wrongly into a different stable shape.
- It cannot show the water, which it only treats as friction and random kicks.

## Assembly

The same file also builds large machines from finished parts. The parts are rigid, they move because of
heat, and two parts bind when they stand in nearly the same position to each other as in the measured
structure.

> Raise the temperature and the protein unfolds. The energy chart then goes back up, and the chain searches
again.
