title: The game: the command line
section: The game
order: 6
summary: Options for a scene, a camera, a time, a picture file and the robot that uses the menus.
see: game-controls, quality, engine-tests, editor-start
tags: command line, options, arguments, shot, screenshot, robot, film

The game takes options on the command line. They help a test, a picture for a document, or a start in the
scene that you want.

```
QuantumCosmos.exe --scene universe --preset 3 --size 1600x900 --shot out.png
```

| Option | What it does |
|---|---|
| `--scene NAME` | The scene at the start: a name like `universe` or a number |
| `--preset N` | The experiment number inside the scene |
| `--focus NAME` | Puts the camera on this object |
| `--time T` | Sets the clock before the first picture |
| `--dist D` `--yaw A` `--pitch A` | The place of the camera |
| `--rate R` | The speed of the clock |
| `--overlay rgmtcf` | Switches overlays on: radiation, gravity, magnetic, tectonics, ... |
| `--simulate S` | Calculates S seconds of the simulation before the picture |
| `--shot FILE.png` | Writes one picture and ends |
| `--size WxH` | The size of the window |
| `--no-ui` | Hides the menus |
| `--scale 1.5` | The size of the menus |
| `--film` | Starts the tour. `--stop N` begins at stop N (0 to 15) |
| `--play FILE` | A robot uses the menus. See [[engine-tests]] |
| `--saves FOLDER` | The folder for the systems of the player |
| `--quality N` | Holds one quality level, from 0 (least work) to 4. See [[quality]] |

The editor takes `--open FILE` (a world file), `--panel NAME` and `--shot FILE.png`.

> `--shot` opens no window on the screen. It calculates the picture and ends, thus you can make many
pictures in a row from a script.
