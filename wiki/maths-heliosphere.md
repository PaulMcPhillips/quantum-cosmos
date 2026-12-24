title: The heliosphere
section: Maths
order: 15
summary: The wind of the star blows a bubble into the gas between the stars. Pressure balance gives its size.
see: scene-universe, maths-magnetosphere, game-overlays
tags: heliosphere, solar wind, termination shock, heliopause, voyager, bubble

The Sun blows about a million tonnes of gas into space in every second. This wind pushes the gas between
the stars away and makes a bubble. The edge of that bubble is the real border of the solar system.

## The size

The wind thins out with the square of the distance, thus its pressure falls as 1/r². The gas between the
stars pushes back with a pressure that does not change. The bubble ends where the two are equal:

```
rho v^2 (1 au / r)^2 = P_ism
```

With 5 protons in each cubic centimetre at 440 km/s, and `P_ism = 1.8e-13 Pa`, this gives the **termination
shock** at **94.8 au**. Voyager 2 crossed it at 84 au on the way out and Voyager 1 at 94 au: the model is
right to about 10 %, and the difference is the real asymmetry of the bubble.

The **heliopause**, where the gas of the star stops completely, lies about 1.28 times further out: 121 au
in the model, and Voyager 1 measured 121.6 au.

## Other stars

For a star of another mass the program scales the wind with the light, `L ≈ M^3.5`, and the radius with its
square root. A star of 0.3 solar masses then has a bubble of about 33 au.

## The shape

The bubble is not a ball. The Sun moves through the gas at 23 km/s, thus the bubble has a nose and a tail:

```
r(theta) = r0 * 2 / (1 + cos theta)
```

The nose points to galactic longitude 255.4°, latitude +5.1°, which is the direction that the measurements
give.

> Press **M** in the solar system scene and zoom out past 25 au to see it.
