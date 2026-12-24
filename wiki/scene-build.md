title: Scene: Sandbox
section: Scenes
order: 15
summary: Build your own planetary system: spawn a body, give it a speed, and watch what happens.
see: maths-gravity, maths-collisions, scene-gravity, scene-universe
tags: sandbox, build, mini-game, missions, spawn, orbit

**The mini-game. You make the system, the physics decides the rest.**

Click in space to put a body there, drag to give it a speed, and let go. The body then follows the same
gravity as every other scene. Nothing is scripted.

## The tools

| Tool | What it does |
|---|---|
| Spawn | Puts a body: a rock, a planet, a giant or a star |
| Speed | Drag an arrow to set the speed and the direction |
| Follow | Puts the camera on one body |
| Rules | Collisions on or off, trails, the strength of gravity |

## The missions

The scene holds missions: build a stable system of three planets, make a moon by a collision, throw a
planet out of the system. The mission checks itself while the simulation runs and tells you when it is
done.

## What to look for

- A circular orbit needs an exact speed: too slow and the body falls in, too fast and it leaves. The speed
  for a circle is √(GM/r). See [[maths-gravity]].
- Three bodies of a similar mass almost never stay together. One of them is thrown out, and the two others
  come nearer. This is the three-body problem, and it has no solution on paper.
- Two bodies that touch at a low speed become one. At a high speed they break. See [[maths-collisions]].

> Your systems are saved as files. `--saves FOLDER` on the command line says where. See
[[game-command-line]].
