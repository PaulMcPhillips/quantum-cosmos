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

## How much of a cell is cloud

A cell of the grid is 150 km wide and the cloud inside it is never spread evenly. The part that is
white follows how near the mean air is to its limit, not how much water the cell holds in all. Below
about two fifths of the limit there is none. This one curve is what keeps the subtropical oceans
clear: the air there is wet in absolute terms, because the sea under it is warm, but it is warm air
and could hold far more.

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

White cloud covers 0.48 of the planet, against the 0.50 a photograph from space shows. (Satellites
count 0.67 as cloudy, but more than a third of that is thin ice high up that you see straight
through.) The ground settles at 283 K and the air 3 K above it. Convective energy in the tropics
comes out near 430 J/kg.

## Where it is wrong

Two gaps are known and neither is hidden in the tests.

**The storm belt of the winter half is far too dry**, about a quarter of what falls there. The rain of
a winter storm track is carried in from the subtropics by the storms themselves, high above the
ground. This model holds its water in one layer 1500 m deep that is tied to the surface, so it has
nowhere to carry that water. A second layer of moisture would fix it and would cost about a third
more time.

**The storm belt of the summer half is too dry as well**, by a little over a third, for the same
reason and to a smaller degree.

**The dry belts hold too much low cloud.** They should hold some: a grey deck of stratocumulus lies
over the eastern half of every subtropical ocean. The model makes about a third more of it than
satellites count, which leaves the dry belts reading as slightly cloudier than the rain belt even
though they rain only two thirds as much.

## What it costs

The grid follows the [picture quality](quality): 96 cells across at the lowest level, 512 at the
highest, and from one picture pixel for each cell up to four. At the highest level single storms are
separate on the screen. Nine days of weather are run before a planet is first drawn, so it never
appears with a blank sky.
