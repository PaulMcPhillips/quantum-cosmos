title: The model of the weather
section: Maths
order: 22
summary: How the light of a star makes wind, storms, rain and cloud on the planets of this program.
see: scene-universe, data-sources, maths-plates, quality
tags: weather, cloud, rain, storm, hurricane, monsoon, lightning, air, climate

The light of the star, the rotation of the planet, its ground and its water go into the model. Wind, storms,
rain and cloud come out. The result is typical weather for the date. It is not the real weather of that day.

## When the weather appears

You cannot see a storm that is only some pixels wide. Therefore the model starts when the radius of the
planet on the screen reaches 150 pixels. For the Earth, it first calculates 17 days of weather. This takes 3
to 5 seconds. From 190 to 300 pixels, the cloud of the model becomes visible and replaces the still picture.
**Clouds and haze** must be on, and the plate tectonics of the planet must be off.

| Planet | Model | What you see |
|---|---|---|
| Earth | air, ground and water | storms, fronts, hurricanes and lightning |
| Mars | air, ground and very little water | fast wind, a few thin clouds, almost no rain |
| Pluto | air and ground | no cloud, because the model gives it no water |
| Your own worlds with seas and clear air | air, ground and water | their own climate and storms |
| Jupiter, Saturn, Uranus, Neptune | one layer of gas | whirls between the bands |
| Venus, Titan | no model | thick haze, which hides everything below it |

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
  47 K warmer in summer than in winter, but the sea only 4.5 K.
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
Therefore about half of the sky of the Earth is clear.

## Lows, fronts and the monsoon

The middle latitudes lie between the warm tropics and the cold poles, below the jet stream. When the
difference in temperature is strong, the jet becomes unstable. In theory (Eady 1949), a small wave in the jet
of the Earth doubles in about one day. The wave grows into a low. The low pulls warm air toward the pole and
cold air toward the equator. A **front** is the narrow border between the two. The program has no rule for the
place of a low or the shape of a front.

In summer the land becomes warmer than the sea. Air rises above the land, and wet air comes in from the sea.
This wind and its rain are the **monsoon**. In the model, the lower wind over the south of India blows from
the east at 3 m/s in January. In July it blows from the sea in the west at 1 m/s. The rain of the tropics
moves 9 degrees north from January to July.

## Hurricanes and lightning

A **hurricane** lives from the heat of a warm sea. Its calm middle, the eye, is smaller than a cell. Therefore
the model carries each hurricane as an object with a place, a wind and a size.

- **Birth.** Chance decides where and when, but only over a sea of at least 26.5 degrees C, from 5 to 35
  degrees of latitude. Wet air and spin near the ground help.
- **Life.** The wind can grow to 48 m/s over a sea of 26.5 degrees C, and to 62 m/s over 29 degrees C.
  A large difference between the upper wind and the lower wind makes the storm weaker.
- **End.** Land slows a wind of 50 m/s to 19 m/s in 18 hours. A sea below about 22 degrees C feeds nothing. The
  storm then loses up to 5 % of its wind in each hour, thus it is weak after a day.

Lightning follows the rain of the tall clouds and the energy of the air that rises. A cloud over the sea makes
ten times fewer flashes than one over land. You see them on the night side, but not at the level Lowest.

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

A block of noise adds the small shapes, on the Earth 160 to 20 km wide: heaps for low cloud, veils for ice.
Cloud that is thinner than a depth of 0.3 then goes away. In a front the noise is weaker, and the cloud is
smoother. In showers, clear gaps open.

## How the program stays fast

- Each planet has its own thread, and one step takes 0.01 to 0.03 seconds. The game never waits for it.
- The thread keeps one picture ready ahead. The screen mixes the pictures before and after this moment.
- One real second normally shows 15 minutes to 8 hours of weather. When the clock of the game stands still,
  the cloud goes on with 15 minutes in each second.
- The lower levels of [[quality]] have a coarser map of the water and fewer small shapes.

## The Earth in numbers

The test `earth` runs 12 days in January and 12 days in July. Where a row has two numbers, the first is
January and the second is July. The brightness of a cloud goes from 0 (nothing) to 1 (white). "Clear sky"
means a brightness below 0.1. "Set once" means that a factor in the model was chosen to reach the measured
number. The rules for rain and cloud also hold numbers that were set once for the Earth.

| What | Model | Measured |
|---|---|---|
| Mean temperature of ground and sea | 286 and 289 K | 285 to 289 K |
| Mean rain in one day | 2.8 and 2.4 mm | 2.7 mm |
| Rain of India in one day | 0.9 and 5.2 mm | 0.5 and 9.8 mm |
| Rain of North Australia in one day | 11.6 and 0.0 mm | 8.9 and 0.2 mm |
| Vapour above each square metre | 26 and 28 kg | 25 kg |
| Fastest wind of the jet stream | 67 and 46 m/s | 40 to 80 m/s |
| Lows of the middle latitudes | 15 and 10 | 5 to 20 |
| Part of the planet with clear sky | 52 and 53 % | 37 % |
| Mean brightness of the cloud | 0.13 and 0.11 | 0.21 |
| Hurricanes in one year | 63 and 115 (mean 89), set once | 85 |
| Flashes of lightning in one minute | 4900 and 2940, set once | 2640 |

## What the model leaves out

- A thunderstorm and the eye of a hurricane are smaller than a cell. Thus thunderstorms and hurricanes follow
  rules and chance, not the equations.
- The middle latitudes are too dry, most of all in July. The monsoon of India brings only half of its rain.
- The cloud is too dark, and too much of the sky is clear.
- Measurements of the temperature and the rain go into the model of the Earth. Thus its mean temperature and
  the rain over its land are not independent results.
- The sea and the ground do not answer to the weather. There is no snow: all water that falls counts as rain.
- Only the Earth has its real mountains and coasts in the model. The ground of Mars and Pluto is invented.
- The mean wind of a band on a giant planet is at most 150 m/s. The real winds of Saturn, Uranus and Neptune
  are faster.

## The publications

- **Climate:** Budyko 1969; North 1975; North, Cahalan and Coakley 1981.
- **Wind:** Eady 1949; Rhines 1975; Held and Suarez 1978 (the equations of the two layers); Gill 1980.
- **Hurricanes:** DeMaria and Kaplan 1994; Kaplan and DeMaria 1995; Emanuel and Nolan 2004; DeMaria 2009.
- **Rain and lightning:** Kessler 1969; Betts and Miller 1986; Christian and others 2003; Romps and others 2014.
- **Cloud and light:** Henyey and Greenstein 1941; Klein and Hartmann 1993; Cahalan and others 1994.
- **Small shapes:** Perlin 1985; Worley 1996; Neyret 2003; Sigg and Hadwiger 2005.

> Go near the Earth until it fills the window. Set **Sunlight** to 0.50 under **Weather**. Most cloud goes away.
