title: Why the small things shake
section: Maths
order: 20
summary: Heat is movement. At the size of a protein the shaking is violent, and the Movement control shows it slowly, as a mean, or in stages.
see: maths-md, scene-proteins, scene-cell, scene-worm, maths-random

## Heat is movement

Temperature is not a property of one molecule. It is the mean energy of the movement of very many of
them. The law is simple:

    mean energy for each direction = kT / 2

k is the constant of Boltzmann, 1.38e-23 J/K, and T is the temperature in kelvin. At body heat, 310 K,
this gives 2.1e-21 joules for each direction, thus 6.4e-21 joules for each molecule.

That number looks small. For a molecule it is not. A water molecule weighs 3.0e-26 kg, thus its speed
is about 640 metres in a second: faster than sound. The molecules of the air in your room move at the
same speed. They do not go far, because they hit each other after a few nanometres, but between the
hits they are fast.

## What this means for a protein

A protein sits in water. Each of its atoms is hit from every side, about ten thousand billion times in
a second (1e13 s^-1). Every hit gives the atom a small push in a random direction. The result is the
movement that the Proteins scene draws: the chain never stops moving, and it never will, because the
pushes never stop.

This is not noise that the simulation adds. It is the reason why a protein folds at all. The chain
tries shape after shape, millions of millions each second, and it stays in the shape that holds the
lowest energy. Nothing guides it there. Heat alone searches, and the energy alone chooses. Take the
shaking away and the protein would never fold.

The same is true one size up. A cell has no pump that carries a molecule from one end to the other: it
lets the water push it, and the molecule arrives by chance. The law that this follows is the law of
Einstein for diffusion, 1905:

    mean square distance = 6 D t

D is about 10 square micrometres in a second for a small protein in water. A bacterium is 2
micrometres long, thus a protein crosses it in less than a millisecond. Chance is fast enough at that
size, which is why no cell needs anything else.

## Why the picture is hard to watch

Everything above is true, and all of it makes the picture hard to look at. A person cannot follow ten
thousand billion pushes in a second, and the shape of the thing hides behind its own shaking.

The Movement setting, in the menu of the Proteins, Cell and Worm scenes, gives four ways to see it:

1. **Full speed.** Every step, at the speed of the slider. This is the truth, and it is a blur.
2. **Slow.** A twelfth of that speed. One shake then lasts long enough to follow with the eye.
3. **Steady shape.** The same slow speed, and the picture draws where each thing has been over the
   last moments instead of where it is in this one. The mean of a shaking thing stands still.
4. **Stages.** The scene runs at full speed and stops at each named step of the story: the contacts
   of a fold, the copying of the DNA, the moults of the worm. A button goes on to the next one.

## The mean is not a trick

Setting 3 deserves a word, because it looks like cheating and is not.

Every structure of a protein in every table ever published is a mean. X-ray crystallography measures a
crystal that holds billions of copies of the molecule, over minutes; nuclear magnetic resonance
measures over seconds. Both are far longer than one shake. What comes out is the mean position of each
atom, and the measurement even reports how far each atom wanders about that mean: this is the B factor,
which every structure file holds.

So when the Movement setting stands at Steady shape, the picture shows the same kind of thing that a
structure in a book shows, and the shaking around it is what the B factor measures. Full speed shows
one moment, which no measurement has ever seen.

## In the code

The mean is a low-pass filter of the first order, in `engine/core/steady.h`:

    mean = mean * keep + now * (1 - keep)

With keep = 0.93 the mean holds about the last fifteen frames. A movement slower than that still
shows in full; the shaking, which changes its sign every frame, cancels itself out.
