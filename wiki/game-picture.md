title: The game: the picture settings
section: The game
order: 5
summary: Exposure, contrast, colour, resolution scale, field of view and smooth edges, and what each costs.
see: game-controls, quality, engine-rendering
tags: picture, image, exposure, contrast, resolution, fov, quality, performance

The group **Image** at the end of the right panel changes the picture, never the physics. The settings stay
when you change the scene.

| Setting | What it does | Cost |
|---|---|---|
| Exposure | The strength of the light before the tone map. Low values show the bright parts of a star | none |
| Contrast | Pulls the dark parts down and the bright parts up | none |
| Colour strength | 0 gives a grey picture, 2 gives strong colours | none |
| Resolution scale | Draws the picture smaller or larger than the window, then scales it | **large** |
| Field of view | The angle of the camera, in degrees. A small angle is a telescope | none |
| Smooth edges | Removes the steps on a hard edge (FXAA) | small |

## The tone map

The program calculates light in real values, not in the 0 to 1 of the screen. A star is millions of times
brighter than the ground beside it. A **tone map** at the end presses this large range into the screen, and
the exposure says where the middle lies. This is the same idea as the exposure time of a camera. See
[[engine-rendering]].

> If the pictures come slowly, the program draws fewer pixels by itself, see [[quality]]. If you want a
photograph, set the resolution scale to 2.0 and wait.
