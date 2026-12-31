title: Picture quality
section: The game
order: 9
summary: How the program lowers its quality by itself on a slow computer, and how to choose the quality yourself.
see: maths-weather, start, scene-universe
tags: quality, performance, fps, settings, resolution, slow

The program keeps one number, the **level**, from Lowest to Highest. Two things ask for it:

- **The picture.** Below High, the program draws it with fewer pixels, and the graphics card makes it larger
  again. This helps in nearly every scene, because the graphics card spends its time on pixels. The menus
  always stay sharp.
- **The weather of the planets.** The lower levels have a less fine map of the cloud and fewer small shapes.

| Level | Pixels along each side | Weather of a planet |
|---|---|---|
| Lowest | 50 % | 256 x 128 cells |
| Low | 70 % | also relief and shadow of the clouds, and lightning |
| Medium | 85 % | 512 x 256 cells, thus also smaller eddies |
| High | 100 % | also single heaps of cloud, about 10 to 1 km wide, when the camera is near |
| Highest | 100 % | the same as High |

On the computer of the author, the Earth with a typhoon needs 7 ms for a picture of 2560 x 1080 at High. A very
large picture (5120 x 2880) needs 36 ms at High, 24 ms at Medium, 16 ms at Low and 9 ms at Lowest. For 60 pictures
in one second, a picture may need 16 ms.

A change of the level does not stop the weather. The storms stay where they are.

## What the program does by itself

The program measures the mean frame rate of the last two and a half seconds.

- Below **20 frames in a second** it goes one level down.
- Above **48** it goes one level up, but not above High.
- It stops on the way down when the frame rate is good again, or at the lowest level. Then it shows the old
  level once more, for the same time, and compares the two. When the lower level is not clearly faster, the
  pixels are not the reason, and the program keeps the sharp picture. Two colliding galaxies are such a case:
  there the time goes into the forces between the stars. The next try comes after 30 seconds, then after 60,
  and so on. A different scene gets a new try at once.

You can change both numbers, and also the highest level that the program may choose.

## How to choose it yourself

1. Open **Picture quality**. In the game, it stands in the panel on the right of the scene Universe. In the
   editor, open the menu View.
2. Turn off **Choose for me**.
3. Select a level. The program does not change it any more.

The game has a second control for all scenes: **Resolution scale**, in the section Image. Above 1 it draws
more pixels than the window has. Edges become smoother, and the picture costs more time. The program
multiplies this number with the part from the table.
