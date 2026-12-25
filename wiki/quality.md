title: Picture quality
section: The game
order: 9
summary: How the program spends its time, how it lowers the quality by itself, and how to stop it.
see: maths-weather, start, scene-universe
tags: quality, performance, fps, settings, stress test

Every simulation in this program can be made finer, and every finer step costs time. A model of the
air on 512 cells is eight times the work of one on 192. A cloud of dust with a million rocks is a
hundred times the work of one with ten thousand.

So the program keeps one number, the **level**, from Lowest to Highest, and everything that costs real
time asks it how large to be.

## What it does by itself

The program watches the frame rate, smoothed over about a second so that one slow frame does not count.

- Below **20 frames a second** it takes a level away.
- Above **48** it puts one back.
- It waits two and a half seconds between changes, so the two cannot fight each other.

Both numbers can be moved. You can also set the highest level the automatic part is allowed to choose,
which is useful on a machine that can hold a level but gets hot doing it.

## Choosing it yourself

Turn off **Choose for me** and set the level by hand. Nothing then lowers it. Highest costs about seven
times as much work as Lowest.

If you have a strong machine, set it to Highest and leave it there. The models have no built-in ceiling
beyond that level: the weather resolves single storms, the dust clouds resolve single rocks. Stress
testing the program this way is worth doing and the numbers it shows are real.

## Where to find it

- **Game**: the panel on the right, in the Universe scene, under Picture quality.
- **Editor**: View, then Picture quality.

## What the level changes

| Level | Air of a planet | Picture of the air |
|---|---|---|
| Lowest | 96 x 48 cells | 96 x 48 pixels |
| Low | 128 x 64 | 128 x 64 |
| Medium | 192 x 96 | 384 x 192 |
| High | 256 x 128 | 512 x 256 |
| Highest | 512 x 256 | 2048 x 1024 |

A change throws the models of the air away, so they build again at the new size. That takes about half
a second for each planet near the camera.
