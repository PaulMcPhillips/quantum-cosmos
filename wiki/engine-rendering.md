title: How the picture is made
section: Inside the engine
order: 4
summary: Places relative to the camera, real light values, and a tone map at the end.
see: game-picture, maths-blackhole-light, engine-structure
tags: rendering, opengl, camera, tone map, bloom, shaders, float

The renderer must draw a thing of one metre on Pluto and a galaxy of 10²¹ metres with the same code.

## Places relative to the camera

A float has about 7 exact digits. The distance to Pluto in metres needs 13. The program therefore keeps all
places as **doubles** in the units of the space, and gives the graphics card only the difference between
the thing and the camera. That difference is always small, thus a float is enough.

This one rule is why a planet does not shake when the camera is far from the middle of the system.

## Real light values

The program calculates light in real values, not in the 0 to 1 of a screen. The Sun from the Earth, the Sun
from Pluto and a candle differ by many powers of ten. At the end a chain of steps presses this range into
the screen:

1. **Ambient occlusion**: dark in the corners of a shape.
2. **Bloom**: a glow around the very bright parts, as a real lens makes.
3. **Tone map**: the curve that presses the range. The setting **Exposure** moves the middle of the curve.
4. **FXAA**: smooths the hard edges, if it is switched on.

See [[game-picture]].

## Shaders

The shaders are plain text files in the folder `shaders`. **F5** loads them again while the program runs,
thus a change to the look of a star shows at once, with no rebuild.

Some shaders do real physics: `blackhole.frag` follows light rays in curved space. See
[[maths-blackhole-light]].

## OpenGL 4.5

The program uses direct state access, which lets it change an object without binding it first. This makes
the code shorter and the state of the graphics card easier to follow.
