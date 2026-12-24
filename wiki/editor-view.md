title: The editor: the view and the handles
section: The editor
order: 4
summary: Turn the camera, select an object, and pull its place and its speed with the handles.
see: editor-start, editor-inspector, game-controls
tags: view, camera, handles, select, gizmo, mouse

The panel **View** shows the same picture as the game, with the tools of the editor on top.

## The mouse

| Action | What it does |
|---|---|
| Left button on an object | Selects it |
| Left button on a handle | Pulls the handle |
| Right button, drag | Turns the camera |
| Wheel | Nearer or farther |
| **F** | Puts the camera on the selected object |

## The handles

The selected object carries two handles:

- The **place handle**: three arrows in the directions x, y and z. Pull one to move the object.
- The **speed handle**: one arrow in the direction of the motion. Pull it to make the object faster or
  slower. The orbit in the view follows at once.

The numbers in the inspector change while you pull, and the inspector writes the same numbers back into the
handle. Both are two faces of the same value.

## The scale of the view

The text at the bottom left names the width of the view in the unit of the space: `au` in a solar system,
`nm` in a cell. The camera works in the unit of the space, thus it never loses its exactness at a small
scale. See [[engine-spaces]].

> A click on empty space removes the selection. The handles then disappear, and the camera turns around the
middle of the space again.
