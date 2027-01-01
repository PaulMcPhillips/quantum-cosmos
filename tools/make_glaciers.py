"""Draws the outlines of all glaciers, ice sheets and ice shelves into one small picture, together with the lakes.

in : Natural Earth, 1:10 million: glaciated areas, and the ice shelves of Antarctica (GeoJSON, public domain).
     The lakes come from `maptool lakes` (a PGM file of 2880 x 1440 pixels).
out: data/earth_glaciers.png, 2880 x 1440 pixels (1/8 degree), with two numbers for each pixel:
     grey  = the part of this place that is under ice in all seasons,
     alpha = 255 when the water nearest to this place is a lake. Lakes freeze in another way than the sea.
     Row 0 is at the north pole and column 0 at 180 degrees west, as in all pictures of the game.

Use: make_glaciers.py LAKES.pgm GLACIERS.geojson SHELVES.geojson OUT.png

The picture of the Earth by day shows the Arctic in the late spring: the Canadian islands and Siberia are still
white there. The game needs to know which part of this white is ice that stays, and which part melts in July.
"""
import json, os, struct, sys, zlib

W, H, FINE = 2880, 1440, 4  # each pixel has FINE x FINE samples, thus its edge is soft
lakes, sources, out = open(sys.argv[1], 'rb').read(), sys.argv[2:-1], sys.argv[-1]
head = b'P5\n%d %d\n255\n' % (W, H)
if not lakes.startswith(head) or len(lakes) != len(head) + W * H:
    sys.exit('the map of the lakes must be a PGM file of %d x %d pixels' % (W, H))
lakes = lakes[len(head):]


def rings(geometry):
    """Gives all closed lines of a polygon or of a group of polygons."""
    if geometry['type'] == 'Polygon':
        yield from geometry['coordinates']
    elif geometry['type'] == 'MultiPolygon':
        for polygon in geometry['coordinates']:
            yield from polygon


# For each fine row: the places where a line crosses its middle. Between an odd and an even crossing is ice. A
# hole in a polygon is one more line, thus it needs no special case. Each polygon has its own list, because two
# polygons may lie over each other.
total = [bytearray(W * FINE) for _ in range(H * FINE)]
shapes = 0
for source in sources:
    before = shapes
    for feature in json.load(open(source, encoding='utf-8'))['features']:
        if not feature['geometry']:
            continue
        crossings = {}
        for ring in rings(feature['geometry']):
            for (x0, y0, *_), (x1, y1, *_) in zip(ring, ring[1:]):
                a, b = (90 - y0) / 180 * H * FINE, (90 - y1) / 180 * H * FINE
                if a == b:
                    continue
                p, q = (x0 + 180) / 360 * W * FINE, (x1 + 180) / 360 * W * FINE
                if a > b:
                    a, b, p, q = b, a, q, p
                # The middles of the rows between a and b
                for row in range(max(int(a + .5), 0), min(int(b + .5), H * FINE)):
                    crossings.setdefault(row, []).append(p + (q - p) * (row + .5 - a) / (b - a))
        shapes += bool(crossings)
        for row, xs in crossings.items():
            xs.sort()
            line = total[row]
            for left, right in zip(xs[::2], xs[1::2]):
                i, j = max(int(left + .5), 0), min(int(right + .5), W * FINE)
                if j > i:
                    line[i:j] = b'\1' * (j - i)

    if shapes == before:
        sys.exit(source + ' has no outlines')

# The mean of the samples of each pixel
pixels = []
for j in range(H):
    part = total[j * FINE:(j + 1) * FINE]
    if not any(any(r) for r in part):
        pixels.append(bytes(W))
        continue
    count = [0] * W
    for r in part:
        for i in range(W):
            count[i] += sum(r[i * FINE:(i + 1) * FINE])
    pixels.append(bytes(min(255, c * 255 // (FINE * FINE)) for c in count))


def chunk(name, data):
    """One part of a PNG file: its length, its name, the data and a check sum."""
    return struct.pack('>I', len(data)) + name + data + struct.pack('>I', zlib.crc32(name + data))


# "Up" filter: each row holds the difference to the row above it. Large areas become zero and pack well.
raw, above = [], bytes(2 * W)
for j, ice in enumerate(pixels):
    row = bytearray(2 * W)
    row[::2], row[1::2] = ice, lakes[j * W:(j + 1) * W]
    raw.append(b'\2' + bytes((a - b) & 255 for a, b in zip(row, above)))
    above = row
with open(out, 'wb') as f:
    f.write(b'\x89PNG\r\n\x1a\n')
    f.write(chunk(b'IHDR', struct.pack('>2I5B', W, H, 8, 4, 0, 0, 0)))
    f.write(chunk(b'IDAT', zlib.compress(b''.join(raw), 9)))
    f.write(chunk(b'IEND', b''))
print('%d outlines -> %s, %d bytes' % (shapes, out, os.path.getsize(out)))
