title: The editor: the time line and the changes
section: The editor
order: 5
summary: Go to a time, and record a change of a setting at that time. The simulation repeats it.
see: editor-inspector, editor-files, game-time
tags: time line, changes, record, keyframe, seek, clock

The panel **Time line** holds the clock of the active space, and the list of the **changes**.

## The clock

The slider goes from the start of the space to its end. The text above it names the time and the end, in
the unit of the space. A space with a long quiet history uses a **logarithmic** slider, thus the first,
busy part is not pressed into a few pixels.

While a space with steps calculates the missing part, the word `calculating...` stands beside the clock.
See [[game-time]].

## A change

Move the clock to a time, then change a setting in the inspector. The editor writes a line into the list:

```
at 3.5 ys   Gravity.strength = 2.0
```

A small violet triangle marks the time on the slider. After **Ctrl+R** (back to the start) the simulation
runs again from zero and makes the change at that time by itself. In this way you build an experiment:
"after two years, double the mass of the star".

A change belongs to the world file, thus it comes back when you open the file again. See
[[editor-files]].

> A change at time zero is not a change: it is the start value. The editor writes it into the settings of
the space, not into the list.
