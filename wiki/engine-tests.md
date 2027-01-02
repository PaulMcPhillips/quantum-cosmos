title: The tests
section: Inside the engine
order: 5
summary: 52 groups test the physics, many of them against published measurements, and 27 robots use the menus like a player.
see: engine-structure, maths-random, editor-charts
tags: tests, ctest, robot, measurements, checks, quality

The program has two kinds of test, and both run from one command: `ctest --test-dir build`.

## The physics tests

`qc_tests` runs 54 groups with no window. Many checks compare a result of the model with a **published
measurement**. The other checks test an exact solution or a rule, for example that the photo adds no water to
the clouds:

| Group | What it compares |
|---|---|
| `ephemeris` | The place of the Earth and Neptune against the JPL tables |
| `eclipse` | The date and the place of real eclipses |
| `structure` | The radius of planets, the Chandrasekhar limit, the termination shock |
| `nuclear` | Binding energies against AME2020 |
| `chemistry` | Bond energies and angles |
| `embryo` | The cells of the worm against the microscope data |
| `earth` | The rain, the wind and the cloud of the Earth against measurements, in January and in July |
| `seasons` | The snow and the ice of each month against satellites, 34 weather stations and 20 lakes |
| `worlds` | The climate of invented planets: cold, hot, dry, fast, slow and with a large tilt |
| `flat` | The fall of a flat Earth: free fall, energy, spin, and a round ball at the end |
| `ink` | The eddies of the air, and the maps that say where the air stood before |
| `shapes` | The small shapes of the clouds from the photo: they add no water, and storms keep their hand |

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

30 robot scripts cover every scene, the tour, the sandbox, the heliosphere, the weather, the seasons and the flat
Earth. The three scripts of the seasons need the map pack. Without it, the build leaves them out.

## The wiki

One group, `wiki`, reads every article of this book and checks that no link points into nothing, that every
article has a title and a summary, and that every scene has its article. It also reads the code and checks that each
article behind a "(?)" exists.
