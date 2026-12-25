"""Turns two measured climate files into one small file that the game reads.

in : the NOAA OISST v2 sea surface temperature climatology (1 degree, 12 months)
     the NASA GPCP rainfall climatology (2.5 degrees, 12 months)
out: data/earth_climate.bin

Both come out on the same plan: row 0 is the row next to the north pole, column 0 starts at 0 degrees
east, and every number is a 16 bit whole number. -32768 marks a cell with no measurement.
"""
import struct, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from nc3 import Reader

sstFile, rainFile, out = sys.argv[1], sys.argv[2], sys.argv[3]
NONE = -32768

# ---- sea surface temperature ---------------------------------------------------------------------
r = Reader(sstFile)
raw = r.read('sst')                       # 12 x 180 x 360, hundredths of a degree, 32767 = land
lat = r.read('lat')
assert lat[0] > 0, 'the file must start at the north'
sst = [NONE if v == 32767 else max(-32767, min(32767, v)) for v in raw]
good = [v for v in sst if v != NONE]
print('sst  cells %d  sea %d  mean %.2f C  min %.2f  max %.2f'
      % (len(sst), len(good), sum(good) / len(good) / 100, min(good) / 100, max(good) / 100))

# ---- rainfall ------------------------------------------------------------------------------------
r = Reader(rainFile)
raw = r.read('precip')                    # 12 x 72 x 144, mm a day, about -1e37 where it is missing
lat = r.read('lat')
assert lat[0] < 0, 'the file must start at the south'
rain = []
for m in range(12):
    for j in range(71, -1, -1):           # turn it over, thus the north comes first
        for i in range(144):
            v = raw[(m * 72 + j) * 144 + i]
            rain.append(NONE if v < -1e30 else max(0, min(32767, int(round(v * 100)))))
good = [v for v in rain if v != NONE]
print('rain cells %d  good %d  mean %.3f mm/day  max %.2f'
      % (len(rain), len(good), sum(good) / len(good) / 100, max(good) / 100))

with open(out, 'wb') as f:
    f.write(b'QCC1')
    f.write(struct.pack('<5i', 12, 360, 180, 144, 72))
    f.write(struct.pack('<%dh' % len(sst), *sst))
    f.write(struct.pack('<%dh' % len(rain), *rain))
print('wrote', out, os.path.getsize(out), 'bytes')
