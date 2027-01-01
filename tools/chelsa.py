"""Gets a small version of a CHELSA climate map without the download of the large files.

CHELSA is a map of the climate with cells of 1 km (Karger and others, 2017, https://www.chelsa-climate.org, licence
CC0). The twelve months of one variable need about 2 GB. But each file is a "cloud optimised" TIFF: after the large
picture it also holds smaller ones, each with half of the width. And the server sends any part of a file when the
program asks for a range of bytes. Thus 1 to 3 MB are sufficient.

Use: chelsa.py VARIABLE WIDTH OUT
     VARIABLE  pr = rain and snow in 0.1 mm for each month, hurs = relative humidity in 0.01 %
     WIDTH     how many pixels for the 360 degrees: 675 or 1350
     OUT       12 maps, one after the other, with 16 bits for each pixel (little endian). Column 0 starts at 180
               degrees west, and row 0 at 84 degrees north.

Only the standard library of Python is necessary.
"""
import array, concurrent.futures as jobs, struct, sys, time, urllib.request, zlib

URL = ('https://zhc-c.s3.cloud.switch.ch/chelsa02/chelsa/global/climatologies/%s/1981-2010/'
       'CHELSA_%s_%02d_1981-2010_V.2.1.tif')
TILE = 512  # a picture in these files is a wall of square tiles


def part(variable, month, start, size):
    """Gets `size` bytes of one file. The server sometimes refuses, thus the function tries five times."""
    url = URL % (variable, variable, month)
    for go in range(5):
        try:
            ask = urllib.request.Request(url, headers={'Range': 'bytes=%d-%d' % (start, start + size - 1)})
            with urllib.request.urlopen(ask, timeout=60) as answer:
                data = answer.read() if answer.status == 206 else b''  # 206 = "here is the part"
            if len(data) == size:
                return data
        except OSError:
            pass
        time.sleep(3)
    sys.exit('the server did not send a part of ' + url)


def directory(variable, month, width):
    """Finds the small picture with this width. Gives its height and the place of each of its tiles.

    A TIFF is a chain of directories, one for each picture. A directory is a list of numbered entries: 256 = width,
    257 = height, 324 and 325 = start and length of the tiles. Files over 4 GB ("BigTIFF") use longer numbers.
    """
    head = part(variable, month, 0, 65536)
    big = head[:4] == b'II+\0'
    if not big and head[:4] != b'II*\0':
        sys.exit('CHELSA has changed the form of its files')
    kinds = {3: ('H', 2), 4: ('I', 4), 16: ('Q', 8)}  # the kinds of whole numbers, and their bytes
    at = struct.unpack_from('<Q', head, 8)[0] if big else struct.unpack_from('<I', head, 4)[0]
    while at:
        count = struct.unpack_from('<Q' if big else '<H', head, at)[0]
        first, step, room = (at + 8, 20, 8) if big else (at + 2, 12, 4)
        entry = {}
        for n in range(count):
            here = first + step * n
            tag, kind = struct.unpack_from('<HH', head, here)
            size, value = struct.unpack_from('<QQ' if big else '<II', head, here + 4)
            if kind in kinds:  # a short list stands in the entry itself, and a long one somewhere else
                inside = kinds[kind][1] * size <= room
                entry[tag] = struct.unpack_from('<%d%s' % (size, kinds[kind][0]), head,
                                                here + step - room if inside else value)
        if entry[256][0] == width:
            # 259 = the packing (5 = LZW, 8 = Deflate), 317 = 2: each pixel holds the step from the pixel before it
            if entry[259][0] not in (5, 8) or entry[317][0] != 2 or entry[322][0] != TILE or entry[258][0] != 16:
                sys.exit('CHELSA has changed the packing of its files')
            return entry[257][0], list(zip(entry[324], entry[325]))
        at = struct.unpack_from('<Q' if big else '<I', head, first + step * count)[0]
    sys.exit('no picture with the width %d' % width)


def lzw(data):
    """Opens LZW packing. Each code stands for a row of bytes that came before, and the list of rows grows."""
    out, rows, bits, store, held, last = bytearray(), [], 9, 0, 0, None
    for byte in data:
        store, held = (store << 8) | byte, held + 8
        if held < bits:
            continue
        held -= bits
        code = store >> held
        store &= (1 << held) - 1
        if code == 256:  # start again with an empty list
            rows, bits, last = [bytes([n]) for n in range(256)] + [b'', b''], 9, None
            continue
        if code == 257:  # the end
            break
        if last is None:
            row = rows[code]
        else:
            row = rows[code] if code < len(rows) else last + last[:1]
            rows.append(last + row[:1])
        out += row
        last = row
        bits = 12 if len(rows) >= 2047 else 11 if len(rows) >= 1023 else 10 if len(rows) >= 511 else 9
    return bytes(out)


def main(variable, width, path):
    with jobs.ThreadPoolExecutor(6) as pool:  # six questions at the same time
        pictures = list(pool.map(lambda month: directory(variable, month, width), range(1, 13)))
        wanted = [(month, n, start, size) for month, (_, tiles) in enumerate(pictures)
                  for n, (start, size) in enumerate(tiles)]
        print('%s: %d parts, %.1f MB' % (variable, len(wanted), sum(w[3] for w in wanted) / 1e6), flush=True)
        packed = list(pool.map(lambda w: part(variable, w[0] + 1, w[2], w[3]), wanted))
    height = pictures[0][0]
    across = (width + TILE - 1) // TILE  # tiles side by side
    out = array.array('H', bytes(2 * 12 * height * width))
    for (month, n, _, _), data in zip(wanted, packed):
        raw = zlib.decompress(data) if data[0] == 0x78 else lzw(data)
        left, top = n % across * TILE, n // across * TILE
        for y in range(min(TILE, height - top)):
            value, row = 0, struct.unpack_from('<%dH' % TILE, raw, y * 2 * TILE)
            at = (month * height + top + y) * width + left
            for x in range(min(TILE, width - left)):
                value = (value + row[x]) & 0xffff  # the sum of all steps
                out[at + x] = value
    if sys.byteorder == 'big':
        out.byteswap()
    with open(path, 'wb') as f:
        f.write(out.tobytes())


if __name__ == '__main__':
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(sys.argv[1], int(sys.argv[2]), sys.argv[3])
