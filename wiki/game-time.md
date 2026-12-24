title: The game: time, speed and the time line
section: The game
order: 2
summary: Play, pause, speed and a time line that goes to any time. Some scenes calculate the missing part first.
see: game-controls, engine-spaces, maths-integrators
tags: time, speed, pause, slider, clock, seek, rate

The bar at the bottom holds the clock of the scene. Each scene has its own clock and its own unit, because
a cell lives in minutes and a galaxy lives in millions of years. See [[scales]].

## The buttons

- **Play / Pause**: stops the clock. The camera still works, thus you can look around a frozen picture.
- **Restart**: builds the scene again from the start, with the settings that you changed.
- **Tour**: starts the guided film. See [[game-tour]].

## The speed

The slider **Speed** gives the units of the clock in one second of real time. It is **logarithmic**: the
middle of the slider is the middle of the powers of ten, not the middle of the numbers. Thus one slider
holds 1 day per second and 10 million years per second.

The text beside the slider always names the true speed, for example `4 days per second`.

## The time line

The long slider goes to any time. Two kinds of scene answer in two ways:

1. A scene with an **equation of the path**, for example the solar system, jumps at once. It calculates the
   place of each planet from the time. See [[maths-ephemeris]].
2. A scene with **steps**, for example the planet formation, must calculate every step up to that time. The
   word `calculating...` comes beside the clock, and the picture follows some moments later.

Hold the mouse over the time line: the popup names the time under the mouse.

> Some scenes have a logarithmic time line (`timeCurve`). The first half of the slider then holds the first
short part of the history, where everything happens, and the second half holds the long quiet rest.

## Forever

No scene has a wall at the end of its time. The slider grows when the clock comes near its end: the star
forge goes past 26 000 million years, and the cell counts over 120 hours. Only the data of a real
measurement has an end: the worm embryo stops at the last picture of the microscope.
