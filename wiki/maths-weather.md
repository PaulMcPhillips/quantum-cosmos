title: The model of the weather
section: Maths
order: 22
summary: Moist shallow water on a sphere, a crowd of single clouds, and the measured sea of the Earth.
see: scene-universe, data-sources, maths-plates, quality
tags: weather, cloud, rain, convection, lightning, monsoon, hurricane, air

When a planet fills enough of the window, the program stops drawing a painted cloud map and starts a
model of the air. The model runs on the processor, about one millisecond for each simulated hour, and
it keeps running while you watch. Nothing in it is a texture that scrolls: every white mass you see
was made by a parcel of air that rose, cooled past its limit and let its water go.

## The large scale: moist shallow water

The air is one layer of fluid on a turning sphere, with a second temperature five kilometres above it.
The layer obeys the shallow water equations in the form that uses spin and spread rather than the two
winds, which is what weather models have used since Matsuno (1966) and Gill (1980):

```
d(spin)/dt   = -(spin + f) * spread - beta * v + friction + growth
d(spread)/dt = -laplacian(geopotential) + f * spin + ...
d(height)/dt = -H * spread + heat
```

`f` is twice the rotation times the sine of the latitude, and `beta` is how fast `f` changes as you go
north. The fast waves of gravity are taken in one implicit step through a Helmholtz solve, thus the
model stays steady with a step of half an hour instead of the two minutes an explicit step would need.
The air is carried by following each parcel back to where it came from (semi-Lagrangian), which costs
one interpolation and never blows up.

## Water

The air holds water as vapour up to a limit that climbs steeply with warmth. The limit is the formula
of August, Roche and Magnus; how fast it climbs is Clausius and Clapeyron:

```
q_max = 0.622 * 610.94 * exp(17.625 * (T - 273.15) / (T - 30.11)) / p
dq_max/dT = q_max * L / (Rv * T * T)
```

Four things move water:

1. **Evaporation.** The bulk formula of the sea: density times a number of about 0.0012 times the wind
   times how far the air is from its limit. Over land it is scaled by how wet the ground is, and the
   ground is wet where it rained, which is the feedback Charney (1975) described for the Sahel.
2. **Entrainment.** The top of the stirred layer churns and pulls dry air down from above. This is why
   the air over the open sea settles near seven tenths of its limit instead of being driven to the
   limit and held there. Where the air rises the air above is as wet as the air below, so the drying
   stops: that is why a front keeps its water while the sea beside it cannot.
3. **Condensation.** Whatever stands above the limit turns to drops at once, and the latent heat that
   gives warms the air, which raises the limit again. The two are solved together in one step.
4. **Rain.** Drops that grow large enough fall out (Kessler, 1969). The threshold is a number for the
   inside of a cloud, so it is scaled by how much of the cell is cloud, as Sundqvist (1978) joins them.
   Where that threshold sits decides how thick every cloud on the planet looks, and it cannot be taken
   from a textbook: Kessler quotes half a gram in each cubic metre, which is measured inside a cloud,
   while this model carries a mean over a layer 1500 m deep. So it is pinned to the observation
   instead, at the value that leaves the water path satellites report: 80 g in each square metre of
   liquid cloud, which over a column of 1838 kg is 4.35e-5 of its mass.
5. **Virga.** Rain that falls through air below saturation evaporates on the way down, and in a dry
   place much of it never lands. The grey streaks that hang under a cloud and stop in mid air are rain
   doing this. Two fifths of the drizzle is lost under a shallow cloud in the dry belt and almost none
   in the rain belt, and that difference is most of what tells the two belts apart. Rain from a deep
   tower is left alone: it falls down a column its own downdraught has already saturated.

## How much of a cell is cloud

A cell of the grid is 150 km wide and the cloud inside it is never spread evenly. The covered part
follows how near the mean air is to its limit, not how much water the cell holds in all. That is the
straight ramp of Smith (1990), and it is what keeps the subtropical oceans clear: the air there is wet
in absolute terms, because the sea under it is warm, but it is warm air and could hold far more.

Humidity alone is not enough, and this is worth saying plainly, because getting it wrong is what made
the planet look painted. The model's humidity is a mean over 1500 m of depth and its range across the
planet is narrow. Any single curve from one narrow range gives another narrow range, so the whole
planet comes out evenly half covered, and a photograph of the Earth is never evenly anything. A
measured cloud map piles up at both ends: a quarter nearly clear, a third nearly solid, little between.

What separates the two is whether the air is going up or down. Air that sinks warms as it comes down,
its limit climbs away from it and the cell clears; air that rises cools, meets its limit and goes
over. So the foot of the ramp moves with the speed upwards, and the clear sky falls where the real
planet keeps it: over the Sahara, over Australia, off Peru, over the middle of a summer continent.

## How the cloud is drawn

Everything above decides how much water is where. Turning that into a picture is the other half, and
it is a chain of published relations with no number left free after the water path.

**Water path to optical depth.** For drops much larger than the wavelength, `tau = 3 W / (2 rho r)`,
with `W` the water in a column of one square metre, `rho` the density of water and `r` the radius of
the drops. Drops are 12 to 13 micrometres across the sea and 10 to 11 over land, because land air
carries more dust for water to gather on and makes more and smaller drops out of the same water. Put
the measured 80 g/m2 through it at 12.9 micrometres: it gives 9.3, and MODIS measures 9.9.

All of the water of a cell stands in its covered part, so the water path inside the cloud is the mean
over the cell divided by that part. This matters more than anything else here. A sky of a few deep
clouds and a sky of one thin sheet can hold the same water and look nothing alike, and only that
division tells them apart.

**Optical depth to brightness.** A cloud of drops does not swallow visible light, it only turns it
round, so what it does not send back it lets through, and one number does both jobs:

```
albedo = (1 - g) tau / ((1 - g) tau + 2 mu)
```

`g` is how strongly one drop throws light forward, 0.85 for water and lower for ice, and `mu` is the
cosine of the angle of the Sun. Held against a measurement: Cahalan and others (1994) report marine
stratocumulus of optical depth 15 sending back 0.69 of the light with the Sun 60 degrees from
overhead, and the formula gives 2.25 / 3.25 = 0.69.

The shape of that curve is the whole reason a sky is not a blanket. It climbs slowly: depth 5 sends
back a quarter of the light, depth 15 two thirds, and only past 30 does a cloud go white. Most of the
sea carries depth 2 to 8, which has to read as haze and not as snow. Turning the water straight into a
shade of grey, which is what this program did before, puts every one of those at white.

Because one number does both jobs, the shadow a cloud throws on the sea below cannot disagree with how
bright it looks from above. Thin cloud casts a weak shadow and a deep tower a dark one, with nothing
left to tune.

**Two decks, not one.** Water cloud and ice cloud are kept apart and drawn at their measured heights,
2.5 km and 8.3 km. The ice is the anvil a storm spreads at its top and the veil it leaves behind, and
it is thinner and greyer because ice crystals are large and send light back less strongly. Standing at
different heights they slide across each other as the camera moves, which is what makes the sky over a
planet look deep instead of painted on.

**The grain between the cells.** One cell holds hundreds of clouds and the model knows only their
total. What fills in the rest is not invention either: aircraft flew through marine stratocumulus and
measured both how the water is spread and how it is shared out (Cahalan and others, 1994). The
spectrum is a power law in `k^(-5/3)` and the amounts follow a lognormal curve. A sum of octaves whose
amplitude falls by `2^(-1/3)` each time has exactly that spectrum, which is why the gain is 0.794 and
not the usual half: a half gives `k^(-3)`, far too smooth, and that is what makes computer cloud look
like soft blobs.

The coarse octaves say where there is cloud at all, in lumps of 2500, 1250 and 625 km, which is the
range of sizes a cloud system comes in. The fine ones say how thick it is there, down to 20 km when
the camera is close. Keeping the two apart is what stops the planet reading as even popcorn: holes the
size of a sea, grain the size of a cloud.

Where the model says a cell is half covered, half of it is cut away as clear sky. The field is
lognormal, so its quantiles are known and the cut that leaves exactly the covered part standing is a
plain function of that part; the water over the cell does not change. Weather models share out their
own sunlight between the clear and the cloudy parts of a cell the same way (Raisanen and others, 2004).

**It travels.** The grain is read in a frame the wind of the model drags along, so the shapes move
with the air instead of standing still while the field slides under them. Dragging a noise field along
a wind stretches it without end, so it is read twice, half a period apart, and the two readings are
crossfaded: each one is young while it is shown and is dropped before it smears (Neyret, 2003).

## The crowd of single clouds

Above that, the model keeps a crowd of up to forty thousand separate clouds. They are born by a random
draw whose rate comes from how much the cell is raining, in the way Craig and Cohen (2006) and Plant
and Craig (2008) showed real convection behaves. Their widths follow a power law, which is what
Cahalan and Joseph (1989) measured from satellite pictures. Each one:

- grows, then empties, over a life that is longer for a wider cloud (Byers and Braham, 1949);
- drifts with the wind of its cell;
- spreads an **anvil** about four times its own width, which is most of what you see from above;
- drops a cold pool of air when it rains, which can lift the air beside it and start a daughter cloud
  (Rotunno, Klemp and Weisman, 1988). This is how a line of storms keeps itself going for a day.

A cloud fades from its edge inwards as it empties, so a mass seems to shrink while it pours. Small
ones go quickly; the ones at the edge of a group always go first.

## Lightning

Flashes follow the height of the cloud top, which Price and Rind (1992) found to the fifth power over
land and the second over sea. The formula is for one storm about 10 km across, so it is scaled by the
area of the column, not of the anvil: no lightning is made in the flat ice sheet at the top.

## The measured Earth

For the Earth alone the model is given two real measurements, in `data/earth_climate.bin`:

- the **sea surface temperature**, month by month, from NOAA OISST v2 (1981-2010 mean), 1 degree;
- the **rainfall**, month by month, from GPCP (1981-2010 mean), 2.5 degrees.

The sea temperature replaces what the model would work out for itself, so the warm pool, the cold
tongue of Peru and the Gulf Stream are all where they are. The rainfall is never fed in: it is the
test. `qc_tests earth` runs the real Earth for thirty July days and compares belt by belt.

| Belt | Model | Measured |
|---|---|---|
| Rain belt at the equator | 4.1 mm/day | 4.3 mm/day |
| Dry belt, north | 2.8 | 2.5 |
| Dry belt, south | 2.2 | 1.7 |
| Storm belt, north | 1.6 | 2.7 |
| Storm belt, south | 0.6 | 3.0 |
| Whole planet | 2.4 | 2.7 |

Against measurement: 0.59 of the planet counts as cloudy against the 0.67 satellites report, with
0.61 over the sea against 0.72 and 0.53 over the land against 0.55. Cloud optical depth comes out at
12.8 against 9.9. The ground settles at 283 K and the air 3 K above it. Convective energy in the
tropics comes out near 430 J/kg.

## Where it is wrong

Two gaps are known and neither is hidden in the tests.

**The storm belt of the winter half is far too dry**, about a quarter of what falls there. The rain of
a winter storm track is carried in from the subtropics by the storms themselves, high above the
ground. This model holds its water in one layer 1500 m deep that is tied to the surface, so it has
nowhere to carry that water. A second layer of moisture would fix it and would cost about a third
more time.

**The storm belt of the summer half is too dry as well**, by a little over a third, for the same
reason and to a smaller degree.

**The rain belt at the equator is a fifth too dry**, 3.4 mm a day against 4.3. The evaporation of
falling rain that fixed the dry belts takes a little too much from the equator with them.

**The cloud is a third thicker than it should be and covers too little of the sky**, optical depth
12.8 against 9.9 and cover 0.59 against 0.67. These are one fault seen from two sides: the total water
is right, so the same water spread over more of the sky would be thinner by the same amount.

**Half the planet reads as nearly solid cloud**, where a measured map gives a quarter to a third. The
clear end is about right at a sixth. The ramp saturates too readily once the air starts rising.

## What it costs

The grid follows the [picture quality](quality): 96 cells across at the lowest level, 512 at the
highest, and from one picture pixel for each cell up to four. At the highest level single storms are
separate on the screen. Nine days of weather are run before a planet is first drawn, so it never
appears with a blank sky.
