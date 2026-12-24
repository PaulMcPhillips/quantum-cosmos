title: Properties: one list, four uses
section: Inside the engine
order: 3
summary: Each class writes describe() once. The inspector, the save file, the time line and the charts all read it.
see: editor-inspector, editor-extend, engine-spaces
tags: properties, reflection, describe, inspector, charts, settings

C++ cannot look inside a class by itself. The program therefore uses a small, hand-written form of
**reflection**: each class writes one function `describe()` that connects a name to each variable.

```
void describe(Properties &p) override {
    p.group("Physics");
    p.add("strength", "Strength of gravity", &strength,
          {.least = 0, .most = 10, .help = "A factor on G. 1 is the real universe.",
           .wiki = "maths-gravity"});
    p.measure("energy", "Total energy", [this] { return totalEnergy(); }, {.unit = "J"});
}
```

## Who reads this list

1. **The inspector** builds a row for each entry, with the right control: a slider for a number with
   limits, a switch for a true-or-false, a field for a text. See [[editor-inspector]].
2. **The world file** saves only the settings that are not at their usual value.
3. **The time line** can change any setting at any time, because it can find it by name. See
   [[editor-timeline]].
4. **The charts** read the measurements. See [[editor-charts]].

## What `About` holds

| Field | What it does |
|---|---|
| `unit` | The unit beside the number |
| `least`, `most` | The limits of the slider |
| `log` | A logarithmic slider for a wide range |
| `help` | The short text in the "(?)" |
| `wiki` | The article behind the "(?)" |
| `format` | How the number is printed |

> The field `wiki` is how a setting reaches this book. Add an id and the "(?)" shows the summary of the
article and opens it on a click.
