"""A reader for NetCDF version 3 "classic" files, with no outside package.

The format is published by Unidata. A file is a header and then the data. The header names the
dimensions, the global attributes and the variables. Every item is big endian and padded to four
bytes. Variables with no record dimension sit one after another at a fixed place. Record variables
share one block for each record.
"""
import struct, sys

NC_BYTE, NC_CHAR, NC_SHORT, NC_INT, NC_FLOAT, NC_DOUBLE = 1, 2, 3, 4, 5, 6
SIZE = {NC_BYTE: 1, NC_CHAR: 1, NC_SHORT: 2, NC_INT: 4, NC_FLOAT: 4, NC_DOUBLE: 8}
CODE = {NC_BYTE: 'b', NC_CHAR: 'c', NC_SHORT: 'h', NC_INT: 'i', NC_FLOAT: 'f', NC_DOUBLE: 'd'}


class Reader:
    def __init__(self, path):
        self.b = open(path, 'rb').read()
        self.p = 0
        magic = self.b[:3]
        if magic != b'CDF':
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

    def name(self):
        n = self.i4()
        s = self.b[self.p:self.p + n].decode('utf-8', 'replace')
        self.p += (n + 3) // 4 * 4
        return s

    def values(self, t, n):
        if t == NC_CHAR:
            s = self.b[self.p:self.p + n].decode('utf-8', 'replace')
            self.p += (n + 3) // 4 * 4
            return s
        v = list(struct.unpack_from('>%d%s' % (n, CODE[t]), self.b, self.p))
        self.p += (n * SIZE[t] + 3) // 4 * 4
        return v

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
    def read(self, nm):
        v = self.vars[nm]
        n = 1
        for s in v['shape']:
            n *= max(1, s)
        if v['shape'] and v['shape'][0] == 0:  # a record variable
            n = n // max(1, v['shape'][0]) if v['shape'][0] else n
            raise ValueError('record variables are not needed here')
        t = v['type']
        return list(struct.unpack_from('>%d%s' % (n, CODE[t]), self.b, v['begin']))


if __name__ == '__main__':
    r = Reader(sys.argv[1])
    print('dims  ', r.dims)
    for k, v in r.vars.items():
        print('var   ', k, v['shape'], 'type', v['type'], 'begin', v['begin'],
              {a: b for a, b in v['atts'].items() if a in
               ('units', 'scale_factor', 'add_offset', 'missing_value', '_FillValue', 'long_name')})
