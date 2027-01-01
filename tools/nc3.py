"""A reader for NetCDF version 3 "classic" files, with no outside package.

The format is published by Unidata. A file is a header and then the data. The header names the
dimensions, the global attributes and the variables. Every item is big endian and padded to four
bytes. Variables with no record dimension sit one after another at a fixed place. Record variables
share one block for each record: the first record of all of them comes first, then the second, and so on.
"""
import gzip, struct, sys

NC_BYTE, NC_CHAR, NC_SHORT, NC_INT, NC_FLOAT, NC_DOUBLE = 1, 2, 3, 4, 5, 6
SIZE = {NC_BYTE: 1, NC_CHAR: 1, NC_SHORT: 2, NC_INT: 4, NC_FLOAT: 4, NC_DOUBLE: 8}
CODE = {NC_BYTE: 'b', NC_CHAR: 'c', NC_SHORT: 'h', NC_INT: 'i', NC_FLOAT: 'f', NC_DOUBLE: 'd'}


class Reader:
    def __init__(self, path):
        self.b = open(path, 'rb').read()
        if self.b[:2] == b'\x1f\x8b':  # a packed file (.gz)
            self.b = gzip.decompress(self.b)
        self.p = 0
        # The byte after the letters is the version. 2 and 5 have longer numbers, which this reader does not know.
        if self.b[:4] != b'CDF\1':
            raise ValueError('not a NetCDF classic file')
        self.p = 4
        self.numrecs = self.i4()
        self.dims = self._dims()
        self.gatts = self._atts()
        self.vars = self._vars()

    # ---- small readers -------------------------------------------------------------------------
    def i4(self):
        v = struct.unpack_from('>i', self.b, self.p)[0]
        self.p += 4
        return v

    def skip(self, n):
        """Goes n bytes on, in steps of four, and gives the old place. In a damaged file n can be anything."""
        if n < 0 or self.p + n > len(self.b):
            raise ValueError('the file is damaged')
        at = self.p
        self.p += (n + 3) // 4 * 4
        return at

    def name(self):
        n = self.i4()
        at = self.skip(n)
        return self.b[at:at + n].decode('utf-8', 'replace')

    def values(self, t, n):
        at = self.skip(n * SIZE[t])
        if t == NC_CHAR:
            return self.b[at:at + n].decode('utf-8', 'replace')
        return list(struct.unpack_from('>%d%s' % (n, CODE[t]), self.b, at))

    # ---- the three lists -----------------------------------------------------------------------
    def _dims(self):
        tag, n = self.i4(), self.i4()
        out = []
        for _ in range(n):
            out.append((self.name(), self.i4()))
        return out

    def _atts(self):
        tag, n = self.i4(), self.i4()
        out = {}
        for _ in range(n):
            k = self.name()
            t = self.i4()
            out[k] = self.values(t, self.i4())
        return out

    def _vars(self):
        tag, n = self.i4(), self.i4()
        out = {}
        for _ in range(n):
            nm = self.name()
            nd = self.i4()
            dims = [self.i4() for _ in range(nd)]
            atts = self._atts()
            t = self.i4()
            vsize = self.i4()
            begin = self.i4()  # 32 bit offset in version 1
            out[nm] = dict(dims=dims, atts=atts, type=t, size=vsize, begin=begin,
                           shape=[self.dims[d][1] for d in dims])
        return out

    # ---- one whole variable, as a flat list ----------------------------------------------------
    def record(self, v):
        """True for a variable whose first dimension can grow (its length in the header is 0)."""
        return bool(v['shape']) and v['shape'][0] == 0

    def read(self, nm, first=0, count=None):
        """Reads a variable. `first` and `count` choose records, thus a long file need not be read whole."""
        v = self.vars[nm]
        t = v['type']
        n = 1
        for s in v['shape'][1:] if self.record(v) else v['shape']:
            n *= max(1, s)
        if not self.record(v):
            return list(struct.unpack_from('>%d%s' % (n, CODE[t]), self.b, v['begin']))
        # The step from one record to the next is the size of all record variables together. When the file has
        # only one of them, its records stand without a gap.
        many = [w for w in self.vars.values() if self.record(w)]
        step = sum(w['size'] for w in many) if len(many) > 1 else n * SIZE[t]
        if count is None:
            count = self.numrecs - first
        out = []
        for r in range(first, first + count):
            out += struct.unpack_from('>%d%s' % (n, CODE[t]), self.b, v['begin'] + r * step)
        return out


if __name__ == '__main__':
    r = Reader(sys.argv[1])
    print('dims  ', r.dims, 'records', r.numrecs)
    for k, v in r.vars.items():
        print('var   ', k, v['shape'], 'type', v['type'], 'begin', v['begin'],
              {a: b for a, b in v['atts'].items() if a in
               ('units', 'scale_factor', 'add_offset', 'missing_value', '_FillValue', 'long_name')})
