title: Chance in the simulation
section: Maths
order: 25
summary: Every random number comes from a seed, thus the same world always gives the same film.
see: maths-md, maths-decay, engine-tests, editor-files
tags: random, seed, repeat, noise, chance, test

Many parts of the program use chance: the start places of the molecules, the kicks of the heat bath, the
moment a nucleus decays, the shape of a disc of rocks.

## Everything comes from a seed

The program never asks the clock or the operating system for a random number. Each simulation takes a
**seed**, and the same seed always gives the same sequence. This has three good results:

1. A world file gives the same run every time you open it. The file holds the seed.
2. A test can check an exact number, not only a rough range. See [[engine-tests]].
3. A bug can be found again. Without a seed, a rare error may never come back.

## Where chance is real physics

In the heat bath of [[maths-md]] the random kick is not a trick: a real molecule in water is really hit by
water molecules in random directions. The size of the kick is tied to the friction and the temperature, and
together they give the right thermal motion.

In [[maths-decay]] the chance is the physics itself. A nucleus has no clock inside it.

> Change the seed of a scene and run it again: the shapes are different, the numbers that matter are the
same. That is the test of a good model.
