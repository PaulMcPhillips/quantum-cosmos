title: Snow and ice through the year
section: Maths
order: 23
summary: Why the Earth has seasons, and how the program works out its snow, its sea ice and the ice on its lakes for each day of the year.
see: maths-weather, scene-universe, maths-kepler, data-sources
tags: snow, ice, season, winter, summer, spring, autumn, glacier, sea ice, lake, tilt, axis, orbit, Arctic, Antarctica, climate, year

Snow covers nearly half of the land of the north in January, and almost nothing of it in August. The ice on the Arctic
Ocean follows one to two months later. In this program, the snow and the ice follow the date in the same way. They
come from a model and not from a film. Therefore they also change when you change the tilt of the axis or the light of
the Sun.

## See it

1. Open the scene [[scene-universe]] and go near the Earth.
2. In the section **Snow and ice**, press one of the five buttons, for example **Europe**.

One year now takes 45 seconds. The same side of the Earth stays in the light, thus the globe turns only once in this
year. The clouds and the Moon are hidden, because you would see nothing below the clouds. The chart shows the white
area of the north and the south in millions of square kilometres. Click on the chart to choose a date. **End the year
view** or the key Escape gives the old clock back.

Without this view, the snow follows the date of the normal clock. When the clock makes more than one year in a second,
the snow of whole continents would flash. The picture then shows one fixed state: snow where it lies for more than six
months of the year.

## Why there are seasons

The axis of the Earth leans by 23.4 degrees, and it points to the same stars all year. In June the north leans toward
the Sun, and in December it leans away.

It is not the distance that makes the summer. The half that leans toward the Sun is only some thousand kilometres
nearer, and the Sun is 150 million kilometres away. The summer comes because the light falls more steeply, and because
the day is longer. This formula gives the mean light of one day:

```
light  = 1361 W/m² (a / r)^2 sun / pi
sun    = h sin(lat) sin(d) + cos(lat) cos(d) sin(h)
cos(h) = -tan(lat) tan(d)
```

lat is the latitude of the place, and d is the latitude below the Sun: 23.4 degrees north on 21 June and 23.4 degrees
south on 21 December. h is half of the day, as an angle. r is the distance to the Sun, and a is its mean.

| Light of one day, W/m² | 21 June | 21 December |
|---|---|---|
| Equator | 385 | 411 |
| Cairo, 30 degrees north | 475 | 227 |
| London, 51.5 degrees north | 481 | 76 |
| Scottish Highlands, 57 degrees north | 478 | 41 |
| Arctic Circle | 481 | 0 |

The distance changes too, but in the "wrong" direction for the north: the Earth is nearest to the Sun on 4 January. It
then gets 7 % more light than in July. This makes the winter of the north a little milder. The Earth also moves faster
when it is near the Sun ([[maths-kepler]]), thus spring and summer of the north together are 7.6 days longer than
autumn and winter.

## The measured year

The model starts with measurements, one map for each month, as the mean of 1981 to 2010 ([[data-sources]]):

- the temperature of the air over land and of the sea, and the part of the sea that is under ice (1982 to 2010);
- the rain and the snow that fall on the land. Tens of thousands of rain gauges tell how much falls in a region, and
  the finer map CHELSA tells how it spreads over the mountains. A gauge counts most where it is near and where it
  stands as high as the place, because a gauge in a valley says little about the plain above it. A gauge catches too
  little snow: the wind blows it past the opening. A factor for each month corrects this;
- how dry the air is.

## The account of the snow

Each place keeps an account of its snow, like a bank:

```
dS/dt = P f(T) - c(S) (B M(T) + E(T))
```

- S is the snow, as mm of water. One millimetre of water makes about one centimetre of fresh snow.
- P is what falls from the sky, and f is the part of it that falls as snow.
- M is the snow that melts.
- B is 1 where trees can grow. On open ground above the trees it is 2, because no branches give shade to the snow.
  Trees need a month with a mean of at least 10 degrees (Köppen 1884).
- E is the snow that goes into the air without melting. Dry air takes more: air with a humidity of 30 % takes two
  times as much as air with 65 % (the law of Dalton, 1802). In air of 65 %, a high Sun takes about 2 mm in a day.
  At -10 degrees it is less than half of this, because cold snow gives little vapour.
- c is the part of the ground that is under snow. Bare ground has nothing to melt.

T is the mean temperature of the month. The single days are warmer or colder than this mean. They spread like the bell
curve of Gauss, phi, with a width of 3 degrees. Phi is the area below this curve from the left side up to a place:

```
f(T) = Phi((1 - T) / sqrt(3^2 + 1.5^2))
M(T) = D 3 (phi(T / 3) + T / 3 Phi(T / 3))
D    = 1.5 + 3 x light of the day / 1361 W/m²
c(S) = S / (S + 5)
```

At 1 degree, half of the water falls as snow. M takes the mean of all days above zero degrees, and D says how many mm
melt in one day for each degree.

Therefore some snow melts in a month with a mean of -2 degrees, and some snow falls in a month with +3. Snow melts
faster below a high Sun. People measured this melt at many places. In the forests of Finland it is 2.4 mm for each
degree, and the model has the same there in the middle of May. In the open at 2540 m in the Alps it is 4.2 to 5.1 mm,
and the model has 5.2 there in June (D x B).

In the winter the high plain of Tibet is as cold as Lapland, but it is mostly bare. The mountains south of it hold the
clouds back, and the dry air takes the little snow that falls. The same happens in the dry Andes of Chile and
Argentina: peaks of 6000 m stand there without a glacier.

## The snow line

The air becomes 6.5 degrees colder with each kilometre of height. Therefore each place has 24 accounts, from 450 m
below the sea to 9300 m above it. The lowest height with 3 mm of water in the snow is the **snow line**. Above it the
ground is white.

The model needs only this line for each place and date. The graphics card compares it with the height of the ground in
each pixel. Thus the Alps get white tops and green valleys, although one cell of the model is 110 km wide.

The line is the mean of many years, and two things make a belt of it. In the cold months, each storm brings new snow
and each mild week takes it away. Then the belt between bare and white ground is 2 km high. Where the line stands in
warm air, almost no new snow comes, and the belt is down to 800 m high.

## Ice on the sea

The satellites measured which part of the sea is under ice. The program turns this part into a temperature, the
**frost**: by how many degrees must the climate become warmer, until the ice of this place is gone? At the edge of the
ice it is zero. In the ice, each 100 km from the open water count as one degree.

These maps are means of a month, and their edge is soft. On one day the real edge is sharp, with tongues and bays. The
graphics card adds them with a noise that changes in about one month. The area of the ice stays the same within 3 %.

A warmer climate takes the same number of degrees from all places, and the edge moves toward the pole. The Arctic
answers more strongly than the rest of the Earth, because dark water takes in more light than white ice, and because
its ice is thin at the end of the summer.

| One degree more for the whole Earth | Model | Measured |
|---|---|---|
| Ice of the Arctic in March | -1.4 million km² | -1.6 |
| Ice of the Arctic in September | -4.0 million km² | -3.3 to -4 |

## Ice on lakes

There are no measured maps for most lakes, thus the program works out their ice. The water follows the air with a
delay: 40 days for a shallow lake, and 110 days for a deep one like Baikal. When the water has reached zero degrees,
ice grows:

```
dh/dt = 0.00062 (-T) / (h + 0.1) - melt
```

h is the thickness in metres, and the time counts in days. The heat of the water must go through the ice. Thus thick
ice grows slowly (Stefan 1891). The 0.1 stands for the calm air directly above the ice, which also holds the heat
back.

## Glaciers and brown grass

The places of the glaciers and the ice sheets come from a map, and they do not move. In the summer the snow line
climbs over their lower parts. Then the old ice comes out, blue and grey, as in the west of Greenland in July.

Grass and fields turn brown in the cold months, and fir trees stay green. Twelve pictures of NASA, one for each month,
gave the rule for it. A forest under snow looks dark grey from above and not white, because the trees stand above the
snow.

## Other climates

When you change **Tilt of the axis**, **Sunlight**, **Distance from the Sun** or **Warmer or colder**, the formula of
[[maths-weather]] works out two climates: the real one and yours. The difference goes into the measured year.

| You change | Snow in the north, million km² | Ice on the Arctic, million km² |
|---|---|---|
| Nothing | 1.9 to 45 | 5.1 to 12.9 |
| No tilt | 28 to 36 | 18 to 21 |
| Tilt 45 degrees | 0 to 56 | 0 to 4 |
| 2 degrees warmer | 1.3 to 42 | 0 to 10 |
| 10 degrees colder | 14 to 57 | 19 to 30 |

Without a tilt the poles never get a summer, thus the ice stays and grows. With a large tilt, each summer melts the
snow and the ice completely. The forests stay where they are, because a forest needs centuries to move.

You can also put a star from the [[scene-forge]] into the solar system. One star makes the year and the seasons, and
all other stars make the Earth warmer in each month. The menu shows their part as **Light of other stars**.

Usually the brightest star makes the year. But a blue giant far behind the Sun can give more light than the Sun does,
and still the Earth goes round the Sun. Thus a star that holds the Earth comes first. The program works out how much
all other bodies together bend the orbit. Bodies that are lighter than the planet do not count. Below one tenth of the
pull of the star, the orbit counts completely. Above four tenths, it counts no more. Two stars that stand close
together count as one (Holman and Wiegert 1999).

Beside a black hole the path of the Earth is no orbit at all. Then the light of this moment counts for the whole year,
and the season comes from the direction of the star alone. Between both limits, the answer is a mixture. Thus the snow
does not jump when a star comes near.

## The Earth in numbers

The test `seasons` compares the model with measurements. Some of them helped to choose the numbers of the account. The
area of the sea ice is not an independent result, because its maps go into the model. High Asia is Tibet with the
mountains around it, and the dry Andes are the part from 18 to 27 degrees south.
The rows of the 30 glaciers and of the Andes at 6000 m are not a part of the test.

| What | Model | Measured |
|---|---|---|
| Snow in the north, January and April | 45.0 and 29.8 million km² | 46.9 and 30.2 |
| Snow in the north, June and August | 6.8 and 1.9 million km² | 9.4 and 2.8 |
| Snow in the north, October | 19.1 million km² | 17.5 |
| Ice on the Arctic, March and September | 12.9 and 5.2 million km² | 13.2 and 4.4 |
| Ice round Antarctica, February and September | 2.3 and 15.7 million km² | 2.0 and 14.6 |
| Days with snow in one year: Yakutsk, Moscow | 211 and 142 | 196 and 134 |
| Days with snow in one year: Edinburgh, Tokyo | 17 and 3 | 14 and 3 |
| Snow line in the Alps, January and April | 810 and 1390 m | 730 and 1380 m |
| Snow line in the Alps, July and October | 2620 and 2120 m | 2690 and 2390 m |
| High Asia at 4 to 5 km, white in January and April | 32 and 24 % | 29 and 27 % |
| High Asia at 4 to 5 km, white in July and October | 3 and 19 % | 3 and 23 % |
| Dry Andes at 5000 and 6000 m: part of the year with snow | 15 and 63 % | 10 and 42 % |
| Snow line above 30 glaciers, highest of the year | 250 m too high, mean error 420 m | |
| Day on which 20 lakes freeze, and on which they open | mean error 14 and 15 days | |
| Spring, summer, autumn, winter of the north | 92.8, 93.7, 89.8, 89.0 days | the same |

## What the model leaves out

- It shows the mean year of 1981 to 2010, and never a real day. Today the Arctic has less ice: about 3 million km² in
  September, and not 4.4.
- In June and July, 1 to 3 million km² of snow are missing in the far north. The charts that it is compared with show
  too much snow there in spring (Wang and others 2005), but this is only a part of the reason.
- The mountains of Asia above 5 km have too little snow from March to June: in May 16 % is white, and the
  satellites see 31 %.
- The dry Andes still have about two times too much snow above 5000 m. Satellites that look on each day see even less
  than the table says: snow on 21 to 26 % of the days between 5500 and 6000 m.
- In October the snow comes down the Alps too early: the line is 270 m too low.
- Some places get too many days with snow (Chicago 94, measured 44), and Denver gets too few (10, measured 42).
- In the west of Mongolia one third of the land is white in January, and the charts show nearly all of it. On the
  coast of the far south of Chile there is too much snow in winter, and in Labrador in June.
- The sea ice does not drift, and the storms of the weather model do not leave snow. Each ten days have their own
  pattern of storms, which comes from a noise.
- The glaciers and the ice sheets do not grow or shrink. In nature, they need hundreds to thousands of years.
- The air of the weather model does not feel the snow. Its climate has its own simple rule for ice.

## How the program stays fast

The model works out the whole year at once, for 36 dates. This takes 0.7 seconds in its own thread, and only when
the climate changes. The graphics card mixes the two dates beside the present one. On the computer of the author, the
snow adds 0.6 to 1.9 ms to a picture of 2560 x 1080.

## The publications

- **Orbit and light:** Kepler 1609; Milankovitch 1941; Hill 1878 (which moons stay with a planet); Holman and Wiegert
  1999 (planets of two stars).
- **Snow:** Calov and Greve 2005 (the mean of the days above zero); Jennings and others 2018 (rain or snow); Hock 1999
  and the model SNOW-17 (melt for each degree, and the light); Kuusisto 1980 and Rango and Martinec 1995 (measured
  melt); Dalton 1802 and Stigter and others 2018 (snow that goes into dry air); Mudryk and others 2020 (snow in a
  warmer climate).
- **Rain and humidity:** GPCC Precipitation Climatology 2022; CHELSA (Karger and others 2017).
- **Ice:** Stefan 1891; Notz and Stroeve 2016; Stroeve and Notz 2018.
- **Measured areas:** Rutgers Global Snow Lab (checked by Wang and others 2005); NSIDC Sea Ice Index.
- **Measured days with snow:** NOAA NCEI, Environment Canada, the Japan Meteorological Agency and pogodaiklimat.ru.
- **Snow lines and glaciers:** Hüsler and others 2014 and Matiu and others 2021 (Alps); Pu, Xu and Salomonson 2007
  (High Asia); Saavedra and others 2018 and a daily record of 2000 to 2025 (Andes); World Glacier Monitoring Service
  2013.

> Set **Tilt of the axis** to 0 and press **Europe**. The year goes on, but the snow moves only a little. The small rest
> comes from the distance to the Sun.
