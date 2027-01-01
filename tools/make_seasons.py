"""Turns measured temperatures, sea ice, rain and humidity into one small file that the game reads.

in : GHCN_CAMS, the temperature of the air 2 m above the land (0.5 degrees, mean of 12 months, 1981 to 2010)
     NOAA OISST v2, the part of the sea under ice (1 degree, each month since December 1981)
     data/earth_height.bin, the height of the ground (0.5 degrees)
     GPCC Normals 2022, the rain and the snow of rain gauges (1 degree, mean of 1981 to 2010, .nc.gz)
     CHELSA 2.1, the rain and the humidity (two files from tools/chelsa.py, 675 pixels wide)
out: data/earth_seasons.bin

Use: make_seasons.py AIR.nc ICE.nc earth_height.bin GPCC.nc.gz RAIN.u16 HUMIDITY.u16 OUT.bin

The plan of the maps is the same as in earth_climate.bin: row 0 is the row next to the north pole, and column 0
starts at 0 degrees east. The file holds
     4 letters "QCS2", then three whole numbers with 32 bits: 12 months, 360 columns, 180 rows
     the temperature that each place would have at the level of the sea, in half degrees Celsius, one signed
         byte for each month and cell. -128 = no land
     the part of the sea under ice in per cent, one byte for each month and cell. 255 = no sea
     the rain and the snow on land, one byte n for each month and cell: .02 (exp(n / 31) - 1) mm of water in a
         day. Thus the error is 2 % for a desert and for a rain forest. 255 = no land
     how dry the air is: 1 - humidity, one byte for each month and cell, 200 = no vapour at all
"""
import array, math, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from nc3 import Reader

if len(sys.argv) != 8:
    sys.exit(__doc__)
airFile, iceFile, heightFile, gaugeFile, rainFile, humidityFile, out = sys.argv[1:]
NX, NY, MONTHS = 360, 180, 12
LAPSE = .0065  # kelvin for each metre. engine/physics/seasons.cpp uses the same value

# ---- the ground --------------------------------------------------------------------------------------
height = array.array('H')
height.frombytes(open(heightFile, 'rb').read())  # metres + 32768, column 0 at 180 degrees west
assert len(height) == 720 * 360

# ---- the air over land -------------------------------------------------------------------------------
r = Reader(airFile)
lat, lon = r.read('lat'), r.read('lon')
assert lat[0] > 0 and 0 < lon[0] < 1, 'the file must start at the north and at zero degrees east'
kelvin = r.read('air')
air = [-128] * (MONTHS * NY * NX)
count = 0
for j in range(NY):
    for i in range(NX):
        # Four cells of the file for each cell of the result
        cells = [((2 * j + q) * 720 + 2 * i + p, (2 * j + q) * 720 + (2 * i + p + 360) % 720)
                 for q in (0, 1) for p in (0, 1)]
        # A cell without a measurement holds a very large negative number. The middle of Antarctica holds
        # 273.15 K in all months, which also means "nothing was measured".
        good = [(a, h) for a, h in cells
                if kelvin[a] > 100 and any(abs(kelvin[m * 259200 + a] - 273.15) > .02 for m in range(MONTHS))]
        if not good:
            continue
        count += 1
        for m in range(MONTHS):
            t = sum(kelvin[m * 259200 + a] - 273.15 + LAPSE * max(height[h] - 32768, 0) for a, h in good)
            air[(m * NY + j) * NX + i] = max(-127, min(127, round(2 * t / len(good))))
print('air : %d cells with land' % count)

# ---- the ice on the sea ------------------------------------------------------------------------------
# The mean of each month over the years 1982 to 2010. The first map of the file is December 1981.
r = Reader(iceFile)
lat, lon = r.read('lat'), r.read('lon')
assert lat[0] > 0 and 0 < lon[0] < 1
v = r.vars['icec']
scale = v['atts'].get('scale_factor', [1.])[0]
offset = v['atts'].get('add_offset', [0.])[0]
none = v['atts'].get('missing_value', [32767])[0]
# The file counts the days since 1 January 1800. Day 66443 is 1 December 1981.
if round(r.read('time', 0, 1)[0]) != 66443:
    sys.exit('the file of the ice must start in December 1981')
ice = [255] * (MONTHS * NY * NX)
for m in range(MONTHS):
    total, n = [0.] * (NY * NX), [0] * (NY * NX)
    for year in range(29):
        one = r.read('icec', 1 + year * 12 + m, 1)
        for c, x in enumerate(one):
            if x != none:
                total[c] += x * scale + offset
                n[c] += 1
    for c in range(NY * NX):
        if n[c] > 14:
            ice[m * NY * NX + c] = max(0, min(100, round(total[c] / n[c])))
print('ice : %d cells with sea, largest value %d' % (sum(1 for x in ice[:NY * NX] if x != 255),
                                                    max(x for x in ice if x != 255)))


# ---- the rain and the snow ---------------------------------------------------------------------------
# No map of the rain is right in high, dry mountains. The map of the GPCC holds what the gauges measured, but
# between them it only takes a mean. In the Andes at 25 S the nearest gauges stand in the wet forest below the
# mountains, and the map gives this rain to the desert above it, 600 mm and not 100. CHELSA knows the mountains
# and their dry side, but it gives two times too much in the Andes and in Tibet. Thus this program joins them: the
# pattern comes from CHELSA, and the gauges say how much CHELSA must be corrected in each place. A gauge counts
# most where it is near, and where it stands as high as the place: a gauge in the desert below Tibet says almost
# nothing about the high plain.
def oneDegree(path, width=675):
    """The mean of a CHELSA map in each cell of one degree, [month][cell]. -1 = north of the map."""
    pixels = array.array('H')
    pixels.frombytes(open(path, 'rb').read())
    if sys.byteorder == 'big':
        pixels.byteswap()
    rows, top, step = len(pixels) // width // MONTHS, 83.99986, 360 / width
    if rows * width * MONTHS != len(pixels):
        sys.exit(path + ' has a wrong size')

    def parts(first, count):  # the cells that each pixel lies in, and the length of each part in degrees
        for n in range(count):
            a, b = first + n * step, first + (n + 1) * step
            for c in range(math.floor(a + 1e-6), math.ceil(b - 1e-6)):
                yield n, c, min(b, c + 1) - max(a, c)
    columns = [(x, (c + 180) % 360, w) for x, c, w in parts(0, width)]  # the map starts at 180 degrees west
    lines = [(y, c, w) for y, c, w in parts(90 - top, rows) if c < NY]
    total = [0.] * NY
    for _, c, w in lines:
        total[c] += w
    result = [0.] * (MONTHS * NY * NX)
    for m in range(MONTHS):
        level = {}
        for y, c, w in lines:
            if y not in level:
                row = level[y] = [0.] * NX
                start = (m * rows + y) * width
                for x, i, part in columns:
                    row[i] += part * pixels[start + x]
            row, at = level[y], (m * NY + c) * NX
            for i in range(NX):
                result[at + i] += w * row[i]
        for c in range(NY):
            for i in range(NX):
                at = (m * NY + c) * NX + i
                result[at] = result[at] / total[c] if total[c] > .5 else -1
    return result


r = Reader(gaugeFile)
lat, lon = r.read('lat'), r.read('lon')
assert lat[0] == 89.5 and lon[0] == -179.5 and len(lat) == NY and len(lon) == NX


def fromGpcc(name):  # the file starts at 180 degrees west
    v = r.read(name)
    return [v[(m * NY + j) * NX + (i + 180) % NX] for m in range(MONTHS) for j in range(NY) for i in range(NX)]


gauge, count, caught = fromGpcc('precip'), fromGpcc('numgauge'), fromGpcc('gpcc_systematic_gauge_error')
model = [v * .1 if v >= 0 else -1 for v in oneDegree(rainFile)]  # mm in a month
CELLS = NY * NX
known = {c for c in range(CELLS) if count[c] > 0 and gauge[c] >= 0 and model[c] >= 0}
# The logarithm makes "two times too much" and "two times too little" equally large. One mm more on both sides
# keeps months without rain in the sum.
wrong = {c: [math.log((gauge[m * CELLS + c] + 1) / (model[m * CELLS + c] + 1)) for m in range(MONTHS)] for c in known}
# These numbers come from a test: each gauge was left out one time, and the others had to tell its value. Above
# 2500 m the mean error is 27 %. Without the height it is 34 %.
RADIUS, NEAR = 1.25, 4.5  # degrees. A gauge that is 1.25 degrees away counts 2.7 times less than one in the cell
HIGHER = 1000  # m. The same for a gauge that stands 1000 m higher or lower
# Where the near gauges have a small sum of weights, a wide circle of gauges helps. It fades out at the sum ENOUGH,
# thus the map has no hard border.
RING, REACH, FAINT, ENOUGH = 6, 18, .03, .5
LENGTH = (31, 28.25, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31)


def groundOf(c):  # the mean height of a cell, m
    j, i = divmod(c, NX)
    return sum(max(height[(2 * j + q) * 720 + (2 * i + p + 360) % 720] - 32768, 0) for q in (0, 1) for p in (0, 1)) / 4


ground = [groundOf(c) for c in range(CELLS)]
# Cells of the GPCC with many gauges are better, but ten gauges are not ten times better than one.
trust = {c: math.sqrt(min(count[c], 4)) for c in known}


def collect(c, places, factor, mean):
    """Adds the gauges at the places round the cell c to the means of the months. Returns the sum of the weights."""
    here, i, total = ground[c], c % NX, 0.
    for row, x, weight in places:
        other = row + (i + x) % NX
        if other in trust:
            w = factor * weight * trust[other] * math.exp(-((ground[other] - here) / HIGHER) ** 2)
            total += w
            for m, v in enumerate(wrong[other]):
                mean[m] += w * v
    return total


rain = [255] * (MONTHS * CELLS)
joined = 0
for j in range(NY):
    # The places round a cell, and the weight of their distance: they are the same for all cells of this row.
    narrow, close, ring = math.cos(math.radians(89.5 - j)), [], []
    for y in range(max(j - REACH, 0), min(j + REACH + 1, NY)):
        for x in range(NX):
            square = (y - j) ** 2 + (min(x, NX - x) * narrow) ** 2
            if square <= NEAR ** 2:
                close.append((y * NX, x, math.exp(-square / RADIUS ** 2)))
            if square <= REACH ** 2:
                ring.append((y * NX, x, math.exp(-square / RING ** 2)))
    for i in range(NX):
        c = j * NX + i
        if gauge[c] < 0:  # the sea and Antarctica
            continue
        mean = [0.] * MONTHS
        total = collect(c, close, 1, mean)
        if total < ENOUGH:
            total += collect(c, ring, FAINT * (1 - total / ENOUGH), mean)
        near = total > 0 and model[c] >= 0
        joined += near
        for m in range(MONTHS):
            n = m * CELLS + c
            # Where no gauge is in reach, and north of CHELSA, the map of the GPCC itself is the best guess.
            mm = max((model[n] + 1) * math.exp(mean[m] / total) - 1, 0) if near else gauge[n]
            # The wind blows a part of the snow past a gauge. The GPCC gives the factor that repairs this, 1 to 2.7.
            mm *= max(caught[n], 1) / LENGTH[m]
            rain[n] = min(254, round(31 * math.log(1 + mm / .02)))
print('rain: %d cells with a gauge, %d cells joined' % (len(known), joined))

# ---- how dry the air is ------------------------------------------------------------------------------
# The humidity of CHELSA has the right pattern, but its values lie too near to 50 %, and in high places they are
# too large. This line repairs both. It comes from the climate tables of 25 weather stations between 2800 and
# 4800 m in Tibet and in the Andes, and of 20 towns in the rest of the world. Its mean error is 7 %.
dry = [60] * (MONTHS * CELLS)  # 70 % humidity where nothing is known: the last degrees before the north pole
for n, v in enumerate(oneDegree(humidityFile)):
    if v >= 0:
        j, i = divmod(n % CELLS, NX)
        humidity = min(max(.60 + 1.4 * (v / 10000 - .53) - .027 * ground[n % CELLS] / 1000, .05), .95)
        dry[n] = round(200 * (1 - humidity))

with open(out, 'wb') as f:
    f.write(b'QCS2')
    f.write(struct.pack('<3i', MONTHS, NX, NY))
    f.write(struct.pack('<%db' % len(air), *air))
    f.write(bytes(ice))
    f.write(bytes(rain))
    f.write(bytes(dry))
print('wrote', out, os.path.getsize(out), 'bytes')
