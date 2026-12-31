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

// A simple smooth random field for the painted areas. It repeats at the left and right side of the map.
static float cloudNoise(float x, float y, int wrap) {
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
    return (rnd(a, yi) * (1 - fx) + rnd(b, yi) * fx) * (1 - fy) +
           (rnd(a, yi + 1) * (1 - fx) + rnd(b, yi + 1) * fx) * fy;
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
    fprintf(stderr, "Use: maptool height OUT.png W H le|be|tif|nc IN [scale]\n"
                    "     maptool colour OUT.jpg W H IN [shift=] [fill=] [sat=] [gain=] [gamma=] [ramp=]\n"
                    "     maptool grey OUT.jpg W H IN [quality]\n");
    return 1;
}
