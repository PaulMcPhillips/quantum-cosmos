#include "ink.h"
#include <algorithm>
#include <cmath>
#include <immintrin.h>

namespace qc {
using glm::vec3;

// The eddies come in three sizes. Their radius is 620, 380 and 240 km on the Earth, here in radii of the
// planet. A size that is smaller than three cells is left out, because the map cannot hold it. `kShare` is
// the speed of each size against the largest one: in real air the small eddies are slower too (Nastrom and
// Gage, 1985).
static constexpr double kSizes[3] = {.0973, .0596, .0377}, kShare[3] = {1, .8, .6};
// Patches of one size over each point. With so many, the eye cannot find the single patch.
static constexpr double kOver = 2.5;
// The speed of the largest eddies on a planet with the size of the Earth, m/s: everywhere, in the belts of
// the storms, and in the middle of a storm. The numbers were set once by eye, beside pictures of the
// satellites. With twice as much, the clouds have too many curls. Without them, they only slide past and
// never fold.
static constexpr double kCalm = .9, kBelt = .65, kStorm = 2.5;

void InkMaps::reset(double radius, double spin, uint64_t seed) {
    a = std::max(radius, 1e5);
    omega = std::fabs(spin);
    clock = 0;
    serial = 0;
    nx = ny = mask = 0;
    maps.clear();
    dice.s = seed;
}

void InkMaps::resize(int wide, int high) {
    if (wide == nx) return;
    // The maps that exist go on with the new cells. This must happen before nx and ny change, because
    // cubicAt() reads the old cells.
    for (Map &m : maps) {
        std::vector<Four> o(size_t(wide) * high);
        for (int j = 0; j < high; ++j)
            for (int i = 0; i < wide; ++i)
                o[size_t(j) * wide + i] = cubicAt(m.v, (i + .5f) * float(nx) / float(wide) - .5f,
                                                  (j + .5f) * float(ny) / float(high) - .5f);
        m.v.swap(o);
        m.sheet.reset();
    }
    nx = wide;
    ny = high;
    mask = nx - 1;
    row.resize(ny);
    for (int j = 0; j < ny; ++j) {
        const double l = latOf(j, ny);
        row[j] = {float(l), float(std::sin(l)), float(std::cos(l)), float(std::tan(l))};
    }
    lonCos.resize(nx);
    lonSin.resize(nx);
    for (int i = 0; i < nx; ++i) {
        lonCos[i] = float(std::cos(lonOf(i, nx)));
        lonSin[i] = float(std::sin(lonOf(i, nx)));
    }
    eddy.assign(size_t(nx + 1) * (ny + 2), Wind{0, 0});
    work.resize(size_t(nx) * ny);
    if (maps.empty())
        begin();
    else
        blow();
}

// A new map: each cell holds its own place. The eddies go on, thus psi moves over from the last map.
void InkMaps::begin() {
    Map m;
    if (!maps.empty()) maps.front().sheet = sheetOf(maps.front()); // this map is finished now
    if (maps.size() >= kMaps) { // the oldest map leaves the chain, and its memory serves the new one
        m.v.swap(maps.back().v);
        maps.pop_back();
    }
    m.v.resize(size_t(nx) * ny);
    m.born = clock;
    m.id = serial++;
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const size_t n = size_t(j) * nx + i;
            const float psi = maps.empty() ? 0.f : maps.front().v[n].v[3];
            m.v[n] = {{row[j].cos * lonCos[i], row[j].cos * lonSin[i], row[j].sin, psi}};
        }
    maps.push_front(std::move(m));
}

// The four numbers of a map between its cells, with the cubic curve of Catmull and Rom (see stencilAt()). The
// instructions with the names _mm_... work on four numbers at the same time ("SIMD"). Thus the place and psi
// need only one pass over the 16 cells.
InkMaps::Four InkMaps::cubicAt(const std::vector<Four> &f, float x, float y) const {
    const Stencil s = stencilAt(x, y);
    const __m128 w0 = _mm_set1_ps(s.wx[0]), w1 = _mm_set1_ps(s.wx[1]), w2 = _mm_set1_ps(s.wx[2]),
                 w3 = _mm_set1_ps(s.wx[3]);
    __m128 sum = _mm_setzero_ps();
    if (s.j0 >= 1 && s.j0 + 2 < ny) { // away from the poles: four plain rows
        const int c0 = (s.i0 - 1) & mask, c1 = s.i0 & mask, c2 = (s.i0 + 1) & mask, c3 = (s.i0 + 2) & mask;
        const Four *l = f.data() + size_t(s.j0 - 1) * nx;
        for (int q = 0; q < 4; ++q, l += nx) {
            __m128 r = _mm_mul_ps(w0, _mm_load_ps(l[c0].v));
            r = _mm_fmadd_ps(w1, _mm_load_ps(l[c1].v), r); // w1 * l + r
            r = _mm_fmadd_ps(w2, _mm_load_ps(l[c2].v), r);
            r = _mm_fmadd_ps(w3, _mm_load_ps(l[c3].v), r);
            sum = _mm_fmadd_ps(_mm_set1_ps(s.wy[q]), r, sum);
        }
    } else
        for (int q = 0; q < 4; ++q) {
            __m128 r = _mm_setzero_ps();
            for (int p = 0; p < 4; ++p)
                r = _mm_fmadd_ps(_mm_set1_ps(s.wx[p]), _mm_load_ps(f[index(s.i0 - 1 + p, s.j0 - 1 + q)].v),
                                 r);
            sum = _mm_fmadd_ps(_mm_set1_ps(s.wy[q]), r, sum);
        }
    Four o;
    _mm_store_ps(o.v, sum);
    return o;
}

// The wind of the eddies between the cells, with straight lines.
InkMaps::Wind InkMaps::eddyAt(float x, float y) const {
    y = std::min(std::max(y, -.99f), float(ny) - .01f);
    const float X = std::floor(x), Y = std::floor(y), fx = x - X, fy = y - Y;
    const Wind *p = &eddy[size_t(int(Y) + 1) * (nx + 1) + (int(X) & mask)], *q = p + nx + 1;
    const float a0 = (1 - fx) * (1 - fy), a1 = fx * (1 - fy), a2 = (1 - fx) * fy, a3 = fx * fy;
    return {a0 * p[0].u + a1 * p[1].u + a2 * q[0].u + a3 * q[1].u,
            a0 * p[0].v + a1 * p[1].v + a2 * q[0].v + a3 * q[1].v};
}

void InkMaps::move(double dt, const Field &u1, const Field &v1, const Field &u2, const Field &v2,
                   const Field &z1, const Field &z2) {
    if (!on()) return;
    if (clock - maps.front().born >= kEach - 1) begin();
    // 1. Carry the newest map. The older ones are finished.
    //
    // In the tropics the ink moves with the low wind. In the belts of the storms it moves with the mean of
    // both layers. The model moves its pattern of wet and dry places in the same way.
    const std::vector<Four> &f = maps.front().v;
    const float way = float(dt / a), perLon = float(nx / (2 * k::pi)), perLat = float(ny / k::pi);
    const float keep = float(std::exp(-dt / kLife)); // the eddies become weaker
    parallelFor(
        ny,
        [&](int from, int to) {
            for (int j = from; j < to; ++j) {
                const Row &r = row[j];
                const float lift = .5f * float(stormBelt(r.lat));
                const float cx = way / r.cos * perLon, cy = way * perLat, t = r.tan * way;
                const bool pole = std::fabs(r.lat) > 1.48f; // the last 5 degrees
                for (int i = 0; i < nx; ++i) {
                    const size_t n = size_t(j) * nx + i;
                    const float u = u2.v[n] + lift * (u1.v[n] - u2.v[n]),
                                v = v2.v[n] + lift * (v1.v[n] - v2.v[n]);
                    float x, y;
                    if (!pole) {
                        // Where the large wind brought the air from. The parts with t are there because the
                        // lines of longitude come together toward the poles.
                        x = i - u * cx * (1 - v * t);
                        y = j + (v + .5f * u * u * t) * cy;
                        // An eddy and the air inside it move together with the large wind. Thus the wind of
                        // the eddy counts at the place where the eddy was, at the end of the way.
                        const Wind e = eddyAt(x, y);
                        x -= e.u * cx * (1 - v * t);
                        y += e.v * cy;
                    } else {
                        // Near a pole a small step can go round half of the planet in longitude, and the
                        // short formula fails. The same step with vectors in space has no special place.
                        const vec3 p(r.cos * lonCos[i], r.cos * lonSin[i], r.sin),
                            east(-lonSin[i], lonCos[i], 0),
                            north(-r.sin * lonCos[i], -r.sin * lonSin[i], r.cos);
                        const Wind e = eddyAt(float(i), float(j));
                        const vec3 q =
                            glm::normalize(p - east * ((u + e.u) * way) - north * ((v + e.v) * way));
                        x = (std::atan2(q.y, q.x) + float(k::pi)) * perLon - .5f;
                        y = (float(k::pi / 2) - std::asin(std::clamp(q.z, -1.f, 1.f))) * perLat - .5f;
                    }
                    Four o = cubicAt(f, x, y);
                    o.v[3] *= keep;
                    work[n] = o;
                }
            }
        },
        16);
    maps.front().v.swap(work);
    // 2. New eddies, and the wind of all eddies.
    if (strength > 0) sow(dt, z1, z2);
    blow();
    clock += dt;
}

// New eddies.
//
// One eddy is a patch psi = A (1 - d^2)^2, where d is the distance from its middle, 1 at its edge. Inside it,
// the mean square of the wind is (4 / 3) (A / R)^2, R = its radius. When kOver such patches lie over each
// point, and each one becomes weaker with the time kLife while new ones appear, the mean square of the wind
// of all is (2 kOver / 3) (A / R)^2. Thus a wind of v needs patches with
//
//     A = R v sqrt(3 / (2 kOver))
void InkMaps::sow(double dt, const Field &z1, const Field &z2) {
    const double scale = a / 6.371e6; // the same planet at another size gets the same picture
    const double turns = std::max(omega / 7.292e-5, .25);
    for (int s = 0; s < 3; ++s) {
        if (kSizes[s] < 3 * k::pi / ny) continue;
        const double many = kOver * 4 / (kSizes[s] * kSizes[s]) * dt / kLife; // new ones in this step
        const int count = int(many) + (dice.uniform() < many - std::floor(many) ? 1 : 0);
        for (int c = 0; c < count; ++c) {
            const double lat = std::asin(dice.range(-1, 1)), lon = dice.range(-k::pi, k::pi);
            const double wide = kSizes[s] * dice.range(.75, 1.25), belt = stormBelt(lat);
            // How much the large wind turns here like a low: above zero in a storm.
            const double side = lat > 0 ? 1 : -1;
            const double low =
                std::max(side * (.6 * z2.where(lon, lat) + .4 * z1.where(lon, lat)), 0.) / turns;
            const double v =
                scale * strength * kShare[s] * (kCalm + (kBelt + kStorm * std::min(low / 4e-5, 1.5)) * belt);
            // In a storm most eddies turn like the storm. In calm air both ways are equally frequent. A low
            // of the north turns against the clock, and its psi is a hollow.
            const double same = .5 + .5 * std::min(low / 2.5e-5, 1.) * belt;
            const double sign = (dice.uniform() < same ? -1 : 1) * side;
            // A few eddies are strong and many are weak, as in real turbulence. This law has the mean
            // square 2.
            const double some = std::min(-std::log(1 - dice.uniform()), 4.) / std::sqrt(2.);
            patch(lon, lat, wide, float(sign * some * v * wide * a * std::sqrt(3 / (2 * kOver)) / kPsi));
        }
    }
}

// Adds one round patch to psi. `wide` is its radius in radians.
void InkMaps::patch(double lon, double lat, double wide, float add) {
    std::vector<Four> &f = maps.front().v;
    const double dp = k::pi / ny, dl = 2 * k::pi / nx, sinLat = std::sin(lat), cosLat = std::cos(lat);
    const float perWide = float(1 / (wide * wide));
    const int j0 = std::max(0, int((k::pi / 2 - lat - wide) / dp)),
              j1 = std::min(ny - 1, int((k::pi / 2 - lat + wide) / dp));
    for (int j = j0; j <= j1; ++j) {
        const Row &r = row[j];
        // How far the patch reaches along this row, in cells.
        const double x = (std::cos(wide) - r.sin * sinLat) / std::max(1e-6, r.cos * cosLat);
        const double reach = x >= 1 ? 0 : x <= -1 ? k::pi : std::acos(x);
        const int half = int(reach / dl), mid = int((lon + k::pi) / dl);
        const float sy = std::sin(float(r.lat - lat) * .5f), y2 = 4 * sy * sy * perWide,
                    both = 4 * float(r.cos * cosLat) * perWide;
        for (int i = mid - half; i <= mid + half && i < mid - half + nx; ++i) {
            // The square of the distance on the sphere (haversine)
            const float sx = std::sin(float((i + .5) * dl - (lon + k::pi)) * .5f), d2 = y2 + both * sx * sx;
            if (d2 < 1) f[size_t(j) * nx + (i & mask)].v[3] += add * (1 - d2) * (1 - d2);
        }
    }
}

// The wind of the eddies from psi.
void InkMaps::blow() {
    const std::vector<Four> &f = maps.front().v;
    const double dl = 2 * k::pi / nx, dp = k::pi / ny;
    parallelFor(
        ny,
        [&](int from, int to) {
            for (int j = from; j < to; ++j) {
                // Near a pole the cells are narrow, and the difference between two neighbours is mostly
                // noise. The step along the row covers the same distance on the ground everywhere.
                const int s = std::clamp(int(1 / row[j].cos + .5f), 1, nx / 8);
                const float ex = float(kPsi / (a * row[j].cos * 2 * s * dl)), ey = float(kPsi / (a * 2 * dp));
                Wind *o = &eddy[size_t(j + 1) * (nx + 1)];
                for (int i = 0; i < nx; ++i)
                    o[i] = {(f[index(i, j + 1)].v[3] - f[index(i, j - 1)].v[3]) * ey,
                            (f[index(i + s, j)].v[3] - f[index(i - s, j)].v[3]) * ex};
                o[nx] = o[0];
            }
        },
        16);
    // The two rows behind the poles
    for (int i = 0; i <= nx; ++i) {
        eddy[i] = eddy[nx + 1 + i];
        eddy[size_t(ny + 1) * (nx + 1) + i] = eddy[size_t(ny) * (nx + 1) + i];
    }
}

void InkMaps::addWind(Field &u, Field &v) const {
    if (!on()) return;
    for (int j = 0; j < ny; ++j) {
        const Wind *e = &eddy[size_t(j + 1) * (nx + 1)];
        float *U = &u.v[size_t(j) * nx], *V = &v.v[size_t(j) * nx];
        for (int i = 0; i < nx; ++i) {
            U[i] += e[i].u;
            V[i] += e[i].v;
        }
    }
}

vec3 InkMaps::from(vec3 p, int count) const {
    for (int m = 0; m < std::min(count, int(maps.size())); ++m) {
        const float x = float((std::atan2(p.y, p.x) + k::pi) * nx / (2 * k::pi) - .5);
        const float y = float((k::pi / 2 - std::asin(std::clamp(p.z, -1.f, 1.f))) * ny / k::pi - .5);
        const Four o = cubicAt(maps[m].v, x, y);
        p = glm::normalize(vec3(o.v[0], o.v[1], o.v[2]));
    }
    return p;
}

// ---- What the graphics card gets ---------------------------------------------------------------------

// A pixel holds the way from the cell to its old place, and not the old place itself. A way is a small
// number, thus 16 bits are enough: one step is 400 m on the Earth.
std::shared_ptr<const InkSheet> InkMaps::sheetOf(const Map &m) const {
    auto s = std::make_shared<InkSheet>();
    s->id = m.id;
    s->width = nx;
    s->height = ny + 2 * kEdge;
    s->way.resize(size_t(s->width) * s->height * 4);
    parallelFor(
        s->height,
        [&](int from, int to) {
            for (int q = from; q < to; ++q) {
                int16_t *o = &s->way[size_t(q) * nx * 4];
                for (int i = 0; i < nx; ++i, o += 4) {
                    const int n = index(i, q - kEdge), I = n & mask,
                              J = n / nx; // a row behind the pole lies opposite
                    const float *f = m.v[n].v;
                    const vec3 here(row[J].cos * lonCos[I], row[J].cos * lonSin[I], row[J].sin);
                    const vec3 way = glm::normalize(vec3(f[0], f[1], f[2])) - here;
                    for (int c = 0; c < 3; ++c)
                        o[c] = int16_t(std::lround(std::clamp(way[c] * .5f, -1.f, 1.f) * 32767));
                    o[3] = 0;
                }
            }
        },
        16);
    return s;
}

InkPicture InkMaps::picture() {
    InkPicture p;
    for (size_t n = 0; n < maps.size(); ++n) {
        Map &m = maps[n];
        if (n && !m.sheet)
            m.sheet = sheetOf(m); // the number of cells has changed since this map was finished
        p.chain.push_back({n ? m.sheet : sheetOf(m), clock - m.born});
    }
    return p;
}

InkMaps::Photo InkMaps::photoOf(int id) {
    // Steps of the golden ratio (.618) come close to an old place only after many steps. Thus a cloud does
    // not soon grow again at the place where it faded.
    const double turns = id * .6180339887498949;
    return {float(turns - std::floor(turns)), id % 2 == 1};
}
} // namespace qc
