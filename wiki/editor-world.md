title: The editor: the world tree
section: The editor
order: 2
summary: A world holds spaces, a space holds objects, and a space can sit inside another space.
see: editor-start, editor-inspector, engine-spaces, scales
tags: world, tree, spaces, objects, hierarchy, library

The panel **World** shows the tree of your world. The tree has two levels that mean different things.

## Spaces

A **space** is one simulation with one kind of physics and one unit of length: a solar system, a cell, a
nucleus. Press **Add a space** and pick a type. Each type is a different model, and the article of the
scene says what it calculates. See [[scales]].

A space can carry another space. Put a cell space inside the planet of a gravity space, and the cell then
knows where it is in the large world. The small space keeps its own clock and its own unit. The field
`host` names the object that carries it.

## Objects

An **object** is one thing inside a space: a star, a planet, a molecule. Drag it out of the **Library**, or
copy one with **Ctrl+D**. The **Del** key removes the selection.

The library holds groups for each kind of space. The group `Planets and moons` holds an asteroid, a comet,
a moon, a rocky planet, an ocean planet and an ice giant, each with real numbers for mass and radius.

## The search

The field at the top of the tree searches the names of all spaces and objects. In a world with 400 objects
this is faster than the eye.

> The order of the objects in the tree has no meaning for the physics. Gravity works between all objects of
a space, whatever their place in the list is. See [[maths-gravity]].
