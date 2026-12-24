title: The tests
section: Inside the engine
order: 5
summary: 38 groups compare the physics with published measurements, and 20 robots use the menus like a player.
see: engine-structure, maths-random, editor-charts
tags: tests, ctest, robot, measurements, checks, quality

The program has two kinds of test, and both run from one command: `ctest --test-dir build`.

## The physics tests

`qc_tests` runs 38 groups with no window. Each check compares a result of the model with a **published
measurement**, not with an earlier run of the program:

| Group | What it compares |
|---|---|
| `ephemeris` | The place of the Earth and Neptune against the JPL tables |
| `eclipse` | The date and the place of real eclipses |
| `structure` | The radius of planets, the Chandrasekhar limit, the termination shock |
| `nuclear` | Binding energies against AME2020 |
| `chemistry` | Bond energies and angles |
| `embryo` | The cells of the worm against the microscope data |

A test that compares a program with itself only says that nothing changed. A test that compares it with a
measurement says that it is right.

## The robot tests

A robot test is a text file in `tests/robot`. It opens the real program without a window and uses the
**menus**, as a player does:

```
click Universe
ready
click Full solar system
wait 150
wheel -8
dark 200 620 220 180: 0.06
```

The robot knows where each button is, because Dear ImGui tells it. `dark` and `light` check that a part of
the picture really became darker or brighter. Thus a robot test can find a broken shader, a menu that does
not answer, and a picture that stays black.

20 robot scripts cover every scene, the tour, the sandbox and the heliosphere.

## The wiki

One group, `wiki`, reads every article of this book and checks that no link points into nothing, that every
article has a title and a summary, and that every scene has its article.
