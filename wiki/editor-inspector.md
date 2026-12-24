title: The editor: the inspector
section: The editor
order: 3
summary: Every setting of the selected thing, with its unit, its limits and a link into this wiki.
see: editor-world, engine-properties, editor-timeline
tags: inspector, properties, settings, units, help

The panel **Inspector** shows the selected space or object. The editor does not know the settings of a
space: each space names them itself with `describe()`, and the inspector builds the rows from that list.
See [[engine-properties]].

## What a row holds

- The **name** of the setting, in words, not in the name of the variable.
- A **(?)** with a short text. Click it to open the whole article in this wiki.
- The **unit** beside the number, for example `kg` or `au`.
- **Limits**: a slider only goes from the smallest to the largest value that the model allows.
- A **logarithmic** slider where the range covers many powers of ten, for example a mass.

## Groups

The settings stand in groups: `Physics`, `Picture`, `Measurement` and others. A group opens and closes with
a click. The group `Picture` never changes the simulation.

## While the clock runs

Change a setting at any time. Most settings work at once. Some settings build the space again, because the
model cannot change them in the middle; the inspector says so in the help text.

> The time line writes a **change** when you move a setting while the clock is not at zero. The simulation
then repeats this change at this time after a new start. See [[editor-timeline]].
