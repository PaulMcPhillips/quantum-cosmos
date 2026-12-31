#include "cloudshapes.h"
#include "../core/constants.h"
#include "../core/util.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <type_traits>

namespace qc {

// Cells of the coarse map that holds the mean of each neighbourhood.
static constexpr int kWide = 512, kHigh = 256;

// Some places on the photo have no cloud at all, for example the Sahara. They cannot say how water is shared
// out. Therefore each place asks three copies of the photo: the photo itself, the photo moved along the
// equator, and the photo moved and turned upside down. The copy with the most cloud decides most. A movement
// along the equator keeps the latitude. Thus the tropics still get the shapes of the tropics, and the belts
// of the storms get real fronts. Upside down, a storm of the north becomes a correct storm of the south.
struct Copy {
    int shift; // cells of the coarse map
    bool flip; // north and south change places
};

static constexpr Copy kCopies[3] = {{0, false}, {181, false}, {347, true}};

// It keeps the division finite where no copy has a cloud. Its square is added to a sum of cubes, thus it acts
// where the mean is below .016. There it makes the share smaller, and a nearly clear sky stays clear.
static constexpr float kNothing = .002f;

// Somebody has retouched the photo: some clouds stand in it two or three times, close together. A single
// white cloud with a twin beside it looks wrong. Therefore the second one of each such pair does not count,
// and the other two copies of the photo say how the water is shared out there. This list holds the clouds
// that stand alone in a dark sky, in degrees. The photo has more pairs, but they lie inside large fields of
// cloud, and nobody can find them there.
struct Twin {
    double lon, lat,
        reach; // the pixels inside `reach` do not count, and one degree further out they count fully
};

static constexpr Twin kTwins[] = {
    {-94, 21.7, 2.6}, {-104.9, 12.9, 2.4}, {-113.6, 13.3, 1.8}, {137.1, 23.2, 2.4}, {151.6, 21.6, 2.2}};

// Near the poles the photo is only a few real pixels, pulled wide. There the table takes its shapes from the
// photo turned by 90 degrees, thus from the middle latitudes. The change happens between these two latitudes.
static constexpr double kFrom = 62 * k::pi / 180, kTo = 72 * k::pi / 180;

namespace {
// The mean depth of the neighbourhood of each cell of the coarse map.
//
// It is a blur with a Gauss curve, first along the rows and then along the columns. This order needs 2 x n
// steps for each cell in place of n x n. `wide` is the width of the curve in cells of the equator.
std::vector<float> neighbourhood(const std::vector<float> &mean, double wide) {
    std::vector<float> work(mean.size()), out(mean.size());
    parallelFor(
        kHigh,
        [&](int from, int to) {
            for (int j = from; j < to; ++j) {
                // Toward the poles the cells become narrow, thus the curve covers more of them.
                const double s = std::min(wide / std::cos((.5 - (j + .5) / kHigh) * k::pi), kWide / 4.);
                const int r = std::min(int(std::ceil(2.5 * s)), kWide / 2);
                std::vector<float> w(r + 1);
                float all = 0;
                for (int q = 0; q <= r; ++q)
                    all += (q ? 2 : 1) * (w[q] = float(std::exp(-.5 * q * q / (s * s))));
                const float *row = &mean[size_t(j) * kWide];
                for (int i = 0; i < kWide; ++i) {
                    float sum = w[0] * row[i];
                    for (int q = 1; q <= r; ++q)
                        sum += w[q] * (row[(i + q) & (kWide - 1)] + row[(i - q) & (kWide - 1)]);
                    work[size_t(j) * kWide + i] = sum / all;
                }
            }
        },
        8);
    const int r = int(std::ceil(2.5 * wide));
    std::vector<float> w(r + 1);
    float all = 0;
    for (int q = 0; q <= r; ++q) all += (q ? 2 : 1) * (w[q] = float(std::exp(-.5 * q * q / (wide * wide))));
    // Behind a pole the column goes on at the opposite side of the planet.
    auto at = [&](int i, int j) {
        if (j < 0) j = -1 - j, i += kWide / 2;
        if (j >= kHigh) j = 2 * kHigh - 1 - j, i += kWide / 2;
        return work[size_t(j) * kWide + (i & (kWide - 1))];
    };
    parallelFor(
        kHigh,
        [&](int from, int to) {
            for (int j = from; j < to; ++j)
                for (int i = 0; i < kWide; ++i) {
                    float sum = w[0] * at(i, j);
                    for (int q = 1; q <= r; ++q) sum += w[q] * (at(i, j + q) + at(i, j - q));
                    out[size_t(j) * kWide + i] = sum / all;
                }
        },
        8);
    return out;
}

// How much each pixel in one row of the photo counts: 1 = fully, 0 = not at all. No twin lies near the date
// line.
void votesOf(int row, int width, int height, std::vector<float> &vote) {
    std::fill(vote.begin(), vote.end(), 1.f);
    const double lat = 90 - (row + .5) / height * 180, narrow = std::cos(lat * k::pi / 180),
                 per = width / 360.;
    for (const Twin &t : kTwins) {
        const double far_ = t.reach + 1; // degrees
        if (std::fabs(lat - t.lat) > far_) continue;
        const int first = int((t.lon + 180 - far_ / narrow) * per),
                  last = int((t.lon + 180 + far_ / narrow) * per) + 1;
        for (int i = first; i <= last; ++i) {
            const double lon = (i + .5) / per - 180;
            vote[i] *= float(glm::smoothstep(t.reach, far_, std::hypot((lon - t.lon) * narrow, lat - t.lat)));
        }
    }
}

// Changes a share into the byte of the table, thus 255 times the cube root of (share / kShareMost). The
// function cbrt() would need half a second for all pixels, and two tables need almost nothing. The second one
// covers the first 64th of the range, because a small share needs finer steps.
//
// The numbers stand in std::array and not in std::vector. At the end of the program, C++ destroys all static
// objects, and a vector then frees its memory. A thread that still works on the photo at this moment would
// read memory that is gone. An array has nothing to free, thus it stays until the very end.
struct Root {
    static constexpr int kSteps = 4096;
    std::array<uint8_t, kSteps + 1> all, low;

    Root() {
        for (int n = 0; n <= kSteps; ++n) {
            all[n] = uint8_t(std::lround(255 * std::cbrt(double(n) / kSteps)));
            low[n] = uint8_t(std::lround(255 * std::cbrt(double(n) / kSteps / 64)));
        }
    }

    uint8_t operator()(float share) const {
        const float t = std::min(share / float(kShareMost), 1.f);
        return t < 1.f / 64 ? low[int(t * 64 * kSteps + .5f)] : all[int(t * kSteps + .5f)];
    }
};
} // namespace

CloudShapes cloudShapes(const uint8_t *photo, int width, int height, double reach,
                        const std::atomic<bool> *stop) {
    CloudShapes o;
    if (width < kWide || width % kWide || height * 2 != width) return o;
    const int per = width / kWide; // photo pixels along one side of a coarse cell

    // 1. From grey to depth. The shader reads the photo of a far planet with the same law: depth = 80 *
    // grey^3.
    std::array<float, 256> depth;
    for (int g = 0; g < 256; ++g) depth[g] = float(std::pow(g / 255., 3));

    // 2. The mean depth in each coarse cell, and then in each neighbourhood.
    std::vector<float> mean(size_t(kWide) * kHigh);
    parallelFor(
        kHigh,
        [&](int from, int to) {
            for (int j = from; j < to; ++j)
                for (int i = 0; i < kWide; ++i) {
                    float sum = 0;
                    for (int y = 0; y < per; ++y) {
                        const uint8_t *p = photo + size_t(j * per + y) * width + i * per;
                        for (int x = 0; x < per; ++x) sum += depth[p[x]];
                    }
                    mean[size_t(j) * kWide + i] = sum / float(per * per);
                }
        },
        8);
    mean = neighbourhood(mean, reach / 6371 / (k::pi / kHigh));

    // The mean at any place, with straight lines between the cells. x and y are in coarse cells.
    auto meanAt = [&](float x, float y) {
        x -= .5f;
        y = std::clamp(y - .5f, 0.f, float(kHigh) - 1.001f);
        const float X = std::floor(x), fx = x - X;
        const int i = int(X) & (kWide - 1), n = (i + 1) & (kWide - 1), j = int(y);
        const float fy = y - j;
        const float *p = &mean[size_t(j) * kWide], *q = p + kWide;
        return (p[i] * (1 - fx) + p[n] * fx) * (1 - fy) + (q[i] * (1 - fx) + q[n] * fx) * fy;
    };

    // 3. The share. Each copy counts with the square of its mean, thus a clear copy counts for nothing. A
    //    twin (kTwins) also counts for nothing.
    o.width = width;
    o.height = height;
    o.root.resize(size_t(width) * height);
    static const Root rootOf;
    static_assert(std::is_trivially_destructible_v<Root>); // read the comment at Root
    // For each column of the photo: the coarse cell to its left, the way from there, and its longitude.
    std::vector<int> cell(width);
    std::vector<float> part(width), lonCos(width), lonSin(width);
    for (int i = 0; i < width; ++i) {
        const float x = (i + .5f) / per - .5f;
        cell[i] = int(std::floor(x)) +
                  1; // the row below starts one cell earlier, thus the number is never negative
        part[i] = x - std::floor(x);
        const double lon = ((i + .5) / width - .5) * 2 * k::pi;
        lonCos[i] = float(std::cos(lon));
        lonSin[i] = float(std::sin(lon));
    }

    // The three turns of the photo for the poles. The pole goes to the longitudes 90, 210 and 330 degrees,
    // and to 38 degrees north or south, where the photo has storms. P is the new place of the pole, and X and
    // Y are two directions that stand on it.
    struct Turn {
        vec3 X, Y, P;
    } turns[3];

    for (int c = 0; c < 3; ++c) {
        const float L = float((90 + 120 * c) * k::pi / 180), B = float((c == 1 ? -38 : 38) * k::pi / 180);
        turns[c] = {{-std::sin(L), std::cos(L), 0},
                    {-std::sin(B) * std::cos(L), -std::sin(B) * std::sin(L), std::cos(B)},
                    {std::cos(B) * std::cos(L), std::cos(B) * std::sin(L), std::sin(B)}};
        // This copy brings storms of the south to the north pole, and storms of the north to the south pole.
        // They turn the other way, thus the copy must be a mirror image.
        if (c == 1) turns[c].X = -turns[c].X;
    }
    parallelFor(
        height,
        [&](int from, int to) {
            std::vector<float> up(width), down(width), vote(width), row(kWide + 2);
            for (int j = from; j < to; ++j) {
                if (stop && *stop) return;
                uint8_t *line = &o.root[size_t(j) * width];
                const double lat = (.5 - (j + .5) / height) * k::pi;
                const float turned = float(glm::smoothstep(kFrom, kTo, std::fabs(lat)));
                std::fill(up.begin(), up.end(), 0.f);
                std::fill(down.begin(), down.end(), kNothing * kNothing);
                if (turned < 1)
                    for (const Copy &c : kCopies) {
                        const int from_ = c.flip ? height - 1 - j : j; // the row of the photo
                        for (int n = 0; n < kWide + 2; ++n)
                            row[n] = meanAt(float(n + c.shift) - .5f, (from_ + .5f) / per);
                        votesOf(from_, width, height, vote);
                        const uint8_t *p = photo + size_t(from_) * width;
                        for (int i = 0, q = c.shift * per; i < width; ++i) {
                            const float a = row[cell[i]], m = a + (row[cell[i] + 1] - a) * part[i];
                            const float counts = m * m * vote[q];
                            up[i] += counts * depth[p[q]];
                            down[i] += counts * m;
                            if (++q == width) q = 0;
                        }
                    }
                if (turned > 0) {
                    // Near a pole the columns stand close together. The table then works out only each second
                    // one, each fourth one and so on, thus its steps on the ground are as long as at the
                    // equator. The columns between them get a mean of their neighbours. None of the twins
                    // lies in these pieces of the photo.
                    int step = 1;
                    while (step < width / 8 && step * 2 * std::cos(lat) <= 1.0) step *= 2;
                    auto shareAt = [&](int i) {
                        const vec3 p(float(std::cos(lat)) * lonCos[i], float(std::cos(lat)) * lonSin[i],
                                     float(std::sin(lat)));
                        float a = 0, b = kNothing * kNothing;
                        for (const Turn &t : turns) {
                            const vec3 q = p.x * t.X + p.y * t.Y + p.z * t.P;
                            const float u = (std::atan2(q.y, q.x) / float(2 * k::pi) + .5f) * width;
                            const float v =
                                (.5f - std::asin(std::clamp(q.z, -1.f, 1.f)) / float(k::pi)) * height;
                            const int I = std::min(int(u), width - 1), J = std::clamp(int(v), 0, height - 1);
                            const float m = meanAt(u / per, v / per);
                            a += m * m * depth[photo[size_t(J) * width + I]];
                            b += m * m * m;
                        }
                        return a / b;
                    };
                    const float first = shareAt(0);
                    float last = first;
                    for (int i = 0; i < width; i += step) {
                        const float next = i + step < width ? shareAt(i + step) : first;
                        for (int n = 0; n < step && i + n < width; ++n) {
                            const float share = last + (next - last) * n / step;
                            // The mean of the two kinds of shares, in the form up / down
                            up[i + n] = up[i + n] / down[i + n] * (1 - turned) + share * turned;
                            down[i + n] = 1;
                        }
                        last = next;
                    }
                }
                for (int i = 0; i < width; ++i) line[i] = rootOf(up[i] / down[i]);
            }
        },
        16);
    if (stop && *stop) return {};
    return o;
}
} // namespace qc
