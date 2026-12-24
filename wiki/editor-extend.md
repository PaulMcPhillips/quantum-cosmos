title: The editor: a space of your own
section: The editor
order: 9
summary: A new kind of space is one class with six functions, and about thirty lines to show it in the editor.
see: engine-spaces, engine-properties, engine-structure
tags: extend, c++, new space, code, api, plugin

The editor shows every space that the engine knows. A new kind of space is a C++ class, and the editor then
has it without one line of editor code.

## The class

Write `engine/spaces/mything.h` and `.cpp` with a class that comes from `Space`:

```
class MyThing : public Space {
    const char *name()  const override { return "My thing"; }
    const char *scale() const override { return "1 m"; }
    const char *info()  const override { return "What it does."; }
    double metre() const override { return 1; }   the length of its unit
    void update(double dt) override;              one step
    double now() const override;                  the time of its clock
    double tMax() const override;                 the end of the time line
    void seek(double t) override;                 go to a time
    void draw(Renderer &r) override;              the picture
    void describe(Properties &p) override;        the settings
};
```

Then add one line to `spaceTypes()` in `engine/world/world.cpp` with an id that never changes.

## What you get for free

- The space stands in the library and in the command palette of the editor.
- `describe()` builds the inspector, the charts and the settings of the save file. See
  [[engine-properties]].
- The robot of the tests can use your space by the names of its settings. See [[engine-tests]].
- The wiki shows your article when you write `wiki/scene-<id>.md`.

> Look at `engine/spaces/gravity.cpp` first: it is the shortest complete space, about 200 lines with
comments.
