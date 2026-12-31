#include "cloudnoise.h"
#include "../core/util.h"
#include <algorithm>
#include <cmath>

namespace qc {

// A random number from 0 to 1 for a corner of a lattice. The corner numbers go around at `period`, and this
// is what makes the block repeat without a seam.
static float corner(int x, int y, int z, int period, int salt) {
    auto wrap = [&](int a) { return uint64_t(((a % period) + period) % period); };
    return float(double(hash64(wrap(x) + 1024 * (wrap(y) + 1024 * (wrap(z) + 1024 * uint64_t(salt)))) >> 11) *
                 0x1.0p-53);
}

// Gradient noise (Perlin, 1985; the smooth step of 2002). Each corner of the lattice holds a slope and not a
// value. Therefore no lump sits exactly on the lattice, and the eye finds no squares in the result. The old
// shader put values on the corners, and this was one cause of the square clouds.
static float gradient(float x, float y, float z, int period, int salt) {
    const int i = int(std::floor(x)), j = int(std::floor(y)), l = int(std::floor(z));
    const float fx = x - i, fy = y - j, fz = z - l;
    auto smooth = [](float t) { return t * t * t * (t * (t * 6 - 15) + 10); };
    auto slope = [&](int p, int q, int r) {
        // A random direction on a sphere, times the way from the corner to the point.
        const float h = 2 * corner(i + p, j + q, l + r, period, salt) - 1;
        const float a = 6.2831853f * corner(i + p, j + q, l + r, period, salt + 1),
                    s = std::sqrt(std::max(0.f, 1 - h * h));
        return s * std::cos(a) * (fx - p) + s * std::sin(a) * (fy - q) + h * (fz - r);
    };
    const float u = smooth(fx), v = smooth(fy), w = smooth(fz);
    auto mix = [](float a, float b, float t) { return a + (b - a) * t; };
    return mix(mix(mix(slope(0, 0, 0), slope(1, 0, 0), u), mix(slope(0, 1, 0), slope(1, 1, 0), u), v),
               mix(mix(slope(0, 0, 1), slope(1, 0, 1), u), mix(slope(0, 1, 1), slope(1, 1, 1), u), v), w);
}

// Cell noise (Worley, 1996): one random point in each cell of the lattice, and the value falls with the
// distance to the nearest one. The result is a field of round heaps with narrow gaps, thus cumulus.
static float heap(float x, float y, float z, int period, int salt) {
    const int i = int(std::floor(x)), j = int(std::floor(y)), l = int(std::floor(z));
    float best = 9;
    for (int r = -1; r <= 1; ++r)
        for (int q = -1; q <= 1; ++q)
            for (int p = -1; p <= 1; ++p) {
                const float dx = i + p + corner(i + p, j + q, l + r, period, salt) - x;
                const float dy = j + q + corner(i + p, j + q, l + r, period, salt + 1) - y;
                const float dz = l + r + corner(i + p, j + q, l + r, period, salt + 2) - z;
                best = std::min(best, dx * dx + dy * dy + dz * dz);
            }
    return 1 - std::min(1.f, std::sqrt(best));
}

std::vector<uint8_t> cloudNoise(int size) {
    const size_t all = size_t(size) * size * size;
    std::vector<float> a(all), b(all);
    parallelFor(
        size,
        [&](int from, int to) {
            for (int z = from; z < to; ++z)
                for (int y = 0; y < size; ++y)
                    for (int x = 0; x < size; ++x) {
                        const float X = (x + .5f) / size, Y = (y + .5f) / size,
                                    Z = (z + .5f) / size; // 0 to 1
                        const size_t n = (size_t(z) * size + y) * size + x;
                        // Four sizes of shapes: a quarter, an eighth, a sixteenth and a thirty-second of the
                        // block. The strength falls by 2^(-1/3) from one size to the next. This is the law of
                        // Kolmogorov, and the water in real cloud follows it (Cahalan and others, 1994).
                        float soft = 0, round = 0, amp = 1;
                        for (int o = 0, f = 4; o < 4 && f <= size / 2; ++o, f *= 2, amp *= .794f) {
                            soft += amp * gradient(X * f, Y * f, Z * f, f, 10 * o);
                            if (f <= size / 4)
                                round += amp * (heap(X * f, Y * f, Z * f, f, 10 * o + 5) - .5f);
                        }
                        a[n] = .75f * round + .6f * soft; // the soft part makes the heaps uneven
                        b[n] = soft;
                    }
        },
        1);
    // Both fields get the mean .5 and the same width, thus the shader knows what a value means.
    std::vector<uint8_t> out(all * 2);
    for (int c = 0; c < 2; ++c) {
        const std::vector<float> &f = c ? b : a;
        double mean = 0, var = 0;
        for (float v : f) mean += v;
        mean /= double(all);
        for (float v : f) var += (v - mean) * (v - mean);
        const double scale = kCloudNoiseWidth / std::sqrt(std::max(var / double(all), 1e-12));
        for (size_t n = 0; n < all; ++n)
            out[n * 2 + c] = uint8_t(std::clamp(std::lround(255 * (.5 + (f[n] - mean) * scale)), 0l, 255l));
    }
    return out;
}
} // namespace qc
