title: Scene: Solar system
section: Scenes
order: 12
summary: The real planets, moons, comets and stars, with start data from NASA JPL and an N-body calculation.
see: scene-earth, maths-ephemeris, maths-gravity, maths-heliosphere, maths-plates, maths-weather, maths-snow, maths-flat-earth, quality, data-sources
tags: universe, solar system, planets, jpl, milky way, comets, tectonics, seasons, snow, ice, flat earth

**Size: 10⁶ m (a planet) to 10²¹ m (the Milky Way). The largest scene of the chain.**

This is the main scene. It holds the Sun, the planets with their moons, the large asteroids and comets, and
behind them the stars of our neighbourhood and the whole Milky Way.

## Three views in one scene

1. **The solar system.** The start positions and speeds come from NASA JPL. From there the program
   calculates the motion itself, with the attraction of every body on every other body. See
   [[maths-gravity]] and [[maths-ephemeris]].
2. **Geology.** Zoom to the Earth and press **T**: the plates move, with the published model for the past
   and a calculation of the forces for the future. See [[maths-plates]].
3. **The Milky Way.** Zoom out past the stars: the galaxy with its measured rotation, its bar, its spiral
   arms and its dust. Each star moves on its own orbit.

## What to look for

- **The heliosphere** (press M): the bubble that the wind of the Sun blows into the gas between the stars.
  The wind slows down at 94.8 au in this model, near the 94 au that Voyager 1 measured. The border of the
  bubble stands at 121.4 au (measured: 121.6 au). See [[maths-heliosphere]].
- **Light and shadow**: a planet has a day side and a night side, and a moon can fall into the shadow of
  its planet.
- **The weather**: zoom to the Earth until it fills about half of the height of the window, and the clouds start
  to move. The same works for Mars and for the giant planets with their bands. See [[maths-weather]].
- **The seasons**: the snow and the sea ice of the Earth follow the date. Press a button in the section **Snow and
  ice** to see one year in 45 seconds, and press Escape to end it. The snow needs the map pack. See [[maths-snow]].
- **A flat Earth**: press **Flat Earth** in the menu of the Earth, and then **Let gravity act**. The laws of physics turn
  the disc into a ball of lava in some hours. See [[maths-flat-earth]].
- **Only the Earth**: the scene [[scene-earth]] shows it without the rest of the universe.
- **Comets** grow a tail near the Sun, and the tail always points away from the Sun, not backwards.
- Pull the time line far into the future and the orbits still hold together. The errors of the integrator
  stay small because it keeps the energy. See [[maths-integrators]].

> Press the button **Galaxies** at the top to open [[scene-galaxies]], where two galaxies meet.
