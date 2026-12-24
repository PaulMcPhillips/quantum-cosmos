title: The inside of a planet
section: Maths
order: 12
summary: Layers of iron, rock, ice and gas with the equations of state of Seager, which give the radius from the mass.
see: maths-star-structure, scene-formation, maths-plates
tags: planet, layers, core, mantle, radius, density, seager

A planet is layers: an iron core, a rock mantle, maybe ice, maybe a gas envelope. The program integrates
the same equation of pressure as for a star, with the measured equations of state of Seager and others
(2007) for iron, rock and ice.

## What comes out

- The **radius** from the mass and the composition. A rocky planet of 5 Earth masses is not 5 times wider;
  it is about 1.5 times wider, because the material is pressed together.
- The **pressure** at the centre: 360 GPa for the Earth.
- The **temperature** at each depth, from the heat of the forming and the decay of radioactive elements.

## Why it matters for the rest

- A liquid iron core that turns makes a **magnetic field**. See [[maths-magnetosphere]].
- A hot mantle that flows carries the plates. See [[maths-plates]].
- The border between a rocky planet and a gas planet lies near 2 Earth radii: above it, the planet holds a
  thick envelope of hydrogen, which makes it much larger for little extra mass.

> The program uses these layers to decide what a new planet from [[scene-formation]] becomes when it enters
the solar system.
