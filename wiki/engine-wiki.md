title: How to write an article
section: Inside the engine
order: 6
summary: One text file for each article, with a head of keys and a small Markdown body.
see: engine-tests, editor-extend, engine-properties
tags: wiki, article, markdown, write, format, links

This book is a folder of text files, `wiki/<id>.md`. Add a file and the program shows it; no code changes.

## The head

```
title: Gravity
section: Maths
order: 3
summary: One or two sentences for the popup of a setting.
see: maths-integrators, scene-universe
tags: newton, force, orbit

The body starts after the empty line.
```

| Key | What it does |
|---|---|
| `title` | The headline, and the text of a link |
| `section` | The group in the list on the left |
| `order` | The place inside the section. A small number comes first |
| `summary` | Stands under the title, and in every popup |
| `see` | Articles for the buttons "Read next" |
| `tags` | Extra words for the search |

## The body

| What you write | What comes |
|---|---|
| `## A headline` | A headline with a line under it |
| `**bold**` | Strong text |
| `` `code` `` | Text with one width for each letter |
| `[[maths-gravity]]` | A link with the title of that article |
| `[[maths-gravity\|the law]]` | A link with your own text |
| `- a point` | A list |
| `> a sentence` | A box with a bar at the side |
| `\|a\|b\|` | A table |
| ``` ``` ``` | A box for a formula |

## The link from a setting

Give the setting a wiki id in `describe()`:

```
{.help = "A factor on G.", .wiki = "maths-gravity"}
```

The "(?)" then shows the help, the title and the summary, and a click opens the article. See
[[engine-properties]].

> The test group `wiki` fails when a link points to an article that does not exist. Run it after you write
a new article. See [[engine-tests]].
