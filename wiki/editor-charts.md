title: The editor: the charts
section: The editor
order: 6
summary: The editor measures the space while it runs and draws the values over time.
see: editor-timeline, engine-tests, maths-integrators
tags: charts, graph, measure, energy, plot, series

The panel **Charts** draws numbers of the running simulation over time. Each space names the numbers that
it can measure, in the same list as its settings. See [[engine-properties]].

## How it works

The editor reads the measurements eight times in a second, not in every picture. More values give no
better chart and cost memory. Each value goes into a **series**, and the chart draws the series over the
clock of the space.

Pick the series in the list at the top of the panel. Two series with different units get two scales.

## What the numbers are good for

- **Energy**: the total energy of a closed system must stay the same. A line that falls shows that the step
  of the integrator is too large. See [[maths-integrators]].
- **Momentum** and **angular momentum**: the same test, for the motion.
- **Temperature**, **mass**, **count**: the story of the model, for example how many planets the disc has
  built up to now.

> The charts are the fastest way to see a mistake in your world. A world that loses energy is a world with
a step that is too large, or with two objects that come far too near.
