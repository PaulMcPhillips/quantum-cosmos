// Converts public map files of NASA, USGS and NOAA into the textures of the game.
//
//   maptool height OUT.png WIDTH HEIGHT FORMAT IN [scale=1]
//       FORMAT: le or be = plain 16-bit numbers, tif = GeoTIFF without compression, nc = NetCDF classic.
//       The result is a 16-bit grey PNG. Pixel value = height in metres + 32768.
//       When OUT ends with .bin, the result is the same numbers without the PNG format.
//   maptool colour OUT.jpg WIDTH HEIGHT IN [shift=.5] [fill=1] [sat=.5] [gain=1] [gamma=1] [ramp=r,g,b,...]
//       shift = part of the width by which the map must turn, so that longitude 0 is in the centre.
//       fill = paint the areas that no spacecraft photographed. ramp = colours for dark to bright pixels.
//   maptool grey OUT.jpg WIDTH HEIGHT IN [quality=85]
//       A smaller copy without colours. Each new pixel is the mean of the old pixels below it.
//   maptool ice OUT.jpg SIZE IN
//       Makes a closed tile of pack ice from a square satellite picture, see ice().
//   maptool ground OUT.jpg WIDTH HEIGHT DAYMAP MONTH...
//       The ground below the snow of the colour map, from the pictures of 12 months, see ground().
//   maptool lakes OUT.pgm WIDTH HEIGHT DAYMAP HEIGHT.png
//       Marks the water that belongs to lakes, see lakes(). tools/make_glaciers.py needs this map.
//
// tools/fetch-seasons.ps1 uses the last three commands.
//
// All maps have the same projection: each pixel column is one longitude, each row is one latitude.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../third_party/stb_image.h"
#include "../third_party/stb_image_write.h"

// A picture with any number of channels. Floats prevent rounding errors between the steps.
struct Image {
    int w = 0, h = 0, n = 0;
    std::vector<float> v;

    float &at(int x, int y, int c) { return v[(size_t(y) * w + x) * n + c]; }
};

[[noreturn]] static void stop(const std::string &why) { // prints the reason and stops the program
    fprintf(stderr, "maptool: %s\n", why.c_str());
    std::exit(1);
}

static std::vector<uint8_t> readFile(const std::string &name) { // the complete file as bytes
    FILE *f = fopen(name.c_str(), "rb");
    if (!f) stop("cannot open " + name);
    std::vector<uint8_t> d;
    _fseeki64(f, 0, SEEK_END);
    d.resize(size_t(_ftelli64(f)));
    _fseeki64(f, 0, SEEK_SET);
    if (fread(d.data(), 1, d.size(), f) != d.size()) stop("cannot read " + name);
    fclose(f);
    return d;
}

// Makes a picture smaller. Each new pixel is the mean of the old pixels below it, thus small craters do
// not flicker. The work is done row by row, because the largest source has 265 million pixels.
template <class Row>
static Image shrink(int sw, int sh, int n, int w, int h, Row row) {
    Image o{w, h, n, std::vector<float>(size_t(w) * h * n)};
    std::vector<float> line(size_t(sw) * n), weight(size_t(w) * h);
    for (int y = 0; y < sh; ++y) {
        row(y, line.data()); // NaN marks a pixel without data
        int oy = std::min(h - 1, int(int64_t(y) * h / sh));
        for (int x = 0; x < sw; ++x) {
            if (std::isnan(line[size_t(x) * n])) continue;
            int ox = std::min(w - 1, int(int64_t(x) * w / sw));
            for (int c = 0; c < n; ++c) o.at(ox, oy, c) += line[size_t(x) * n + c];
            weight[size_t(oy) * w + ox] += 1;
        }
    }
    for (size_t i = 0; i < weight.size(); ++i)
        for (int c = 0; c < n; ++c) o.v[i * n + c] = weight[i] > 0 ? o.v[i * n + c] / weight[i] : NAN;
    return o;
}

// Fills the pixels without data ("pull-push" method). First it makes smaller and smaller pictures from the
// known pixels only. Then it goes back to the large picture and takes the unknown pixels from the small one.
static void fillGaps(Image &im) {
    bool gap = false;
    for (size_t i = 0; i < im.v.size(); i += im.n) gap |= std::isnan(im.v[i]);
    if (!gap || im.w < 2 || im.h < 2) return;
    Image s{(im.w + 1) / 2, (im.h + 1) / 2, im.n, {}};
    s.v.assign(size_t(s.w) * s.h * s.n, NAN);
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x) {
            float sum[4]{}, k = 0;
            for (int q = 0; q < 4; ++q) {
                int px = std::min(im.w - 1, 2 * x + (q & 1)), py = std::min(im.h - 1, 2 * y + (q >> 1));
                if (std::isnan(im.at(px, py, 0))) continue;
                for (int c = 0; c < im.n; ++c) sum[c] += im.at(px, py, c);
                ++k;
            }
            if (k > 0)
                for (int c = 0; c < im.n; ++c) s.at(x, y, c) = sum[c] / k;
        }
    fillGaps(s);
    for (int y = 0; y < im.h; ++y)
        for (int x = 0; x < im.w; ++x) {
            if (!std::isnan(im.at(x, y, 0))) continue;
            // bilinear value from the small picture, which gives a smooth area without blocks
            float fx = (x + .5f) / 2 - .5f, fy = std::clamp((y + .5f) / 2 - .5f, 0.f, s.h - 1.f);
            int x0 = int(std::floor(fx)), y0 = int(fy), y1 = std::min(y0 + 1, s.h - 1);
            float ax = fx - x0, ay = fy - y0;
            int xa = (x0 + s.w) % s.w, xb = (x0 + 1) % s.w; // the map continues at the other side
            for (int c = 0; c < im.n; ++c)
                im.at(x, y, c) = (s.at(xa, y0, c) * (1 - ax) + s.at(xb, y0, c) * ax) * (1 - ay) +
                                 (s.at(xa, y1, c) * (1 - ax) + s.at(xb, y1, c) * ax) * ay;
        }
}

// ---------------------------------------------------------------- GeoTIFF without compression
struct Tiff {
    std::vector<uint8_t> d;
    int w = 0, h = 0, bits = 0, n = 1, rows = 1, planar = 1;
    std::vector<uint32_t> strip; // start of each strip of rows in the file

    // The file comes from the internet, and a download can end too early. Thus check each position.
    void check(size_t p, size_t bytes) const {
        if (p > d.size() || bytes > d.size() - p) stop("the TIFF file is damaged or not complete");
    }

    uint32_t u32(size_t p) const {
        check(p, 4);
        return d[p] | d[p + 1] << 8 | d[p + 2] << 16 | uint32_t(d[p + 3]) << 24;
    }

    uint32_t u16(size_t p) const {
        check(p, 2);
        return d[p] | d[p + 1] << 8;
    }

    explicit Tiff(const std::string &name) : d(readFile(name)) {
        if (d.size() < 8 || d[0] != 'I' || d[1] != 'I' || u16(2) != 42)
            stop(name + " is not a small TIFF file");
        size_t p = u32(4);
        int count = int(u16(p));
        for (int i = 0; i < count; ++i) { // the tags: number, type, count, value or position of the values
            size_t e = p + 2 + size_t(i) * 12;
            uint32_t tag = u16(e), type = u16(e + 2), c = u32(e + 4);
            size_t size = type == 3 ? 2 : 4, at = size * c > 4 ? u32(e + 8) : e + 8;
            if (c == 0) continue;
            auto value = [&](size_t k) { return type == 3 ? u16(at + k * 2) : u32(at + k * 4); };
            if (tag == 256) w = int(value(0));
            if (tag == 257) h = int(value(0));
            if (tag == 258) bits = int(value(0));
            if (tag == 259 && value(0) != 1) stop(name + " is compressed");
            if (tag == 277) n = int(value(0));
            if (tag == 278) rows = int(value(0));
            if (tag == 284) planar = int(value(0));
            if (tag == 273)
                for (uint32_t k = 0; k < c; ++k) strip.push_back(value(k));
        }
        if (rows <= 0 || rows > h) rows = h; // one strip has the complete picture
        if (w <= 0 || h <= 0 || w > 200000 || h > 200000 || n < 1 || n > 8 || (bits != 8 && bits != 16) ||
            strip.empty())
            stop(name + " has no picture that this tool can read");
    }

    // Position of the first byte of one row. With "planar" files, each colour has its own strips.
    size_t row(int y, int c) const {
        size_t per = (size_t(h) + rows - 1) / rows, bytes = size_t(w) * bits / 8 * (planar == 2 ? 1 : n),
               i = size_t(y / rows) + (planar == 2 ? per * c : 0);
        if (i >= strip.size()) stop("the TIFF file has not enough strips");
        size_t at = strip[i] + size_t(y % rows) * bytes;
        check(at, bytes);
        return at;
    }
};

// ---------------------------------------------------------------- PNG with 16 bits (stb writes only 8 bits)
static void writePng16(const std::string &name, int w, int h, const std::vector<uint16_t> &v) {
    // Each row starts with the number of its filter. A filter stores the difference to the neighbour pixels.
    // Differences are small numbers, thus the zlib compression works much better.
    size_t stride = size_t(w) * 2;
    std::vector<uint8_t> raw((stride + 1) * h), cur(stride), old(stride), best(stride), test(stride);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            cur[size_t(x) * 2] = uint8_t(v[size_t(y) * w + x] >> 8);
            cur[size_t(x) * 2 + 1] = uint8_t(v[size_t(y) * w + x]);
        }
        long bestSum = -1;
        int bestF = 0;
        for (int f = 1; f < 5; ++f) { // 1 left, 2 above, 3 mean, 4 Paeth
            long sum = 0;
            for (size_t i = 0; i < stride; ++i) {
                int a = i > 1 ? cur[i - 2] : 0, b = old[i], c = i > 1 ? old[i - 2] : 0, p = a + b - c;
                int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
                int guess = f == 1                 ? a
                            : f == 2               ? b
                            : f == 3               ? (a + b) / 2
                            : pa <= pb && pa <= pc ? a
                            : pb <= pc             ? b
                                                   : c;
                test[i] = uint8_t(cur[i] - guess);
                sum += std::abs(int(int8_t(test[i])));
            }
            if (bestSum < 0 || sum < bestSum) {
                bestSum = sum;
                bestF = f;
                best = test;
            }
        }
        raw[(stride + 1) * y] = uint8_t(bestF);
        memcpy(&raw[(stride + 1) * y + 1], best.data(), stride);
        old = cur;
    }
    int zn = 0;
    uint8_t *z = stbi_zlib_compress(raw.data(), int(raw.size()), &zn, 12);
    FILE *f = fopen(name.c_str(), "wb");
    if (!z || !f) stop("cannot write " + name);
    uint32_t table[256];
    for (uint32_t i = 0; i < 256; ++i) { // the checksum that PNG demands (CRC-32)
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        table[i] = c;
    }
    auto chunk = [&](const char *type, const uint8_t *data, uint32_t n) {
        uint32_t c = 0xFFFFFFFFu;
        auto add = [&](const uint8_t *p, size_t m) {
            for (size_t i = 0; i < m; ++i) c = table[(c ^ p[i]) & 255] ^ (c >> 8);
        };
        auto big = [&](uint32_t x) {
            uint8_t b[4]{uint8_t(x >> 24), uint8_t(x >> 16), uint8_t(x >> 8), uint8_t(x)};
            fwrite(b, 1, 4, f);
        };
        big(n);
        add(reinterpret_cast<const uint8_t *>(type), 4);
        add(data, n);
        fwrite(type, 1, 4, f);
        if (n) fwrite(data, 1, n, f);
        big(~c);
    };
    const uint8_t sign[8]{137, 80, 78, 71, 13, 10, 26, 10};
    fwrite(sign, 1, 8, f);
    uint8_t head[13]{uint8_t(w >> 24), uint8_t(w >> 16), uint8_t(w >> 8), uint8_t(w), uint8_t(h >> 24),
                     uint8_t(h >> 16), uint8_t(h >> 8),  uint8_t(h),      16,         0}; // 16 bits, grey
    chunk("IHDR", head, 13);
    chunk("IDAT", z, uint32_t(zn));
    chunk("IEND", nullptr, 0);
    fclose(f);
    free(z);
}

static int height(const std::string &out, int w, int h, const std::string &format, const std::string &in,
                  float scale) {
    Image im;
    auto le = [](const uint8_t *p) { return float(int16_t(p[0] | p[1] << 8)); };
    auto be = [](const uint8_t *p) { return float(int16_t(p[1] | p[0] << 8)); };
    auto known = [](float v) { return v <= -32767 ? NAN : v; }; // the files mark gaps with the lowest number
    if (format == "tif") {
        Tiff t(in);
        if (t.bits != 16 || t.n != 1) stop(in + " has no 16-bit heights");
        im = shrink(t.w, t.h, 1, w, h, [&](int y, float *o) {
            const uint8_t *p = &t.d[t.row(y, 0)];
            for (int x = 0; x < t.w; ++x) o[x] = known(le(p + size_t(x) * 2));
        });
    } else if (format == "nc") {
        // ETOPO1 from the ERDDAP server: 5401 x 2701 numbers at the end of the file, the south comes first.
        // The numbers belong to the corners of the cells, thus the picture lies half a pixel too far to the
        // north and to the east. The game knows this (heightShift in engine/render/planet.cpp). Change both
        // places or none.
        auto d = readFile(in);
        const int sw = 5401, sh = 2701;
        size_t bytes = (size_t(sw) * sh * 2 + 3) / 4 * 4;
        if (d.size() < bytes || memcmp(d.data(), "CDF", 3)) stop(in + " is not the expected NetCDF file");
        size_t start = d.size() - bytes;
        im = shrink(sw - 1, sh, 1, w, h, [&](int y, float *o) {
            const uint8_t *p = &d[start + size_t(sh - 1 - y) * sw * 2];
            for (int x = 0; x < sw - 1; ++x) o[x] = known(be(p + size_t(x) * 2));
        });
    } else {
        auto d = readFile(in);
        int sw = int(std::lround(std::sqrt(double(d.size())))), sh = sw / 2; // width x width / 2 x 2 bytes
        if (sw < 2 || size_t(sw) * sh * 2 != d.size()) stop(in + " has an unexpected size");
        im = shrink(sw, sh, 1, w, h, [&](int y, float *o) {
            const uint8_t *p = &d[size_t(y) * sw * 2];
            for (int x = 0; x < sw; ++x)
                o[x] = known(format == "be" ? be(p + size_t(x) * 2) : le(p + size_t(x) * 2));
        });
    }
    fillGaps(im);
    float lo = 1e9f, hi = -1e9f;
    std::vector<uint16_t> v(im.v.size());
    for (size_t i = 0; i < v.size(); ++i) {
        float m = im.v[i] * scale;
        lo = std::min(lo, m);
        hi = std::max(hi, m);
        v[i] = uint16_t(std::clamp(std::lround(m + 32768), 0l, 65535l));
    }
    if (out.size() > 4 && out.substr(out.size() - 4) == ".bin") { // plain numbers for the physics library
        FILE *f = fopen(out.c_str(), "wb");
        if (!f || fwrite(v.data(), 2, v.size(), f) != v.size()) stop("cannot write " + out);
        fclose(f);
        return 0;
    }
    writePng16(out, w, h, v);
    printf("%s: %.0f to %.0f m\n", out.c_str(), lo, hi);
    return 0;
}

// A simple smooth random field for the painted areas. It repeats at the left and right side of the map. A
// closed field repeats at the top and at the bottom too.
static float cloudNoise(float x, float y, int wrap, bool closed = false) {
    auto rnd = [](int a, int b) {
        uint32_t k = uint32_t(a) * 374761393u + uint32_t(b) * 668265263u;
        k = (k ^ (k >> 13)) * 1274126177u;
        return float((k ^ (k >> 16)) & 0xffff) / 65535;
    };
    int xi = int(std::floor(x)), yi = int(std::floor(y));
    float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
    int a = (xi % wrap + wrap) % wrap, b = (a + 1) % wrap;
    int c = closed ? (yi % wrap + wrap) % wrap : yi, d = closed ? (c + 1) % wrap : yi + 1;
    return (rnd(a, c) * (1 - fx) + rnd(b, c) * fx) * (1 - fy) + (rnd(a, d) * (1 - fx) + rnd(b, d) * fx) * fy;
}

static int colour(const std::string &out, int w, int h, const std::string &in,
                  std::map<std::string, std::vector<float>> opt) {
    auto get = [&](const char *k, float d) { return opt.count(k) ? opt[k][0] : d; };
    Image im;
    bool fill = get("fill", 0) > 0;
    // A pixel is "not photographed" when it is black. JPEG files have small errors near the black areas.
    auto mark = [&](float *o, int n) {
        if (fill && o[0] <= 5 && (n < 3 || (o[1] <= 5 && o[2] <= 5))) o[0] = NAN;
    };
    auto head = readFile(in);
    bool tif = head.size() > 3 && head[0] == 'I' && head[1] == 'I';
    head = {};
    if (tif) {
        Tiff t(in);
        if (t.bits != 8) stop(in + " has no 8-bit colours");
        im = shrink(t.w, t.h, 3, w, h, [&](int y, float *o) {
            for (int x = 0; x < t.w; ++x, o += 3) {
                for (int c = 0; c < 3; ++c) {
                    int k = t.n >= 3 ? c : 0;
                    o[c] = t.d[t.row(y, t.planar == 2 ? k : 0) + (t.planar == 2 ? x : size_t(x) * t.n + k)];
                }
                mark(o, 3);
            }
        });
    } else {
        int sw, sh, sn;
        stbi_uc *d = stbi_load(in.c_str(), &sw, &sh, &sn, 3);
        if (!d) stop("cannot read " + in);
        im = shrink(sw, sh, 3, w, h, [&](int y, float *o) {
            const stbi_uc *p = d + size_t(y) * sw * 3;
            for (int x = 0; x < sw; ++x, o += 3) {
                for (int c = 0; c < 3; ++c) o[c] = p[size_t(x) * 3 + c];
                mark(o, 3);
            }
        });
        stbi_image_free(d);
    }
    std::vector<char> painted(size_t(w) * h);
    if (fill) {
        for (int pass = 0; pass < 4; ++pass) { // also remove the dark border of the black areas
            auto old = im.v;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    for (int q = 0; q < 4; ++q) {
                        int nx = (x + (q == 0) - (q == 1) + w) % w,
                            ny = std::clamp(y + (q == 2) - (q == 3), 0, h - 1);
                        if (std::isnan(old[(size_t(ny) * w + nx) * 3])) im.at(x, y, 0) = NAN;
                    }
        }
        for (size_t i = 0; i < painted.size(); ++i) painted[i] = std::isnan(im.v[i * 3]);
        fillGaps(im);
    }
    float sat = get("sat", 1), gain = get("gain", 1), gamma = get("gamma", 1), shift = get("shift", 0);
    auto ramp = opt.count("ramp") ? opt["ramp"] : std::vector<float>{};
    std::vector<uint8_t> o(size_t(w) * h * 3);
    int turn = int(std::lround(shift * w));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int sx = (x + turn) % w;
            float c[3];
            for (int k = 0; k < 3; ++k) c[k] = im.at(sx, y, k) / 255;
            if (painted[size_t(y) * w + sx]) { // the painted areas get weak spots, not a flat colour
                float s = 0, a = .5f;
                for (int f = 24; f <= 768; f *= 2, a *= .62f)
                    s += a * (cloudNoise(float(sx) * f / w, float(y) * f / w, f) - .5f);
                for (float &k : c) k *= 1 + s * .55f;
            }
            float l = c[0] * .2126f + c[1] * .7152f + c[2] * .0722f;
            for (float &k : c) k = l + (k - l) * sat;
            l = std::pow(std::clamp(l * gain, 0.f, 1.f), gamma);
            for (float &k : c) k = std::pow(std::clamp(k * gain, 0.f, 1.f), gamma);
            if (ramp.size() >= 6) { // grey maps get the colours that telescopes and spacecraft measured
                int steps = int(ramp.size() / 3) - 1;
                float p = std::clamp(l, 0.f, 1.f) * steps;
                int i = std::min(steps - 1, int(p));
                for (int k = 0; k < 3; ++k)
                    c[k] = ramp[i * 3 + k] + (ramp[i * 3 + 3 + k] - ramp[i * 3 + k]) * (p - i);
            }
            for (int k = 0; k < 3; ++k)
                o[(size_t(y) * w + x) * 3 + k] = uint8_t(std::lround(std::clamp(c[k], 0.f, 1.f) * 255));
        }
    if (!stbi_write_jpg(out.c_str(), w, h, 3, o.data(), 91)) stop("cannot write " + out);
    printf("%s: %d x %d\n", out.c_str(), w, h);
    return 0;
}

static int grey(const std::string &out, int w, int h, const std::string &in, int quality) {
    int sw, sh, sn;
    stbi_uc *d = stbi_load(in.c_str(), &sw, &sh, &sn, 1);
    if (!d) stop("cannot read " + in);
    const Image im = shrink(sw, sh, 1, w, h, [&](int y, float *o) {
        for (int x = 0; x < sw; ++x) o[x] = d[size_t(y) * sw + x];
    });
    stbi_image_free(d);
    std::vector<uint8_t> o(im.v.size());
    for (size_t i = 0; i < o.size(); ++i) o[i] = uint8_t(std::lround(im.v[i]));
    if (!stbi_write_jpg(out.c_str(), w, h, 1, o.data(), quality)) stop("cannot write " + out);
    printf("%s: %d x %d\n", out.c_str(), w, h);
    return 0;
}

// ---------------------------------------------------------------- Helpers for the snow and the ice
static float between(float a, float b, float t) { return a + (b - a) * t; }

// 0 below a, 1 above b, and a soft curve between them
static float soft(float a, float b, float x) {
    x = std::clamp((x - a) / (b - a), 0.f, 1.f);
    return x * x * (3 - 2 * x);
}

// Reads a curve that is given as points, and joins the points with straight lines.
template <size_t N>
static float curve(const float (&x)[N], const float (&y)[N], float at) {
    size_t i = 0;
    while (i + 2 < N && at > x[i + 1]) ++i;
    return between(y[i], y[i + 1], (at - x[i]) / (x[i + 1] - x[i]));
}

static Image readColours(const std::string &name, int w, int h) { // a picture in the wanted size, 0 to 255
    int sw, sh, sn;
    stbi_uc *d = stbi_load(name.c_str(), &sw, &sh, &sn, 3);
    if (!d) stop("cannot read " + name);
    if (w < 1) w = sw, h = sh;
    Image im = shrink(sw, sh, 3, w, h, [&](int y, float *o) {
        for (int i = 0; i < sw * 3; ++i) o[i] = d[size_t(y) * sw * 3 + i];
    });
    stbi_image_free(d);
    return im;
}

// ---------------------------------------------------------------- Pack ice
// Finds the way along the joint of two pictures where they agree best ("image quilting", Efros and Freeman,
// 2001). `cost` has one row for each step of the way. A step goes one row down and at most one column to the
// side. A closed way comes back to the column where it started. The result has the column for each row.
static std::vector<int> cheapestWay(const std::vector<float> &cost, int wide, bool closed) {
    const int rows = int(cost.size()) / wide;
    std::vector<float> sum(cost.size());
    std::vector<int8_t> step(cost.size());
    std::vector<int> best(rows);
    float least = 1e30f;
    for (int start = closed ? 8 : -1; start < (closed ? wide - 8 : 0); start += closed ? 6 : 1) {
        for (int u = 0; u < wide; ++u) sum[u] = start < 0 || u == start ? cost[u] : 1e9f;
        for (int v = 1; v < rows; ++v)
            for (int u = 0; u < wide; ++u) {
                const float *above = &sum[size_t(v - 1) * wide];
                int from = u;
                for (int q = std::max(u - 1, 0); q <= std::min(u + 1, wide - 1); ++q)
                    if (above[q] < above[from]) from = q;
                sum[size_t(v) * wide + u] = above[from] + cost[size_t(v) * wide + u];
                step[size_t(v) * wide + u] = int8_t(from - u);
            }
        // The end of the way: the cheapest column, or a column beside the start
        const float *last = &sum[size_t(rows - 1) * wide];
        int u = start < 0 ? 0 : start;
        const int from = start < 0 ? 0 : start - 1, to = start < 0 ? wide - 1 : start + 1;
        for (int q = from; q <= to; ++q)
            if (last[q] < last[u]) u = q;
        if (last[u] >= least) continue;
        least = last[u];
        for (int v = rows - 1; v >= 0; --v) {
            best[v] = u;
            u += step[size_t(v) * wide + u];
        }
    }
    return best;
}

// Makes a tile of pack ice from one satellite picture. The tile is closed: its left side fits its right side,
// and its top fits its bottom. Each pixel gets two numbers:
//     red             the order in which the ice opens. Where the sea has 90 % of ice, the pixels below 10 %
//                     are water. Each value has the same area, thus the picture always shows the right part
//                     of water
//     green and blue  the brightness of the winter ice: 1 = a white floe, less = young grey ice in a frozen
//                     crack
static int ice(const std::string &out, int size, const std::string &in) {
    const Image im = readColours(in, 0, 0);
    const int W = im.w, N = size, B = W - N; // B = how far the two sides of the picture lie over each other
    if (im.h != W || B < 32) stop("the picture must be a square that is larger than the tile");
    if (N < 128) stop("the tile needs at least 128 pixels");
    // NASA makes its pictures brighter, most of all the dark parts. This curve gives the reflectance back.
    static const float byte[] = {0, 110, 160, 210, 240, 255}, part[] = {0, .129f, .259f, .518f, .820f, 1.1f};
    std::vector<float> g(size_t(W) * W);
    for (size_t i = 0; i < g.size(); ++i) g[i] = curve(byte, part, im.v[i * 3 + 1]);

    // 1. The light changes slowly over the picture. Divide by the brightness of the white floes near each
    //    place: the value that 80 % of the pixels of a block do not reach, made smooth.
    const int K = 42, n = W / K;
    std::vector<float> white(size_t(n) * n), v;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
            v.clear();
            for (int y = 0; y < K; y += 2)
                for (int x = 0; x < K; x += 2) v.push_back(g[size_t(j * K + y) * W + i * K + x]);
            std::sort(v.begin(), v.end());
            white[size_t(j) * n + i] = v[size_t(v.size() * .8)];
            // Closed ice has a byte of 180 to 240 here. NASA sends black where the satellite saw nothing on
            // that day.
            if (white[size_t(j) * n + i] < curve(byte, part, 100.f))
                stop("the picture has places without ice or without data");
        }
    for (int pass = 0; pass < 3; ++pass) {
        const auto old = white;
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                float sum = 0, count = 0;
                for (int y = std::max(j - 1, 0); y <= std::min(j + 1, n - 1); ++y)
                    for (int x = std::max(i - 1, 0); x <= std::min(i + 1, n - 1); ++x, ++count)
                        sum += old[size_t(y) * n + x];
                white[size_t(j) * n + i] = std::max(sum / count, old[size_t(j) * n + i]);
            }
    }
    std::vector<float> tone(g.size());
    for (int y = 0; y < W; ++y)
        for (int x = 0; x < W; ++x) {
            const float fx = std::clamp(float(x) / K - .5f, 0.f, n - 1.001f),
                        fy = std::clamp(float(y) / K - .5f, 0.f, n - 1.001f);
            const int i = int(fx), j = int(fy);
            const float *p = &white[size_t(j) * n + i];
            const float here = between(between(p[0], p[1], fx - i), between(p[n], p[n + 1], fx - i), fy - j);
            tone[size_t(y) * W + x] = std::min(g[size_t(y) * W + x] / here, 1.05f);
        }

    // 2. Close the tile. Both joints follow the way where the two sides agree best, and prefer dark cracks.
    auto priceOf = [&](float a, float b, int u) {
        return std::fabs(a - b) + .02f * std::min(1.f, (a + b) / 2) + (u < 6 || u > B - 7 ? 9.f : 0.f);
    };
    std::vector<float> cost(size_t(W) * B), across(size_t(N) * W), closed(size_t(N) * N);
    for (int y = 0; y < W; ++y)
        for (int u = 0; u < B; ++u)
            cost[size_t(y) * B + u] = priceOf(tone[size_t(y) * W + u], tone[size_t(y) * W + u + N], u);
    const std::vector<int> side = cheapestWay(cost, B, false);
    for (int y = 0; y < W; ++y)
        for (int x = 0; x < N; ++x) {
            const float a = tone[size_t(y) * W + x];
            across[size_t(y) * N + x] =
                x < B ? between(tone[size_t(y) * W + x + N], a, soft(-1.5f, 1.5f, float(x - side[y]))) : a;
        }
    cost.assign(size_t(N) * B, 0);
    for (int x = 0; x < N; ++x)
        for (int u = 0; u < B; ++u)
            cost[size_t(x) * B + u] = priceOf(across[size_t(u) * N + x], across[size_t(u + N) * N + x], u);
    const std::vector<int> top = cheapestWay(cost, B, true);
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x) {
            const float a = across[size_t(y) * N + x];
            closed[size_t(y) * N + x] =
                y < B ? between(across[size_t(y + N) * N + x], a, soft(-1.5f, 1.5f, float(y - top[x]))) : a;
        }

    // The file is a JPEG, thus thin cracks are rows of dark points. The mean of nine pixels joins the points.
    {
        const auto old = closed;
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                float sum = 0;
                for (int q = 0; q < 9; ++q) {
                    static const float weight[] = {.07f, .12f, .07f, .12f, .24f, .12f, .07f, .12f, .07f};
                    sum += weight[q] * old[size_t((y + q / 3 - 1 + N) % N) * N + (x + q % 3 - 1 + N) % N];
                }
                closed[size_t(y) * N + x] = sum;
            }
    }

    // 3. The distance to the nearest crack, in pixels. Dark cracks open first, thus they start below zero.
    //    Two runs over the tile, one from each corner, carry the distance on. The tile is closed, thus they
    //    run three times.
    std::vector<float> d(closed.size());
    auto at = [&](int x, int y) -> float & { return d[size_t((y + N) % N) * N + (x + N) % N]; };
    // Some leads in the picture are 20 km wide, and young grey ice covers them. Such a lead must not open as
    // one block: the game repeats the tile, and the eye finds the same dark block at many places. In the
    // summer the real ice has groups of small ragged holes there. Thus a wide lead opens in small patches.
    // `thick` first counts how many pixels a pixel lies inside of its lead. Then the middle gives its number
    // to the edges, and the number falls slowly on the way. Thus the edges of a wide lead also know that it
    // is wide.
    std::vector<float> thick(closed.size());
    for (size_t i = 0; i < thick.size(); ++i) thick[i] = closed[i] < .9f ? 1e9f : 0.f;
    for (int run = 0; run < 6; ++run) // three times from the edges to the middle, and three times back
        for (int k = 0; k < 2 * N * N; ++k) { // forward over the tile, and back again
            const int q = k < N * N ? k : 2 * N * N - 1 - k, x = q % N, y = q / N, s = k < N * N ? N - 1 : 1;
            const float a = thick[size_t(y) * N + (x + s) % N], b = thick[size_t((y + s) % N) * N + x];
            if (run < 3)
                thick[q] = std::min({thick[q], a + 1, b + 1});
            else if (thick[q] > 0)
                thick[q] = std::max({thick[q], a - .3f, b - .3f});
        }
    for (size_t i = 0; i < d.size(); ++i) {
        const float crack = std::clamp((.965f - closed[i]) / .25f, 0.f, 1.f);
        const float wide = soft(4, 8, thick[i]) * soft(.1f, .4f, closed[i]); // 0 = a thin or a black crack
        float patch = 0; // noise of two sizes, 17 and 6 pixels, from 0 to 1. The small one makes ragged edges
        for (const int f : {61, 173})
            patch += .5f * cloudNoise(float(i % N) * f / N, float(i / N) * f / N, f, true);
        d[i] = crack > .05f ? -8 * crack * (1 - wide) + 42 * wide * (patch - .44f) : 1e9f;
        // In the winter the game shows the brightness and not the order. Most patches of a wide lead get the
        // white of the ice around it, thus only small grey pieces of the lead stay.
        closed[i] = between(closed[i], 1, wide * soft(.38f, .50f, patch));
    }
    auto pull = [&](int x, int y, int s) { // from the four neighbours on one side
        const int step[4][2] = {{-1, 0}, {0, -1}, {-1, -1}, {1, -1}};
        for (int q = 0; q < 4; ++q)
            at(x, y) = std::min(at(x, y), std::max(at(x + s * step[q][0], y + s * step[q][1]), 0.f) +
                                              (q < 2 ? 1 : 1.41f));
    };
    for (int run = 0; run < 3; ++run) {
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) pull(x, y, 1);
        for (int y = N - 1; y >= 0; --y)
            for (int x = N - 1; x >= 0; --x) pull(x, y, -1);
    }
    // A little noise of two sizes makes the edges of the open water rough.
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x)
            for (int f : {17, 171})
                at(x, y) +=
                    (cloudNoise(float(x) * f / N, float(y) * f / N, f, true) - .5f) * (f == 17 ? 5 : 2);

    // 4. From the distance to the order. First compare each pixel with the ones around it (windows of 128
    //    pixels), thus water opens in all parts of the tile. Then sort all pixels, thus each value has the
    //    same area.
    const int G = 16, cell = N / G;
    std::vector<std::vector<float>> window;
    for (int j = 0; j < G; ++j)
        for (int i = 0; i < G; ++i) {
            v.clear();
            for (int y = -cell; y < cell; y += 3)
                for (int x = -cell; x < cell; x += 3) v.push_back(at(i * cell + x, j * cell + y));
            std::sort(v.begin(), v.end());
            window.push_back(v);
        }
    std::vector<float> order(d.size());
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x) {
            const int i = x / cell, j = y / cell;
            auto rank = [&](int a, int b) {
                const auto &s = window[size_t(b % G) * G + a % G];
                return float(std::lower_bound(s.begin(), s.end(), at(x, y)) - s.begin()) / float(s.size());
            };
            const float fx = soft(0, 1, float(x) / cell - i), fy = soft(0, 1, float(y) / cell - j);
            order[size_t(y) * N + x] = between(between(rank(i, j), rank(i + 1, j), fx),
                                               between(rank(i, j + 1), rank(i + 1, j + 1), fx), fy);
        }
    std::vector<uint32_t> list(order.size());
    for (uint32_t i = 0; i < list.size(); ++i) list[i] = i;
    std::sort(list.begin(), list.end(),
              [&](uint32_t a, uint32_t b) { return order[a] < order[b] || (order[a] == order[b] && a < b); });
    std::vector<uint8_t> o(order.size() * 3);
    for (size_t k = 0; k < list.size(); ++k) o[size_t(list[k]) * 3] = uint8_t(k * 256 / list.size());
    for (size_t i = 0; i < closed.size(); ++i)
        o[i * 3 + 1] = o[i * 3 + 2] = uint8_t(std::lround(std::clamp(closed[i], 0.f, 1.f) * 255));
    // Above 90 the writer keeps the full size of the colour parts, thus the two numbers do not mix.
    if (!stbi_write_jpg(out.c_str(), N, N, 3, o.data(), 91)) stop("cannot write " + out);
    printf("%s: %d x %d\n", out.c_str(), N, N);
    return 0;
}

// ---------------------------------------------------------------- The ground below the snow
// The colour map of the Earth shows the snow of one day in the late spring. The game draws the snow of each
// day itself, thus it must know the ground below. NASA has one picture for each month of 2004 (Blue Marble
// Next Generation). Of the 12 colours of a pixel, the second darkest is ground without snow. (The darkest one
// can be the shadow of a cloud.)
//
// The result has real colours only where the colour map is white, and near such places. All other places get
// a smooth colour from their neighbours. The game never shows them, and the file becomes small.
static int ground(const std::string &out, int w, int h, const std::string &day,
                  const std::vector<std::string> &months) {
    // The curve of the Blue Marble from the byte of the file to the reflectance (Stoeckli and others, 2005,
    // table 1)
    static const float byte[] = {0,   20,  40,  60,  80,  100, 120, 140, 160,
                                 179, 200, 210, 220, 230, 240, 250, 255},
                       part[] = {0,    .025f, .049f, .074f, .099f, .126f, .153f, .183f, .215f,
                                 .25f, .297f, .326f, .36f,  .407f, .496f, .941f, 1};
    auto linear = [](float v) { return v > .04045f ? std::pow((v + .055f) / 1.055f, 2.4f) : v / 12.92f; };
    auto coded = [](float v) { return v > .0031308f ? 1.055f * std::pow(v, 1 / 2.4f) - .055f : 12.92f * v; };
    // White is bright in all colours, and as blue as it is red. Sand and dry grass are yellow. In the north
    // the brightness alone decides. The shader uses the same rules (see bare() in shaders/planet.frag).
    auto whiteness = [](float r, float g, float b) {
        return soft(.09f, .30f, std::min({r, g, b})) * soft(.78f, .92f, b / std::max(r, 1e-4f));
    };
    const size_t n = size_t(w) * h;
    std::vector<uint8_t> wanted(n);
    {
        const Image d = readColours(day, w, h);
        for (size_t i = 0; i < n; ++i) {
            const float r = linear(d.v[i * 3] / 255), g = linear(d.v[i * 3 + 1] / 255),
                        b = linear(d.v[i * 3 + 2] / 255);
            const float z = std::cos((i / w + .5f) / h * 3.14159265f); // the sine of the latitude
            // South of 60 degrees the land is white all year, thus the game does not need the ground there.
            wanted[i] = z > -.87f && (whiteness(r, g, b) > .01f ||
                                      soft(.15f, .25f, std::min(r, g)) * soft(.80f, .84f, z) > .01f);
        }
    }
    // Makes the marked areas larger by one pixel in each pass
    auto widen = [&](std::vector<uint8_t> &m, int passes) {
        for (int pass = 0; pass < passes; ++pass) {
            const auto old = m;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    const size_t row = size_t(y) * w;
                    m[row + x] = old[row + x] | old[row + (x + 1) % w] | old[row + (x + w - 1) % w] |
                                 old[size_t(std::max(y - 1, 0)) * w + x] |
                                 old[size_t(std::min(y + 1, h - 1)) * w + x];
                }
        }
    };
    widen(wanted, 8);
    std::vector<std::vector<uint8_t>> all;
    for (const std::string &m : months) { // bytes, because 12 pictures of floats need 1.2 GB
        const Image im = readColours(m, w, h);
        all.emplace_back(im.v.size());
        for (size_t i = 0; i < im.v.size(); ++i) all.back()[i] = uint8_t(std::lround(im.v[i]));
    }
    Image o{w, h, 3, std::vector<float>(n * 3)};
    std::vector<uint8_t> useless(n);
    for (size_t i = 0; i < n; ++i) {
        std::vector<std::pair<int, int>> light;
        for (int m = 0; m < int(all.size()); ++m)
            light.push_back({3 * all[m][i * 3] + 6 * all[m][i * 3 + 1] + all[m][i * 3 + 2], m});
        std::sort(light.begin(), light.end());
        const uint8_t *p = &all[light[std::min<size_t>(1, light.size() - 1)].second][i * 3];
        const float r = curve(byte, part, p[0]), g = curve(byte, part, p[1]), b = curve(byte, part, p[2]);
        // Water is more blue than green, and snow that never melts is white. Both say nothing about the
        // ground.
        useless[i] = b > g * .97f || whiteness(r, g, b) > .25f;
        // The colour map has more contrast than the pictures. The powers fit 40 000 places without snow on
        // the land. Most of them are dark, thus the last step holds bright ground (deserts) in the range of
        // the colour map.
        const float c[3] = {5.10f * std::pow(r + .004f, 1.354f), 4.42f * std::pow(g + .004f, 1.307f),
                            3.90f * std::pow(b + .004f, 1.257f)};
        for (int k = 0; k < 3; ++k) o.v[i * 3 + k] = c[k] / (1 + .75f * std::pow(c[1], 1.5f));
    }
    widen(useless, 2); // pixels at the border hold a part of the sea or of the snow
    size_t kept = 0;
    for (size_t i = 0; i < n; ++i)
        if (!wanted[i] || useless[i])
            o.v[i * 3] = NAN;
        else
            ++kept;
    fillGaps(o);
    std::vector<uint8_t> bytes(n * 3);
    for (size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = uint8_t(std::lround(std::clamp(coded(o.v[i]), 0.f, 1.f) * 255));
    if (!stbi_write_jpg(out.c_str(), w, h, 3, bytes.data(), 86)) stop("cannot write " + out);
    printf("%s: %d x %d, %.1f %% of the map has its own colours\n", out.c_str(), w, h, 100. * kept / n);
    return 0;
}

// ---------------------------------------------------------------- Lakes
// Is a water pixel of the colour map a part of the ocean or of a lake? The height does not tell it: Lake
// Ladoga lies at 5 m, and the Caspian Sea below the ocean. Thus water runs over the map from the ocean to all
// pixels that touch it. What stays dry are the lakes. The Black Sea and two more seas have channels that are
// too narrow for the map, thus the water starts there too. Near the poles the map has ice with grey edges,
// thus the water starts at all places below the level of the sea.
//
// out: a grey picture (PGM). 255 = the water nearest to this place is a lake. 0 = it is the sea, or no water
// is near.
static int lakes(const std::string &out, int w, int h, const std::string &day, const std::string &heights) {
    int W, H, hw, hh, n;
    stbi_uc *d = stbi_load(day.c_str(), &W, &H, &n, 3);
    if (!d) stop("cannot read " + day);
    stbi_us *z = stbi_load_16(heights.c_str(), &hw, &hh, &n, 1);
    if (!z) stop("cannot read " + heights);
    float linear[256];
    for (int i = 0; i < 256; ++i)
        linear[i] = i / 255.f > .04045f ? std::pow((i / 255.f + .055f) / 1.055f, 2.4f) : i / 255.f / 12.92f;
    // The heights lie half a pixel beside their place (see height()).
    auto metres = [&](int x, int y) {
        const int i = int((x + .5) / W * hw + .5) % hw,
                  j = std::clamp(int((y + .5) / H * hh - .5), 0, hh - 1);
        return int(z[size_t(j) * hw + i]) - 32768;
    };
    std::vector<uint8_t> kind(size_t(W) * H); // 0 = land, 1 = water, 2 = ocean
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const stbi_uc *p = d + (size_t(y) * W + x) * 3;
            const float r = linear[p[0]], b = linear[p[2]];
            bool water = b - r * 1.08f > .0175f && r < .16f; // the same rule as in shaders/planet.frag
            // The map has white ice on the sea near the poles. The height says what is below it.
            if (!water && p[0] > 140 && (y < H * .22 || y > H * .8)) water = metres(x, y) < -5;
            kind[size_t(y) * W + x] = water;
        }
    std::vector<uint32_t> open;
    auto start = [&](double lat, double lon) {
        const size_t at = size_t((90 - lat) / 180 * H) * W + size_t((lon + 180) / 360 * W);
        if (kind[at] == 1) kind[at] = 2, open.push_back(uint32_t(at));
    };
    start(0, -30), start(43.3, 34), start(46, 36.5), start(40.7, 28.2);
    for (int y = 0; y < H; ++y)
        if (const double lat = 90 - (y + .5) * 180 / H; lat > 69 || lat < -60)
            for (int x = 0; x < W; ++x)
                if (const size_t at = size_t(y) * W + x; kind[at] == 1 && metres(x, y) < -1)
                    kind[at] = 2, open.push_back(uint32_t(at));
    while (!open.empty()) {
        const uint32_t at = open.back();
        open.pop_back();
        const int x = int(at % W), y = int(at / W);
        for (int j = std::max(y - 1, 0); j <= std::min(y + 1, H - 1); ++j)
            for (int i = -1; i <= 1; ++i)
                if (const size_t next = size_t(j) * W + (x + i + W) % W; kind[next] == 1)
                    kind[next] = 2, open.push_back(uint32_t(next));
    }
    // The size of the result. A small pixel with any water belongs to the kind that has more pixels in it.
    // Then each pixel without water takes the kind of its neighbours, eight pixels far.
    std::vector<uint8_t> small(size_t(w) * h);
    size_t count = 0;
    {
        std::vector<int> sum(small.size());
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                if (const int k = kind[size_t(y) * W + x]) {
                    sum[size_t(int64_t(y) * h / H) * w + size_t(int64_t(x) * w / W)] += k == 1 ? 1 : -1;
                    count += k == 1;
                }
        for (size_t i = 0; i < sum.size(); ++i) small[i] = sum[i] > 0 ? 1 : sum[i] < 0 ? 2 : 0;
    }
    for (int pass = 0; pass < 8; ++pass) {
        const auto old = small;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                uint8_t &k = small[size_t(y) * w + x];
                if (k) continue;
                int lake = 0, sea = 0;
                for (int q = 0; q < 9; ++q) {
                    const int j = std::clamp(y + q / 3 - 1, 0, h - 1), i = (x + q % 3 - 1 + w) % w;
                    lake += old[size_t(j) * w + i] == 1;
                    sea += old[size_t(j) * w + i] == 2;
                }
                if (lake + sea) k = lake > sea ? 1 : 2;
            }
    }
    for (uint8_t &k : small) k = k == 1 ? 255 : 0;
    stbi_image_free(d);
    stbi_image_free(z);
    FILE *f = fopen(out.c_str(), "wb");
    if (!f) stop("cannot write " + out);
    fprintf(f, "P5\n%d %d\n255\n", w, h);
    fwrite(small.data(), 1, small.size(), f);
    fclose(f);
    printf("%s: %d x %d, %zu pixels of the colour map are lakes\n", out.c_str(), w, h, count);
    return 0;
}

int main(int argc, char **argv) {
    std::vector<std::string> a(argv + 1, argv + argc);
    if (a.size() >= 5 && (std::atoi(a[2].c_str()) < 2 || std::atoi(a[3].c_str()) < 2))
        stop("the size of the result is not correct");
    if (a.size() >= 6 && a[0] == "height")
        return height(a[1], std::atoi(a[2].c_str()), std::atoi(a[3].c_str()), a[4], a[5],
                      a.size() > 6 ? float(std::atof(a[6].c_str())) : 1.f);
    if (a.size() >= 5 && a[0] == "colour") {
        std::map<std::string, std::vector<float>> opt;
        for (size_t i = 5; i < a.size(); ++i) { // "name=1,2,3" becomes a list of numbers
            size_t e = a[i].find('=');
            if (e == std::string::npos) stop("unknown option " + a[i]);
            std::vector<float> v;
            for (size_t p = e; p != std::string::npos; p = a[i].find(',', p + 1))
                v.push_back(float(std::atof(a[i].c_str() + p + 1)));
            opt[a[i].substr(0, e)] = v;
        }
        return colour(a[1], std::atoi(a[2].c_str()), std::atoi(a[3].c_str()), a[4], opt);
    }
    if (a.size() >= 5 && a[0] == "grey")
        return grey(a[1], std::atoi(a[2].c_str()), std::atoi(a[3].c_str()), a[4],
                    a.size() > 5 ? std::atoi(a[5].c_str()) : 85);
    if (a.size() == 4 && a[0] == "ice") return ice(a[1], std::atoi(a[2].c_str()), a[3]);
    if (a.size() >= 7 && a[0] == "ground")
        return ground(a[1], std::atoi(a[2].c_str()), std::atoi(a[3].c_str()), a[4], {a.begin() + 5, a.end()});
    if (a.size() == 6 && a[0] == "lakes")
        return lakes(a[1], std::atoi(a[2].c_str()), std::atoi(a[3].c_str()), a[4], a[5]);
    fprintf(stderr, "Use: maptool height OUT.png W H le|be|tif|nc IN [scale]\n"
                    "     maptool colour OUT.jpg W H IN [shift=] [fill=] [sat=] [gain=] [gamma=] [ramp=]\n"
                    "     maptool grey OUT.jpg W H IN [quality]\n"
                    "     maptool ice OUT.jpg SIZE IN\n"
                    "     maptool ground OUT.jpg W H DAYMAP MONTH...\n"
                    "     maptool lakes OUT.pgm W H DAYMAP HEIGHT.png\n");
    return 1;
}
