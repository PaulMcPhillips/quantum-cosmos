title: The model of the weather
section: Maths
order: 22
summary: How the light of a star makes wind, storms, rain and cloud on the planets of this program.
see: scene-universe, maths-snow, data-sources, maths-plates, quality
tags: weather, cloud, rain, storm, hurricane, typhoon, monsoon, lightning, air, climate, ink, eddy, satellite

The light of the star, the rotation of the planet, its ground and its water go into the model. Wind, storms,
rain and cloud come out. The result is typical weather for the date. It is not the real weather of that day.

Three parts make the clouds, and each part has one job:

1. **The model of the air** says where a cloud is and how much water it holds.
2. **The wind** moves the cloud, pulls it into threads and folds it, like white ink in clear water.
3. **A photo of the satellites** gives the small shapes, which no model can calculate beside a game.

## When the weather appears

You cannot see a storm that is only some pixels wide. Therefore the model starts when the radius of the
planet on the screen reaches 150 pixels. For the Earth, it first calculates 17 days of weather. This takes 3
to 5 seconds. Some planets need two to three times as long: those with seas and a radius below 4200 km, dry ones
below 3390 km, and all that turn in less than 9 hours. From 190 to 300 pixels, the cloud of the model becomes
visible and replaces the still picture. **Clouds and haze** must be on. The plate tectonics of the planet and the
year view of the snow must be off.

| Planet | Model | What you see |
|---|---|---|
| Earth | air, ground and water | storms, fronts, hurricanes and lightning |
| Mars | air, ground and very little water | fast wind, a few thin clouds, almost no rain |
| Your own worlds with seas and clear air | air, ground and water | their own climate and storms |
| Jupiter, Saturn, Uranus, Neptune | one layer of gas | whirls between the bands |
| Venus, Titan | no model | thick haze, which hides everything below it |
| Pluto | no model | its thin air holds no cloud |

## The climate

The **climate** is the mean weather of a place. It starts with a balance of heat:

```
C dT/dt = light (1 - albedo) - (A + B T) + E laplace(T)
```

T is the temperature of the ground or the sea, and C is the heat that it stores for each kelvin. The
**albedo** is the part of the light that goes straight back to space. A + B T is the heat that the planet
sends to space. The last part is the heat that air and sea carry from warm places to cold places, and E says
how easily. laplace(T) is above zero where a place is colder than the places around it.

One kelvin (K) is as large as one degree Celsius (C), and water freezes at 273 K. The measured mean
temperature of a real planet goes into the formula. For the Earth this is 288 K, with 45 K between the
equator and the poles. The formula says how the light, the tilt and the season change these numbers:

- **Distance.** The light becomes weaker with the square of the distance to the star. One per cent more light
  makes the Earth 1.2 K warmer. On the orbit of Mars, the Earth would have a mean of 204 K and freeze.
- **Tilt.** The axis of the Earth leans by 23.4 degrees, and this makes the seasons. Above a tilt of about 55
  degrees, the poles get more light in a year than the equator.
- **Season.** The sea stores 20 times more heat than the land. The formula makes the land at 50 degrees north
  42 K warmer in summer than in winter, but the sea only 4.5 K.
- **Ice.** Ice that stays all year sends light back. It makes the ground up to 10 K colder.

For the Earth, the model also reads two measurements for each month: the temperature of the sea and the rain
([[data-sources]]). It uses the rain only to know how wet the soil is. Other worlds use formulas for both.

## Two layers of air

The model has an upper and a lower layer, each with half of the air. Two is the smallest number of layers in
which a difference in temperature can make storms. The map has 128 x 64 cells, and each cell has one wind in
each layer. At the equator of the Earth, a cell is about 310 km wide. One step is half an hour of weather.
The file `engine/physics/atmosphere.h` has the full equations. These are their main parts:

```
spin above   dz1/dt + v1.grad(z1 + f) = -(f + z1) D
spin below   dz2/dt + v2.grad(z2 + f) = +(f + z2) D - friction
spreading    dD/dt = f (z1 - z2) / 2 - G laplace(T)
temperature  dT/dt + v.grad(T) = -S D + heating
```

- v is the wind, and the part with grad is what it brings from other places.
- z is the **spin**: how fast the air turns round a point.
- f is the turn of the planet below the air: zero at the equator and largest at the poles.
- D is the spreading of the upper layer. Where D is above zero, the lower air flows together and rises.
- T is the temperature in the middle of the air. G turns a difference in T into a difference in pressure.
- S is the cooling of air that rises.

A column of warm air is taller than a column of cold air. Thus the upper air flows to the cold side. The turn
of the planet bends this flow until it goes along the border between warm and cold air. This fast wind is the
**jet stream**.

A **low** is a large whirl in the lower layer. North of the equator it turns against the clock. Its air flows
together, rises and becomes colder. A **high** turns the other way, and its air sinks and becomes warmer.

## Water, rain and cloud

**Vapour** is water as a gas. Each kelvin more lets the air hold about 7 % more vapour. The water has a finer
map than the wind: 512 x 256 cells, or 256 x 128 at the two lowest levels of [[quality]].

1. **Evaporation.** The wind takes water from the sea and from wet soil. A warm sea, dry air and a fast wind
   give more. The light sets a limit: on the Earth, a mean of 3 mm in one day over the whole planet.
2. **Wide rain.** In a low and at a front, air rises over a large area. It cools and can hold less vapour.
   Rain starts when the air is 80 % full, or 70 % where it rises fast. On the Earth, each millimetre of rain
   warms the air above by 0.24 K. This heat makes the storm stronger.
3. **Mountains.** The column of air above a mountain is shorter and holds less vapour. Therefore rain falls
   on the side that faces the wind, and the land behind it stays dry.
4. **Tall clouds.** Over warm land or a warm sea, single columns of air rise fast and make thunderstorms.
   These are smaller than a cell. The model calculates how much rain they bring. A random pattern, which
   moves with the wind, says where their large groups stand. The rest falls as single showers.

**High cloud** is the ice that rain clouds leave high up. The upper wind pulls it into long veils. In the
tropics a thick cloud of ice ends soon, because its crystals grow large and fall. **Low cloud** is made of
drops. It stands where the air is nearly full of vapour. A second kind lies over a cold sea, below warm air
that sinks. This warm air works like a lid. Where it is much warmer than the sea, the low cloud grows together
to one closed sheet, for example west of Peru and Namibia. In other places, air that sinks dries the cloud.
Therefore about half of the sky is clear in the model. On the real Earth it is 37 %.

## Lows, fronts and the monsoon

The middle latitudes lie between the warm tropics and the cold poles, below the jet stream. When the
difference in temperature is strong, the jet becomes unstable. In theory (Eady 1949), a small wave in the jet
of the Earth doubles in about one day. The wave grows into a low. The low pulls warm air toward the pole and
cold air toward the equator. A **front** is the narrow border between the two. The program has no rule for the
place of a low or the shape of a front.

In summer the land becomes warmer than the sea. Air rises above the land, and wet air comes in from the sea.
This wind and its rain are the **monsoon**. In the model, the lower wind over the south of India blows from
the east at 3 m/s in January. In July it blows from the sea in the west at 1 to 2 m/s. The rain of the tropics
moves about 10 degrees north from January to July.

## Hurricanes and lightning

A **hurricane** lives from the heat of a warm sea. Its calm middle, the eye, is smaller than a cell. Therefore
the model carries each hurricane as an object with a place, a wind and a size.

- **Birth.** Chance decides where and when, but only over a sea of at least 26.5 degrees C, from 5 to 35
  degrees of latitude. Wet air and spin near the ground help.
- **Life.** The wind can grow to 48 m/s over a sea of 26.5 degrees C, and to 62 m/s over 29 degrees C.
  A large difference between the upper wind and the lower wind makes the storm weaker.
- **End.** Land slows a wind of 50 m/s to 19 m/s in 18 hours. A sea below about 22 degrees C feeds nothing. The
  storm then loses up to 5 % of its wind in each hour, thus it is weak after a day.

The fastest wind blows near the sea. The white **shield** of cloud lies about ten kilometres higher, and it turns
much slower. Near the eye it turns nearly like a wheel. Farther out it turns slower and slower:

```
wind of the shield = turn r / (1 + (r / r0)^2)
```

r is the distance from the eye. In a storm with a wind of 60 m/s, the middle of the shield needs 14 hours for one
turn. A part of the air also streams outward, thus the arms open outward. The shield travels with its storm. It is
closed and smooth in the middle, and it breaks into single clouds at its edge. A strong storm throws some clouds out
beyond this edge. A young storm has no shield yet: it is a group of thunderstorms, and they grow together later.

Lightning follows the rain of the tall clouds and the energy of the air that rises. A cloud over the sea makes
ten times fewer flashes than one over land. You see them on the night side, but not at the level Lowest.

## Why a cloud looks like ink in water

Put a drop of white ink into clear water, and stir the water once. The water turns in eddies, large ones and small
ones. They pull the drop into a thread, fold the thread and roll it up. The air does the same with a cloud.

The model above cannot show this. Its cells of air are 310 km wide, and an eddy needs several cells. Two more parts
add what is missing. The file `engine/physics/ink.h` explains them.

**The small eddies.** Their radius is 620 to 240 km on the Earth. One field, psi, holds all of them: a hill in
psi turns one way, and a hollow turns the other way. The wind of the eddies is

```
u = -d(psi)/dy        v = d(psi)/dx
```

u is the wind to the east, and v is the wind to the north. Such a wind never flows together and never spreads out, as
in water. The large wind carries the eddies along. They fade in 20 hours, and new ones appear at
random places. In the storms of the middle latitudes they turn faster.

**The way back.** The program does not move the ink itself. It moves the answer to a question: where did this air stand
some hours ago? Each cell of a map M holds this old place. The wind moves the map like every other field:

```
M(x)  <-  M(x - wind dt)
```

One map is smooth. Therefore a new map starts each ten hours, and the program follows the last two maps, one after the
other. Together they have folds that are finer than a cell. This is the characteristic mapping method (Mercier, Yin
and Nave 2020).

## The small shapes of the clouds

One cell of water is 80 km wide. A real field of cloud holds heaps of 5 to 40 km, rows and thin bands. The satellites
have photographed them. From one photo of all clouds of the Earth ([[data-sources]]), the program calculates how the
water is shared out inside a field of cloud:

```
share = water at a place / mean water of the places round it
```

The places round it reach about 700 km far. The share is large in the middle of a heap and zero in a gap. Its mean is
1, thus the photo adds shapes but no water. The graphics card then makes the cloud:

```
depth of the cloud = water of the model x share at the old place of the air
```

- **Old shapes go.** After about 15 hours the wind has pulled the shapes into very thin threads. A real cloud does not
  live that long. Therefore each place changes over to the younger map at some time, and a new cloud grows there.
- **Thick cloud closes.** A thick field of cloud has fewer gaps than a thin one. A group of showers keeps its gaps.
- **When the camera is near**, noise adds single heaps that are about 10 to 1 km wide. This needs the level
  High.
- **No twins.** Somebody retouched the photo, and a few clouds stand in it two or three times. The program leaves out
  the copies that the eye would find.

## The bands of the giant planets

The coloured bands come from the planet maps ([[data-sources]]). The model adds only what moves: the whirls. It
cannot make a band brighter or darker. A large planet that turns fast has many bands of wind. Jupiter gets 16
in the model, Saturn 8, Uranus 6 and Neptune 6. Where the wind changes too sharply between two bands, whirls
grow.

## From cloud to light

The **optical depth** tau says how thick a cloud is for light. A drop does not swallow the light, it only
turns it to a new direction. The cloud sends this part back:

```
albedo = (1 - g) tau / ((1 - g) tau + 2 mu)
```

g says how strongly a drop throws light forward: 0.85 for drops, 0.78 for ice. mu is the cosine of the angle
between the Sun and the point overhead. For drops with the Sun overhead, depth 2 sends back 13 % of the light,
depth 15 sends back 53 %, and depth 150 sends back 92 %. Thus only a very thick cloud looks white.

Cloud that is thinner than a depth of 0.3 goes away. Thus the sky between two heaps is clear.

## How the program stays fast

- Each planet has its own thread. One step takes 0.01 to 0.03 seconds, and about 0.08 seconds for a small
  planet or one that turns fast. The game never waits for it.
- The thread keeps one picture ready ahead. The screen mixes the pictures before and after this moment.
- One real second normally shows 15 minutes to 8 hours of weather. When the clock of the game stands still,
  the cloud goes on with 15 minutes in each second.
- The graphics card follows the way back only for the pixels that it draws.
- The lower levels of [[quality]] have a coarser map of the water and fewer small shapes.

## The Earth in numbers

The test `earth` runs 12 days in January and 12 days in July. Where a row has two numbers, the first is
January and the second is July. The brightness of a cloud goes from 0 (nothing) to 1 (white). "Clear sky"
means a brightness below 0.1. "Set once" means that a factor in the model was chosen to reach the measured
number. The rules for rain and cloud also hold numbers that were set once for the Earth.

| What | Model | Measured |
|---|---|---|
| Mean temperature of ground and sea | 286 and 289 K | 285 to 289 K |
| Mean rain in one day | 2.7 and 2.4 mm | 2.7 mm |
| Rain of India in one day | 0.6 and 4.6 mm | 0.5 and 9.8 mm |
| Rain of North Australia in one day | 11.4 and 0.1 mm | 8.9 and 0.2 mm |
| Vapour above each square metre | 26 and 28 kg | 25 kg |
| Fastest wind of the jet stream | 66 and 46 m/s | 40 to 80 m/s |
| Lows of the middle latitudes | 14 and 11 | 5 to 20 |
| Part of the planet with clear sky | 52 and 53 % | 37 % |
| Mean brightness of the cloud | 0.11 and 0.10 | 0.21 |
| Hurricanes in one year | 61 and 108 (mean 85), set once | 85 |
| Flashes of lightning in one minute | 5000 and 3000, set once | 2640 |

## What the model leaves out

- A thunderstorm and the eye of a hurricane are smaller than a cell. Thus thunderstorms and hurricanes follow
  rules and chance, not the equations.
- The middle latitudes are too dry, most of all in July.
- The wind of the monsoon is too weak, and India gets only half of its rain.
- The mean cloud is too dark, and too much of the sky is clear.
- The small shapes come from one photo, and the small eddies appear at random places. How strong these eddies are was
  set by eye, beside pictures of the satellites.
- Measurements of the temperature and the rain go into the model of the Earth. Thus its mean temperature and
  the rain over its land are not independent results.
- The sea and the ground do not answer to the weather. All water that falls counts as rain. The snow on the ground has
  its own model, which shows the mean year: see [[maths-snow]].
- Only the Earth has its real mountains and coasts in the model. The ground of Mars is invented.
- The mean wind of a band on a giant planet is at most 150 m/s. The real winds of Saturn, Uranus and Neptune
  are faster.

## The publications

- **Climate:** Budyko 1969; North 1975; North, Cahalan and Coakley 1981.
- **Wind:** Eady 1949; Hide 1969; Rhines 1975; Held and Suarez 1978 (the equations of the two layers); Gill 1980;
  Suarez and Duffy 1992.
- **Hurricanes:** DeMaria and Kaplan 1994; Kaplan and DeMaria 1995; Emanuel and Nolan 2004; DeMaria 2009.
- **Rain and lightning:** Kessler 1969; Betts and Miller 1986; Christian and others 2003; Romps and others 2014.
- **Cloud and light:** Henyey and Greenstein 1941; Klein and Hartmann 1993; Cahalan and others 1994.
- **Eddies and small shapes:** Nastrom and Gage 1985; Perlin 1985; Sigg and Hadwiger 2005; Mercier, Yin and Nave 2020.

> Go near the Earth until it fills the window. Set **Sunlight** to 0.50 under **Weather**. Most cloud goes away, and
> after some seconds the whole Earth is white.
