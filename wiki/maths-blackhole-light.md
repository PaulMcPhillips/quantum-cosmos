title: Light near a black hole
section: Maths
order: 23
summary: Each pixel follows a light ray backwards in the Schwarzschild metric. The shadow is 2.6 radii wide.
see: scene-blackhole, maths-relativity, engine-rendering
tags: black hole, light, geodesic, photon ring, shadow, shader, lensing

The black hole scene does not draw a ball with a glow. It calculates the path of light.

## Backwards from the eye

For each pixel the shader starts a ray at the camera and follows it **backwards** in the curved space, with
the exact photon equation of the Schwarzschild metric:

```
d2x/dl2 = -3/2 h^2 x / r^5          h = |x cross dx/dl|
```

The unit of length is the Schwarzschild radius. The ray either falls into the hole, which gives black, or
it escapes and takes the colour of what it meets: a star, the disc, or the background.

## The three things you see

1. **The shadow.** Larger than the horizon: a ray that passes inside 2.6 radii falls in. Thus the dark
   circle is 2.6 times the horizon, and this is the number that a real measurement gives.
2. **The photon ring.** A thin bright circle at exactly that radius, where light goes around the hole one
   or more times before it leaves.
3. **The bent disc.** The far side of the disc is lifted over and under the hole, because light from behind
   bends around it. A flat disc looks like a disc with a arch over it.

## Doppler beaming

The side of the disc that moves towards you is brighter and bluer; the other side is darker and redder. The
effect goes with a high power of the speed, thus the picture of a real black hole is clearly bright on one
side only.

> The horizon is 2.95 km for each solar mass. A hole of 10 solar masses is the size of a town.
