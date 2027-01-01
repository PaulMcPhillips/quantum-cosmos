title: Start here
section: Start
order: 1
summary: What this program is, what it simulates, and where to begin.
see: scales, game-controls, editor-start
tags: begin, first, overview, introduction

Quantum Cosmos is one program with three faces: a **simulator** of physics, a **game** that lets you play
with that physics, and an **editor** that builds simulations without C++.

It covers 37 steps of ten, from the quarks inside a proton (10⁻¹⁵ m) to two galaxies that meet
(10²² m). No single calculation can do that. Instead each scale has its own scene with its own equations,
and the scenes hand their results to each other. See [[scales]].

## The three programs

| Program | What it is for |
|---|---|
| `QuantumCosmos.exe` | The game. One scene fills the screen. The menus change every setting while it runs. |
| `CosmosEditor.exe` | The editor. Panels, handles, charts and a time line. It saves a world as a file. |
| `qc_tests.exe` | The tests. 52 groups test the physics, many of them against published measurements. It comes only with a build from the source. |

## Where to begin

1. Start the game and press the button **Tour**. The film goes from a nucleus to two galaxies in some
   minutes and explains each stop. See [[game-tour]].
2. Open the scene **Universe**. Drag with the mouse to turn, and turn the wheel to go nearer or farther.
   See [[game-controls]].
3. Press **G** and **M**. The overlays draw gravity and the magnetic field. See [[game-overlays]].
4. Open the scene **Sandbox** and build your own planetary system. See [[scene-build]].
5. Open the editor and load an example world. See [[editor-start]].

## What is real, and what is not

Every scene uses the real equations of its scale, and public measured data where they exist: the positions of
the planets come from NASA JPL, the stars from a star catalogue, the proteins from the Protein Data Bank, and
the cells of the worm embryo from a microscope. The article [[data-sources]] names every source.

But the program must run at 60 pictures in each second on one computer. Thus each scene is a **model**, not
the thing itself. Each article in the section "Maths" says which equation it solves and what it leaves out.
The article [[engine-tests]] shows how the program is tested against measurements.

> This wiki is part of the program. The game opens it with **F2**, and the editor has the panel **Wiki**.
A "(?)" beside a setting shows a short text; one click on it opens the whole article.
