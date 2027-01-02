# Quantum Cosmos

A simulator, a game and an editor in C++20 and OpenGL 4.5. It goes from the quarks in a proton (10⁻¹⁵ m) to
galaxies that collide (10²² m). Each scale uses the equations of its own physics, and public measured data
where they exist. The engine is a library: the game, the editor and your own programs use the same spaces.

![The Earth on 1 January 2025, with the menu of the scene Universe](docs/earth.jpg)

| | |
|---|---|
| ![Saturn](docs/saturn.jpg) Saturn, with the shadow of the planet on the rings | ![The Moon](docs/moon.jpg) The Moon, from the heights that NASA measured with a laser |
| ![Pangaea](docs/pangaea.jpg) Plate tectonics: the Earth 249 million years ago | ![Launch tool](docs/sandbox.jpg) The sandbox: pull the arrow to give a planet its speed |
| ![Young disc](docs/young_disc.jpg) Planet formation: swarms of rocks and small planets after 1.1 million years | ![Gas giant](docs/gas_giant.jpg) After 3.6 million years, a gas giant made a gap in the disc. It throws small planets away |
| ![Birth of the Moon](docs/moon_birth.jpg) A planet hit the young Earth. A moon grows from the debris | ![Supernova](docs/supernova.jpg) A star explodes, and its planets lose their orbits |
| ![Black hole](docs/black_hole.jpg) The gravity of a black hole bends the light of its disc | ![Galaxies](docs/galaxies.jpg) The Milky Way and Andromeda after their first meeting |
| ![Double slit](docs/double_slit.jpg) One electron goes through two slits | ![Salt](docs/salt.jpg) Water dissolves a salt crystal |
| ![Electron cloud](docs/atom.jpg) The electron cloud of a 3d state. The colour is the sign of the wave | ![Protocell](docs/cell.jpg) A protocell, cut open, with the genomes inside |
| ![A protein folds](docs/protein.jpg) A chain of 56 amino acids folds into protein G | ![A virus builds itself](docs/virus.jpg) 60 equal proteins close to the shell of a virus |
| ![A living cell](docs/minicell.jpg) The cell JCVI-syn3A: 40 000 molecules and its DNA, at true scale | ![An embryo](docs/embryo.jpg) Cells follow three rules. The lower part folds in and becomes the gut |
| ![The worm embryo](docs/worm.jpg) The measured embryo of *C. elegans*, with the colours of its tissues | ![The editor](docs/editor_small.jpg) The editor: the same spaces with panels, handles and charts |

## Download

Quantum Cosmos is a Windows program. Take the newest release, unpack the zip, and run
`QuantumCosmos.exe`:
<https://github.com/PaulMcPhillips/quantum-cosmos/releases/latest>

The programs have no signature, thus Windows can show "Windows protected your PC" at the first start. Press
**More info** and then **Run anyway**. Do this only when your copy comes from the page above. When Smart App
Control of Windows 11 is on, it can block the programs completely.

The page <https://paulmcphillips.github.io/quantum-cosmos/> holds pictures and the same link.

## The browser version (stopped)

A browser version ran until December 2026. It held the solar system only, and it was slow. It is no longer
published.

The source is still here, in `web/main.cpp` and `web/shell.html`, with `tools/build-web.ps1`. Nothing else in
the project depends on it. To take it up again, get the [Emscripten SDK](https://emscripten.org/) one time:

```powershell
git clone https://github.com/emscripten-core/emsdk.git $env:USERPROFILE\emsdk
& "$env:USERPROFILE\emsdk\emsdk.bat" install latest
& "$env:USERPROFILE\emsdk\emsdk.bat" activate latest
```

The port fits the source of commit `bb6653d` (25 December 2026). It does not compile with the present source,
because `web/main.cpp` calls old functions of the class `Weather`. Check out this commit, then build it:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\build-web.ps1 -Serve
```

The result is in `dist\web`: four files that any web server can hold. The port has the weather of the
planets, but not the life of the worm or the rebuild.

## Start the program

You need:

- Windows 10 (version 1903 or later) or Windows 11, and a graphics card with OpenGL 4.5. The program was tested
  with a GeForce RTX 2060 SUPER.
- A processor with the instructions AVX2. Intel makes them since 2013, and AMD since 2015. Some Pentium and
  Celeron models do not have them.
- Visual Studio with the workload "Desktop development with C++".
- Python 3, but only to build the maps of the planets or the climate files of the Earth again.

Build and start:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Run
```

The first build downloads the source code of GLFW, GLM and Dear ImGui into the build folder. It installs
nothing. When the path of the project is long, the build folder is `%TEMP%\QuantumCosmos-build`.

Each build also writes two shortcuts on the desktop: **Quantum Cosmos** and **Cosmos Editor**. They always
point to the newest build, thus one click starts the program. The option `-NoShortcut` stops this.

### Make a package for other computers

One script builds the two zip files of a release into the folder `dist`:

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\package.ps1
```

It takes the version from the line `project(QuantumCosmos VERSION ...)` in `CMakeLists.txt`, builds with
`-Portable`, and writes `QuantumCosmos-<version>-win64.zip` with the programs, plus
`QuantumCosmos-<version>-maps.zip` when this computer has the maps. `QuantumCosmos.exe --version` names the
build.

A portable build is the important part. A normal build writes the path of this project into the program, as
the last place to look for data. A portable build does not, thus it finds its data only in its own folder or
in the current folder. The package holds the two programs and four folders beside them: `data`, `shaders`,
`wiki` and `tools`. The maps go into a fifth folder, `assets`. Without `wiki` the programs run, but the key F2
shows only a note.

The first start of a scene can need up to 10 seconds, because the graphics driver must translate the shaders.
It keeps the result, thus all later starts are fast.

### Maps of the planets

Git does not contain the maps, because they need 220 MB. The
[latest release](https://github.com/PaulMcPhillips/quantum-cosmos/releases/latest) holds them as a map pack:
open `QuantumCosmos-<version>-maps.zip` into the folder of the program, and it gets `assets/textures`.

In a new clone you can also build the maps again from the original files. Build the program first, then:

```powershell
python tools/fetch_data.py textures maps
```

This downloads approximately 1.7 GB from the servers of Solar System Scope, NASA, USGS and NOAA.
Without the maps the program also starts, but the planets have invented surfaces, the geological past has no
continents, and the Earth has no snow and no sea ice.

## Scenes

The buttons at the top select the scene. The mouse wheel connects Nucleus, Atom, Molecules, Proteins, Life,
Cell, Tissue, Worm and Universe: turn it at the limit of the zoom to go to the next scale. In this way you go
from one quark to a whole animal in seven steps. Some scenes also have a button that gives an object to a
different scene.

| Scene | Size | What you can do |
|---|---|---|
| Nucleus | 10⁻¹⁵ m | Add protons and neutrons. The nuclear force holds them together. Watch the decay of unstable nuclei, look at the quarks, and start one of six fusion reactions. |
| Atom | 10⁻¹⁰ m | Look at the electron clouds of all 118 elements. Mix two states: the cloud oscillates and sends out light. |
| Wave | 10⁻⁹ m | Send an electron through a double slit, a barrier or a crystal. Measure its position. |
| Molecules | 10⁻⁹ m | Atoms make and break chemical bonds. Burn hydrogen, dissolve salt, make minerals, start the primordial soup, or type a molecule as a SMILES text (for example `CCO` for ethanol). |
| Proteins | 10⁻⁹ m | A chain of amino acids folds into a protein, a ribosome builds a new chain, and five large machines build themselves from their parts: haemoglobin, the nucleosome, ATP synthase, the ribosome and the shell of a virus. |
| Life | 10⁻⁸ m | Lipids join and make membranes without help. Look into a protocell: a closed membrane with genomes. The genomes copy themselves with errors and evolve. |
| Cell | 10⁻⁷ m | A complete living cell at true scale: the bacterium JCVI-syn3A with 493 genes. 40 000 molecules move because of heat, the DNA is copied, and the cell grows and divides each 105 minutes. |
| Tissue | 10⁻⁴ m | Cells follow three rules about their neighbours. From these rules come a ball, a hollow ball, a tube, the first gut and the spinal cord. One cell can forget the rules: then a tumour grows. |
| Worm | 10⁻⁴ m | The measured embryo of the worm *C. elegans*: every one of its 1332 cells on its real path, with its family and its work in the animal. |
| Evolution | 4000 million years | One tall page. It starts with a landscape and an old oak. Its roots go down through the soil with the first cells, and then the tree of life leads to today: 304 life-forms with their age and with what was new. Click on one to see its line. |
| Forge | 10⁴ to 10¹⁰ m | Select the elements and the mass. The equations decide if you get an asteroid, a planet, a star, a white dwarf, a neutron star or a black hole. The distance from the Sun decides about seas, ice and clouds. |
| Planet formation | 10¹² m | A disc of rocks, ice and gas becomes a planetary system in some minutes. Send its planets to the Forge, and from there into the solar system. |
| Planet Earth | 10⁶ to 10⁹ m | The Earth and the Moon without the rest of the universe. Hide the weather, watch the seasons and the plates, or make the Earth flat. |
| Universe | 10⁶ to 10²¹ m | The real solar system, 109 400 real stars and the Milky Way. This scene also has the plate tectonics, the weather, and the seasons with their snow and ice. |
| Black hole | 10⁴ to 10¹³ m | The light goes on curved paths. Send stars to the hole, and compare your clock with a clock on the Earth. |
| Galaxies | 10²² m | The graphics card calculates the gravity between all pairs of 40 960 particles. Each particle stands for two million suns. The picture draws several stars for each particle: more stars and less soft light make a sharper galaxy. |
| Sandbox | 10⁴ to 10¹⁵ m | The mini-game: build your own planetary systems. |

## The guided tour

The button **Tour** in the time bar starts a film of about three minutes. It goes from the quark to
the galaxy in 17 stops. At each stop the camera moves slowly, a caption explains the picture, and a ruler at
the lower edge shows the size of the picture, from 10⁻¹⁵ metres to 10²² metres. The menus stay away while the
film runs.

![The guided tour](docs/tour.jpg)

| Key | Effect |
|---|---|
| Esc | Stop the film and bring the menus back |
| Left, Right | One stop back or forward |
| Space | Hold the film, or let it go on |

The option `--film` starts the tour at once, and `--stop N` starts it at stop N.

## Controls

| Input | Effect |
|---|---|
| Drag, wheel | Turn the camera, zoom |
| Click | Select an object |
| Space | Play or pause |
| `,` and `.` | Slower or faster |
| R, G, M | Show radiation, gravity, magnetic fields. In the solar system, M also shows the heliosphere: the bubble of the solar wind with the termination shock at 94 au and the heliopause at 121 au |
| T | Show the borders and the motion of the plates |
| P, L | Show paths, names |
| H, F1, F2, F11 | Hide the menu, help, the wiki, full screen on or off |
| Esc | End the year view of the Earth or the tool in use. If there is none, leave the full screen |
| Tour (button) | The guided film from the quark to the galaxy |

The time slider at the bottom goes to any time of the simulation. When a time is not calculated yet, the
program first calculates all steps up to it. To type an exact number, hold Ctrl and click on a slider.

![The heliosphere](docs/heliosphere.jpg)
*The bubble of the solar wind. Orange: the termination shock at 94.8 au. Blue: the heliopause at 121.4 au.
The gas between the stars comes from the left and gives the bubble a nose and a tail.*

No clock has an end. When the time comes near the end of the slider, the slider becomes longer and the
simulation runs on. The solar system does this with a window of 400 years that moves forward: the program
takes the state of the present date and calculates the next window, thus the date can pass the year 3000.
Only two clocks have a true end, because they show measurements: the plates of the Earth (1000 million
years) and the embryo of the worm (the measurement ends after 379 minutes; after that a model runs on).

## The built-in wiki

The key **F2** opens a wiki with 72 articles: how to use the game and the editor, what each scene shows,
the equations behind it, and where the data come from. The editor holds the same wiki in its panel
**Wiki**.

![The wiki](docs/wiki.jpg)
*The article about a scene, opened over the simulation. A word in blue is a link to another article.*

The articles are text files in the folder `wiki`, one file for each article. The head of a file names its
title, its section and a summary; the body uses a small part of Markdown with `[[links]]` to other
articles.

Each setting with a **(?)** is connected to an article: the popup shows a short text and the summary, and
one click opens the whole article. The information box of a scene holds a link to the article about that
scene.

A test group `wiki` reads all articles and fails when a link points to an article that does not exist.

## Change the solar system

The menu of the scene Universe has the part "Laws and masses". Change the strength of gravity or the mass of the
Sun: from this date on, all planets, moons, asteroids and comets move on new orbits. With less than half of the
gravity, most of them escape. You can also put an object from the Forge into orbit. A heavy object pulls the
planets out of their orbits. When bodies touch, the heavier one swallows the other one, and the menu shows a list
of these collisions. The button "Real solar system again" repairs everything.

## Planet formation

Planets need millions of years to grow. This scene shows the complete history of a system in about four minutes.

- **Speed.** The clock starts with 2 million years per minute and becomes faster with the age of the disc. The
  speed slider goes from 6 000 years to 6 billion years per minute, and the time slider goes up to 10 billion years.
- **Rocks.** A disc has more than 10¹⁴ rocks. Thus each group of pixels is a swarm, and the menu shows how many rocks
  one point is. The swarms become thinner when the planets eat the rocks.
- **Phases.** First, the rocks become small planets. Then heavy cores collect gas, and gas giants make gaps and
  spiral waves in the disc. The star blows the gas away. After this, the orbits cross, planets hit each other, and
  giants throw other planets out of the system.
- **Discs.** There are five start discs, for example a red dwarf star and a disc with a "hot Jupiter". The sliders
  change the rock, the gas, the star and more. The diagram compares the result with our solar system.
- **Two methods.** The usual one calculates the average growth, as research does for thousands of systems
  ("population synthesis"). The button "Single rocks" at the bottom of the menu selects the other one: it calculates
  the gravity between all rocks, but it makes only 50 years per second.

## Plate tectonics

Open Universe, select the Earth and press "Start the geological clock".

- **Past.** The published model of Müller and others (2022) moves the real plates for 1000 million years.
  The list "Go to a time" has the important moments, for example Pangaea.
- **Future.** For 250 million years, the program calculates the forces on each plate: old and heavy sea floor
  sinks and pulls the plate, ridges push it, and the mantle holds it back. Continents that hit each other make
  mountains. The button "Another future" selects a different start value.
- **Today.** The key T shows the plate borders of the data set PB2002 with their speeds. You can also see
  volcanoes and the earthquakes of the years 2004 to 2012.
- **Other planets.** Venus, Mars, Mercury and the Moon have one solid shell, because the forces are too weak.
  Give Mars more heat and more water, and its shell breaks into plates.

## The weather of the planets

Open Universe and go near to the Earth. When it fills about half of the height of the window, its clouds start to
move.

- **A model, not a film.** The light of the star warms the ground. Warm air rises, takes water from the sea with it,
  and makes cloud and rain. Two layers of air turn with the planet, and the difference between the equator and the
  poles makes the jet streams and the storms.
- **Like ink in water.** The model says where a cloud is and how much water it holds. The wind moves the cloud, pulls
  it into threads and folds it. The small shapes come from a photo of the satellites.
- **What you can see.** Fronts, lows, the rain belt near the equator, clear deserts, the monsoon, hurricanes over
  warm seas, and lightning on the night side.
- **Other planets.** Jupiter, Saturn, Uranus and Neptune have bands and jets, and Mars has thin cloud of ice. A planet
  from the Forge has weather when it has seas and clear air. Venus and Titan show only their haze.
- **What if?** The section "Weather" of the menu changes the light, the tilt of the axis, the water, the rotation and
  the thickness of the air. After a change, the model needs 3 to 5 seconds.

The model runs on its own thread, thus the picture does not wait for it. The article "The model of the weather" in the
wiki explains the equations.

## Snow and ice through the year

Open Universe, go near to the Earth and press "Europe" in the section "Snow and ice".

![One year from two sides](docs/seasons.jpg)
*January, April, July and October from two sides, without clouds. The short white line shows the axis of the Earth: in July
the north leans to the Sun.*

- **One year in 45 seconds.** In the autumn the snow comes over Canada and Siberia, and in the spring it goes back. The
  ice on the Arctic Ocean follows some weeks later. A chart shows both areas, and a click on it chooses a date.
- **Why there are seasons.** The axis of the Earth leans by 23.4 degrees and always points to the same stars. The distance
  to the Sun does little: the Earth is nearest to the Sun in January.
- **A model that starts with measurements.** The temperature and the sea ice of each month come from NOAA, the rain from
  rain gauges (GPCC), and its pattern in the mountains from CHELSA. An account of the snow for 24 heights says what
  falls, what melts and what goes into dry air. Lakes freeze by the law of Stefan.
- **What if?** Set the tilt of the axis to zero, and the seasons end. Make the Earth two degrees warmer, and the Arctic
  Ocean loses all its ice in September.

The article "Snow and ice through the year" in the wiki explains the equations and compares them with satellites and
weather stations.

## The flat Earth

Open the scene Planet Earth and press "Flat Earth". The Earth becomes a disc of rock with a wall of ice at its edge.
Something unknown holds it. Then press "Let gravity act".

![The fall of a flat Earth](docs/flat-earth.jpg)
*The disc and its wall of ice, the fall, the jets, and the ball of lava after five hours.*

- **Real laws, no film.** 36 000 pieces of rock and iron have their own gravity, pressure, shock waves and heat. Nothing
  in the program says that a planet is round.
- **The result.** The edge falls to the middle in about one hour. Jets of rock shoot out of both poles with 10 km/s. After
  five hours the Earth is a ball again, but a ball of lava.
- **Life on the disc.** The menu shows your weight, the slope of the ground near the edge and where the seas would run.

The article "The flat Earth and its fall" in the wiki explains the equations and the limits of the model.

## Evolution

Open the scene Evolution and turn the mouse wheel. One tall page leads from a landscape of today, down the roots of an
old oak, to the first cells, and from there through 4 billion years back to today.

![The start of the page with the tree of life](docs/evolution.jpg)
*The start of the page. The roots of the oak lead down to the first cells.*

- **304 life-forms.** Each one has its name, its age and what was new. The ages follow fossils and public studies.
- **Your own line.** Click on a life-form, or select "To you: the human" in the menu. The page shows the line back to the first cell.
- **What we do not know.** The end of the page explains theory and fact, the open questions, and how mutations work.

The article "Scene: Evolution" in the wiki explains how to read the page.

## Sandbox

1. Select a type of object on the page "Launch", for example a rocky planet, a star or a ring of debris.
2. Press the left mouse button in space, and pull. The arrow is the speed. The menu shows the momentum.
3. Look at the forecast line. The green circle is the speed for a circular orbit. Outside the red circle, the
   object escapes.
4. Release the button.

A short click without a pull gives the object a circular orbit.

| Input | Effect |
|---|---|
| Right mouse button | Turn the camera |
| Shift | Move the object up or down before its launch |
| N, Enter, Esc | Launch tool on or off, launch, cancel |
| C | The camera follows the selected object |
| Ctrl + Z, Delete | Undo, remove the selected object |

After the launch, physics decides. Objects pull each other, tides break moons that come too near, planets merge
or break, debris makes rings and new moons, stars that become too heavy explode, and two black holes send out
gravitational waves until they merge. The page "Systems" has 21 examples, such as TRAPPIST-1, the birth of the
Moon and the first measured merger of two black holes. The page "Missions" has 13 tasks with up to three stars.
In a mission you can only launch objects. The tools that change or remove an object are off.

The program saves your systems and results in the folder `saves`.

## The editor

`CosmosEditor.exe` opens the same spaces without the game. Use it to build a world, to run an experiment and to
read the numbers.

![The editor](docs/editor.jpg)

| Panel | What it does |
|---|---|
| World | The tree of the spaces and their objects. Click an object to select it. |
| Library | All 17 kinds of space, and the objects that the active space can hold |
| View | The picture. Left button selects, right button turns, wheel zooms. The selected object has three arrows for its place and one arrow for its speed. |
| Inspector | Every setting and every measurement of the space or of the object. The editor builds this panel from `describe()`, thus a new space needs no menu code. |
| Time line | The clock of the space, and the list of the changes. Move the clock to a time, change a setting: the change belongs to this time. After a new start, the simulation repeats it. |
| Charts | The measurements over the time. The button writes them as a CSV file. |
| Console | What the editor did, with the time |

| Key | Effect |
|---|---|
| Space, N | Play or pause, one step |
| Ctrl+R | Back to the start |
| F | Show the selected object |
| Ctrl+S, Ctrl+O | Save, open |
| Ctrl+Z, Ctrl+Y | Undo, redo |
| Ctrl+D, Delete | Copy the object, remove the selection |
| Ctrl+K | Find a command |
| F1, F2, F5 | Keys and mouse, the wiki, read the shaders again |

A world is a JSON file in `Documents\Quantum Cosmos`. It holds the kind of each space, its settings, its
objects and its changes in the time, thus a file is small and a person can read it:

```json
{ "format": "quantum-cosmos-world", "version": 1,
  "spaces": [ { "id": 1, "type": "gravity", "name": "My system",
                "values": { "gravity": 1, "relativity": true },
                "objects": [ { "id": 1, "type": "star", "name": "Star",
                               "values": { "mass": 1, "place": [0,0,0], "speed": [0,0,0] } } ],
                "changes": [ { "time": 3.15e7, "object": 1, "item": "mass", "value": 0.5 } ] } ],
  "active": 1 }
```

## Tests

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Test
```

This starts 54 groups with more than 1000 checks of the physics and of the game rules. They compare the results
with measured values, published papers or exact solutions. Some of them:

| Check | Result | Reference |
|---|---|---|
| Position of the Earth at test dates from 1950 to 2100, largest error | 21 km | JPL ephemeris |
| Position of Neptune, largest error | 533 km | JPL ephemeris |
| Orbit of Mercury: extra turn from general relativity | 42.98″ in 100 years | 42.98″ |
| Apophis on 13 April 2029, nearest distance to the Earth | 38 011.9 km | JPL: 38 011.3 km |
| Lifetime of the 2p state of hydrogen | 1.595 ns | 1.596 ns |
| Energy of the fusion D + T | 17.589 MeV | 17.59 MeV |
| Largest mass of a white dwarf | 1.436 Suns | 1.44 Suns |
| Ten cities, moved back up to 900 million years | 0.08 km largest error | GPlates service |
| Speeds of the plates of today, from the fitted forces | correlation 0.95 | PB2002 |
| Binary pulsar of Hulse and Taylor: turn of the orbit | 4.231° each year | 4.227° |
| Collisions: mass of the largest piece, mean difference | 0.18 of the total mass | 40 published simulations |
| Rocks in the gas of a disc: speed to the star | 5 % largest error | 144 single orbits |
| Growth of a planet to 0.0048 Earth masses at 5 au | 1.03 million years | 1.09 million years (Ida & Lin 2004) |
| Planets that remain after the giant impacts | 4.2 | 3.1 ± 0.6 (Kokubo & Genda 2010) |
| Protein G folds from an open chain: contacts that exist | 0.95 | 1.0 in the measured structure |
| Its distance from the measured structure after folding | 0.11 nm | 0.0 nm |
| Haemoglobin builds itself from four parts in water | 100 ns | all bonds exist |
| Virus shell: parts in the largest group | 60 of 60 | 60 (PDB 2BUK) |
| Doubling time of the cell JCVI-syn3A | 107 min | 105 min (Thornburg 2022) |
| Cells without arrows: neighbours of each cell | 11.3 | about 12 in a dense packing |
| Cells with arrows: part of the cells on the surface | 0.96 | 1.0 (a hollow ball) |
| Worm embryo: cells at the end of the measurement | 592 | 592 tracks |
| Rain on the Earth, mean of the planet, January and July | 2.7 and 2.4 mm in one day | 2.7 mm |
| Part of the Earth under cloud, as a satellite counts it | 0.62 and 0.62 | 0.67 |
| Snow on the land of the north, January and July | 45.0 and 2.3 million km² | 46.9 and 3.7 (Rutgers Global Snow Lab) |
| Snow line in the Alps, January and July | 810 and 2620 m | 730 and 2690 m (Hüsler 2014, Matiu 2021) |
| Days on which 20 lakes freeze and open, mean error | 14 and 15 days | published dates |
| Termination shock of the solar wind | 94.8 au | 94 au (Voyager 1, 2004) |
| Heliopause, the border of the bubble | 121.4 au | 121.6 au (Voyager 1, 2012) |

A robot can test the complete program. It presses the buttons, solves missions, reads the values in the menu
and measures the brightness of the picture. This needs a graphics card, and the three scripts of the snow also need the
map pack:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Robot
```

The files in `tests/robot` are the lists of its steps. `engine/platform/robot.h` explains the commands.

## Command line

The program is `QuantumCosmos.exe` in the build folder.

| Option | Effect |
|---|---|
| `--scene NAME` | Start in a scene: nucleus, atom, wave, molecules, proteins, life, cell, tissue, worm, evolution, forge, formation, universe, blackhole, galaxies, sandbox |
| `--preset N` | Start with experiment or system number N |
| `--focus NAME` | Look at an object, for example Saturn |
| `--time T`, `--rate R`, `--simulate S` | Set the time and the speed, or calculate S seconds before the first picture |
| `--dist D`, `--yaw A`, `--pitch A` | Set the camera |
| `--overlay LETTERS` | r radiation, g gravity, m magnetic, t plates, c plate colours, f age of the sea floor |
| `--shot FILE.png`, `--size WxH`, `--no-ui` | Save a picture without a window |
| `--film`, `--stop N` | Start the guided tour, at stop N (0 to 15) |
| `--play FILE` | A robot does the steps in the file |
| `--saves FOLDER` | Use a different folder for saved systems |
| `--scale S` | Size of the menus, for example 1.5. Without this option, the program uses the display scale of Windows |
| `--quality N` | Hold one quality level, from 0 (least work) to 4. Without this option, the program chooses |

## What is simplified

- **The scales are separate simulations.** One simulation of all particles in a planet is not possible: it has
  10⁵⁰ atoms. The scenes give their results to each other, for example the composition of a planet.
- **The heliosphere is a pressure balance**, not a flow calculation. The wind of the Sun (5 protons for each
  cm³ at 1 au, 440 km/s) pushes until the gas between the stars (0.18 pPa) stops it. The shape is a
  paraboloid with the Sun in its focus. For another star, the program scales the wind with its light
  (L = M³·⁵). Young stars lose much more mass; the model does not know this.
- **A long clock loses detail.** The cell keeps a fixed number of samples: after a long run, one sample
  stands for more minutes. The solar system keeps a window of 400 years; older dates leave the memory.
- **Nucleons move as classical particles** with a measured force law. The products of decays come from the
  table of measured masses. The sizes of nuclei are fitted.
- **Molecules use classical reactive dynamics**, not a quantum calculation for each electron.
- **Life means the first steps only**: membranes, protocells and genomes that evolve.
- **Proteins use the Go model** (Clementi and others 2000): one ball for each amino acid, and two balls attract
  each other only if they touch in the measured structure. The model finds the correct way to the measured shape,
  but it cannot say which shape a new chain gets. The ribosome adds one amino acid each 1.2 units of the model,
  not with the real speed. The large machines move as rigid parts with Brownian motion. Their bonds are soft
  wells with the measured geometry, thus the parts find their places in 100 nanoseconds instead of minutes.
- **The living cell has two clocks**: the balance equations of the whole cell in minutes, and the crowd of
  40 000 to 90 000 molecules in microseconds. The two do not react on each other. The numbers of the molecules,
  the speed of the ribosomes and the copy of the DNA come from measurements of JCVI-syn3A.
- **Tissues use the model of Nissen and others (2018)**: a cell is a point with two arrows, and three numbers
  give the strength of its rules. There is no fluid, no cell wall and no gene in this model. The shapes are
  correct, the times are not: the program shows one division in some seconds.
- **The worm embryo is a measurement**, not a simulation. The program reads the measured path of each of the
  1332 cells. After the end of the measurement (379 minutes), the body of the worm is a simple model of the
  real shape.
- **Asteroids, comets and moons** move on two-body orbits. Only Halley's comet has a separate orbit for each of
  its five passages from 1835 to 2134. The Sun, the planets, the Moon, the large asteroids and Apophis use the
  full N-body calculation. After 2029 the path of Apophis is not accurate. A planet from the Forge thus does not
  pull the small asteroids, comets and moons.
- **Black holes do not rotate** in the scene "Black hole".
- **Galaxies** have no gas pressure and make no new stars.
- **Planet formation** uses average values for the rocks. Random numbers decide when planets meet and what
  happens then, thus each result is one possible system. Compared with published N-body simulations, the giant
  impacts leave about one planet more, and the largest rocky planet is 30 % lighter. The loss of the gas, the heat
  of young planets and the time between collisions of rocks are rough estimates. The picture shows the orbits much
  slower, the star, the planets and the rocks larger, and the gas more transparent than in reality. The method
  "Single rocks" uses a larger collision size, otherwise it needs too much time.
- **Plates are rigid.** The future is one possible result, not a prediction. The strengths of the forces
  are fitted to the speeds of today. The climate, the ice and the sea level of the past are approximate.
- **The weather is not a forecast.** The climate, the seasons and the kinds of storms agree with measurements, but a
  storm of the model never existed at that date. One cell of the model is about 300 km wide. The smaller eddies of
  the air appear at random places, and a photo of the satellites gives the smaller shapes of the clouds.
- **The snow shows the mean year** of 1981 to 2010, and never a real day. Today the Arctic has less ice. The highest
  mountains of Asia have too little snow in spring, and the dry Andes have too much. Glaciers and ice
  sheets do not grow or shrink.
- **Collisions in the sandbox** use formulas that fit published simulations. Each piece of debris stands for
  many small ones. New moons get 0.5 to 0.8 of the published mass. Two white dwarfs hit each other directly,
  not after a long spiral. The time until the gas of a broken star falls into a black hole is an estimate. No
  object can be faster than 99 % of the speed of light.
- **Pictures**: mountains are 1.7 to 4 times too high so that you can see them. In the sandbox, small objects
  are drawn larger, fast rotations are drawn slower, and gravitational waves move slower than light. The discs
  of small black holes send out X-rays, but the picture shows visible colours. Some areas of moons have no
  photograph. Their colours are painted.

## Source code

The code has three layers. A layer uses only the layers above it in this table.

| Folder | Library | Content |
|---|---|---|
| `engine/core` | `qc_physics` | Numbers, random numbers, files, JSON, threads. No graphics. |
| `engine/physics` | `qc_physics` | The physics of all scales: orbits, quantum states, nuclei, chemistry, proteins, cells, tissues, planets, stars. No graphics, thus the tests need no window. |
| `engine/render` | `qc_engine` | OpenGL: shaders, textures, bloom, shadows, tone mapping, ribbons, crowds of molecules, soft cells |
| `engine/platform` | `qc_engine` | Window, input, the test robot |
| `engine/ui` | `qc_engine` | The controls: theme, widgets and the inspector that builds a menu from `describe()` |
| `engine/world` | `qc_engine` | `Space`: one simulation with its own clock, its own camera and its own settings. `World` holds the spaces of a file. |
| `engine/spaces` | `qc_engine` | The 17 kinds of space: nucleus, atom, wave, molecules, proteins, membrane, cell, tissue, worm, evolution, gravity, rocks, disc, forge, blackhole, galaxies, universe |
| `game` | `QuantumCosmos` | The game: the scenes, the top bar, the missions, the story and the guided tour (`game/tour.h`) |
| `editor` | `CosmosEditor` | The editor: panels, 3D view with handles, time line, charts |
| `shaders` | | GLSL. F5 loads them again while the program runs. |
| `wiki` | | The articles of the built-in wiki: one text file for each article |
| `web` | `quantumcosmos` (page) | The browser version: one file with a WebGL2 renderer for the solar system, and the page around it |
| `tests` | | `tests.cpp` for the physics, `robot/` for the complete program |
| `tools` | | `fetch_data.py` downloads the public data, `fetch-climate.ps1` and `fetch-seasons.ps1` build the climate and the seasons of the Earth, `maptool.cpp` converts maps, `package.ps1` builds a release, `build-web.ps1` builds the browser version |

Good files to start with: `engine/physics/orbit.h` (gravity), `engine/physics/tdse.h` (Schrödinger equation),
`engine/physics/sandbox.h` (collisions, tides), `engine/physics/tissue.h` (how cells build an embryo),
`engine/world/space.h` (what a space must do) and `shaders/planet.frag` (light on a planet).

### Make your own space

A space is one class. It gives its name, its size, its settings and its picture. The game and the editor need
no code for it: the inspector builds the complete menu from `describe()`.

```cpp
class MySpace : public Space {           // engine/world/space.h
public:
    explicit MySpace(Engine &e) : Space(e) {}
    const char *name() const override { return "My space"; }
    double metre() const override { return 1e-9; }     // one unit of the space in metres
    void start() override { ... }                      // build the first state from plan.values
    void update(double dt) override { ... }            // one frame of the simulation
    void draw(const View &v) override { ... }          // the picture
    void describe(Properties &p) override {            // the menu, the file and the editor
        p.number("heat", "Temperature", temperature, {.unit = "K", .least = 1, .most = 1000});
        p.measure("energy", "Energy", [this] { return energy; }, {.unit = "J"});
    }
};
```

Add one line to `spaceTypes()` in `engine/world/world.cpp`, and the space is in the library of the editor, in
the menu "New world" and in the file format.

## Data and licences

The source code is under the **MIT licence**: see [LICENSE](LICENSE). This covers the programs, the shaders
and the tools, but not the data. Each set of data keeps the licence of its source. Ten of them have a
licence with conditions: the star catalogue (CC BY-SA 4.0), the plates of today (ODC-By), and with CC BY 4.0
the planet maps, the photo of the clouds, the map of the lakes, the rain of GPCC, the plates of the last 1000
million years, and the paths and the names of the cells of the worm. Of the 288 drawings of life-forms from PhyloPic,
66 are CC BY 4.0 or CC BY 3.0, and `data/evolution/pictures.txt` names the author of each one. Name the source and
the licence when you use them, and say what you changed. A changed star catalogue must also keep its licence.

The texts of the licences: [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/),
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/),
[CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) and
[ODC-By 1.0](https://opendatacommons.org/licenses/by/1-0/). The planet maps in `assets/textures` are not
changed. The files in `data` from sources with these licences are changed: the tools made them smaller, chose a
part of them, or mixed them with other data. `data/stars.bin` and `data/star_names.csv` are a changed part of
the HYG database, thus they are also under CC BY-SA 4.0.

| Data | Source | Licence |
|---|---|---|
| Positions of planets and moons | JPL Horizons (DE441) | Public |
| 17 241 asteroids, 22 comets | JPL Small-Body Database | Public |
| 109 400 stars | [HYG database v4.1](https://www.astronexus.com/projects/hyg), The Astronomy Nexus (astronexus) | CC BY-SA 4.0 |
| Elements | PubChem | Public |
| 3 558 nuclides | IAEA, AME2020 | Public, name the source |
| Planet maps | [Solar System Scope](https://www.solarsystemscope.com/textures/) (INOVE) | CC BY 4.0 |
| Photo of the clouds of the Earth, `data/earth_clouds.jpg`: a smaller copy of the planet map | Solar System Scope (INOVE) | CC BY 4.0 |
| Heights and moon maps | NASA, USGS, NOAA ETOPO1. Details: [assets/textures/README.md](assets/textures/README.md) | Public domain |
| Plates of the last 1000 million years | Müller and others 2022, [doi 10.5281/zenodo.13636799](https://doi.org/10.5281/zenodo.13636799), and the GPlates Web Service | CC BY 4.0 |
| Plates of today | PB2002, Bird 2003, digital version of H. Ahlenius | ODC-By |
| Earthquakes, volcanoes | USGS, NOAA NCEI | Public domain |
| Sea temperature and rainfall of the Earth, by month | NOAA PSL, OISST v2 and GPCP v2.3, 1981-2010 mean | Public domain |
| Air temperature over land and sea ice of the Earth, by month | NOAA PSL, [GHCN_CAMS](https://psl.noaa.gov/data/gridded/data.ghcncams.html), 1981-2010 mean, and [OISST v2](https://psl.noaa.gov/data/gridded/data.noaa.oisst.v2.html), 1982-2010 mean | Public domain |
| Rain and snow over land, by month | Deutscher Wetterdienst (DWD), GPCC Precipitation Climatology 2022, 1981-2010, Rustemeier, Hänsel, Finger, Schneider and Ziese 2022, [doi 10.5676/DWD_GPCC/CLIM_M_V2022_100](https://doi.org/10.5676/DWD_GPCC/CLIM_M_V2022_100) | CC BY 4.0 |
| Pattern of the rain in the mountains, and humidity, by month | [CHELSA V2.1](https://www.chelsa-climate.org), 1981-2010, Karger and others 2017 | CC0 |
| Glaciers and ice shelves | [Natural Earth](https://www.naturalearthdata.com) | Public domain |
| Lakes, in `data/earth_glaciers.png`: made from the planet map | Solar System Scope (INOVE) | CC BY 4.0 |
| Ground of the Earth without snow, `data/earth_ground.jpg`: made from 12 monthly pictures. The planet map of Solar System Scope (CC BY 4.0) chose the places | NASA Earth Observatory, [Blue Marble Next Generation](https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation) (Reto Stöckli) | Public domain |
| Ice on the sea, `data/earth_ice.jpg`: a satellite picture from 21 April 2016 | [NASA Worldview](https://worldview.earthdata.nasa.gov), Global Imagery Browse Services (GIBS), part of ESDIS | Public domain |
| 29 molecules and machines (proteins, DNA, RNA, virus) | RCSB Protein Data Bank | CC0 |
| Genome of the cell JCVI-syn3A (CP016816.2) | GenBank, NCBI | Public domain |
| Paths of the 1332 cells of the worm embryo | Christensen, Moyle, Shroff and Hirsch 2022, for Moyle and others 2021, [Zenodo 6460375](https://zenodo.org/records/6460375) | CC BY 4.0 |
| Names and work of the cells of the worm | WormBase anatomy (WBbt) | CC BY 4.0 |
| 288 outlines of life-forms, `data/evolution/pictures`: made smaller, and the program paints them | [PhyloPic](https://www.phylopic.org). [pictures.txt](data/evolution/pictures.txt) names the author and the licence of each one | 222 CC0 or public domain, 36 [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), 30 [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/) |
| Names and ages of the geological periods | International Commission on Stratigraphy, [International Chronostratigraphic Chart v2024/12](https://stratigraphy.org/chart) | Facts, with the source |

Libraries: [GLFW](https://www.glfw.org) (zlib), [GLM](https://github.com/g-truc/glm) (MIT),
[Dear ImGui](https://github.com/ocornut/imgui) (MIT), [stb](https://github.com/nothings/stb) (public domain or
MIT) and the OpenGL header of Khronos (MIT). The texts of these licences are in
[third_party/LICENCES.txt](third_party/LICENCES.txt), and each package holds them.

The comments in `engine/physics` name the papers for each formula.
