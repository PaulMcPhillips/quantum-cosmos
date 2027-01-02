title: The flat Earth and its fall
section: Maths
order: 26
summary: What the laws of physics do with a disc of rock that has the mass of the Earth and a wall of ice at its edge.
see: scene-earth, scene-universe, maths-gravity, maths-collisions, maths-planet-structure, engine-tests
tags: flat earth, disc, disk, ice wall, sph, gravity, collapse, tillotson, shock wave, lava, round, sphere, planet shape

A planet is round because its gravity is stronger than its rock. This page shows the opposite case: somebody gives you an
Earth that is a flat disc. What happens next? The program does not know the answer. It calculates the pull, the pressure
and the heat of 36 000 pieces of rock and iron, and the answer comes out of them.

## See it

1. Open the scene [[scene-earth]]. The scene [[scene-universe]] has the same button, in the menu of the Earth.
2. Press **Flat Earth**. Something unknown holds the disc in its shape, and you can look at it.
3. Press **Ice wall** or **From the side** for other views.
4. Press **Let gravity act**. The clock now counts the hours of the fall. Move the time line to go back.
5. Press **Make the Earth round again** to get the real planet back.

The axis of the disc is the axis of the Earth. It leans by 23 degrees, thus the Sun shines on the map only from March to
September. In the other months the button first moves the calendar to the next 21 June.

## The disc

The disc uses the map with the North Pole in the middle. On this map, each distance from the North Pole is correct. The
South Pole becomes the whole edge, and its ice becomes the wall. The disc has the same mass as the real Earth, thus the
Moon and the orbit round the Sun stay the same.

| Part | Value |
|---|---|
| Radius | 20 015 km, from pole to pole along the ground of the real Earth |
| Thickness | 1113 km, from the mass and the density |
| Iron | A sheet of 198 km in the middle, 32.5 % of the mass |
| Wall of ice | 300 km high and 700 km wide. This is free choice |

## Life on the disc

The pull at each point is the sum over all blocks of the disc:

```
g = G sum(m d / d^3)
```

- **You are light.** In the middle the pull is 1.93 m/s², a fifth of the real one. The disc is thin, and little rock
  is below you.
- **The ground feels steep.** Most of the disc is always on the side of the middle. Near the edge the pull goes more to
  the side than down, as on a slope of 54 degrees. You would climb to the wall of ice, not walk to it.
- **The seas run away.** Water goes to the lowest place. On a disc this is the North Pole. All seas would make one round
  hill there, 105 km high and 5700 km wide. The rest of the disc is dry, and the wall of ice has nothing to hold.

## Why it cannot stay

The outer parts press on the inner parts. To hold the shape, the middle needs a pressure of 59 GPa. Cold rock breaks at
about 0.3 GPa, 200 times less. Steel is not much better. Thus the disc is not a solid plate at this size: it moves like a
liquid, and it has no strength to fight the pull.

## The fall

These are the steps of the calculation with a disc that turns once a day:

| Time | What happens |
|---|---|
| 0 to 30 min | All the ground slides to the middle. The edge has the strongest pull, and it falls fastest |
| 30 min to 1 h | The edge pushes the rock before it into a thick ring, with a speed of some km/s |
| About 1 h 20 min | The ring closes. The rock has only two ways left: up and down. Two jets shoot out of the poles with 10 km/s |
| 2 to 4 h | Most of the matter falls back. Shock waves go through the body and melt it |
| After 5 h | A ball of lava with an iron core. About 3 % of the mass is lost into space |

The ball turns once in two hours, because matter that comes nearer to the axis must turn faster. The same law helps a
skater who pulls in the arms. The fast turn makes the ball flat at its poles. Switch off **The disc turns once a day**, and
the fall ends with a rounder ball.

The fall sets free as much heat as the Earth gets from the Sun in ten million years. The rock at the top boils. Its vapour
shines with about 2300 K, and the planet needs some thousand years to lose the heat.

## The equations

The method has the name **SPH** (smoothed particle hydrodynamics). Astronomers use it for the impact that made the Moon.
Each piece has a mass, a speed, a density and a heat. The density of a piece changes when its neighbours come nearer:

```
d(rho_i)/dt = sum_j m_j (v_i - v_j) . grad W
d(v_i)/dt   = -sum_j m_j (P_i/rho_i^2 + P_j/rho_j^2 + friction) grad W  +  gravity
d(u_i)/dt   = the work of the same forces
```

`W` is a smooth bell curve (Wendland, 1995). The friction acts only where matter comes together, as in a shock wave. There
it turns speed into heat.

The pressure `P` comes from the equation of state of **Tillotson** (1962), which was made for impacts at high speed. It
has one part for cold and pressed matter and one part for hot vapour:

```
P = (a + b / (u/(E0 eta^2) + 1)) rho u + A mu + B mu^2       eta = rho/rho0, mu = eta - 1
```

Gravity of far pieces uses a shortcut. A group of far pieces pulls almost as one heavy piece in its middle (Barnes and
Hut, 1986). This is 27 times faster than the sum over all pairs, and the pull differs by about 1 %.

The calculation runs in the background, ahead of the clock. It uses three of five threads of the processor, thus the picture
stays smooth. Ten hours of the fall need about one and a half minutes on a computer with six cores. On a slow computer the clock waits for it.

## Is it right?

The test `flat` checks the laws and not the picture:

- the pull in the middle against the exact formula for a cylinder,
- the way of the ground in the first ten minutes against free fall,
- the energy: the error stays below 5 % of the energy that the fall sets free,
- the spin: it changes by less than 1 %,
- the end: a round ball without spin, a flat ball with spin, and iron in the middle.

## What the model leaves out

- One piece is a block of rock more than 300 km wide. Smaller waves and stones do not exist in the calculation. The small
  rocks and the mist in the picture stand for such a block.
- The rock has no strength. This is right for a body of this size, but the first minutes would be a little slower.
- The wall of ice, the seas and the air have no mass in the calculation. Together they are less than 0.1 % of the Earth.
- The pattern on the lava is a picture. Its temperature comes from the calculation, but no eye can see 9000 K below
  the vapour: the top of the vapour is much cooler.
