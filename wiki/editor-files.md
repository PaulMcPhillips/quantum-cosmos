title: The editor: files and undo
section: The editor
order: 8
summary: A world is a JSON file with spaces, objects and changes. Undo holds every step.
see: editor-world, editor-timeline, engine-structure
tags: file, save, open, json, undo, world file

## The world file

**Ctrl+S** writes the world as a JSON text file. The file holds:

```
{
  "version": 1,
  "spaces": [ { "type": "gravity", "name": "...",
                "values":  { ... },         settings that are not the usual ones
                "objects": [ ... ],         the objects with place, speed and mass
                "changes": [ ... ] } ]      the changes over time
}
```

Only the settings that you changed stand in the file. Thus a file stays short and readable, and a new
version of the program can add a setting without breaking old files.

The type id of a space, for example `gravity`, never changes. The name on the screen may change.

## Undo

**Ctrl+Z** takes a step back, **Ctrl+Y** goes forward again. The editor writes a step for every change of a
setting, every new object and every removed object. The steps hold the whole world, thus undo always gives
exactly the state before the step.

## Pictures

`CosmosEditor.exe --shot out.png` writes one picture of the world and ends. With `--panel Wiki` the picture
shows the panel that you name in front. This builds the pictures for a document from a script.

> A world file holds no measurements and no results. It is a plan. The program calculates everything again
when it opens the file.
