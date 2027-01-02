#include "flatearth.h"
#include "../core/constants.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <immintrin.h>
#include <numeric>

namespace qc {
namespace {
constexpr float G = 66.743f; // the gravitational constant in the units of this file

// The numbers of Tillotson for one material, see Melosh, "Impact Cratering" (1989), and for olivine Marinova
// and others (2011). Density in 10^6 kg/m^3, pressure in TPa, energy in MJ/kg.
struct Matter {
    float rho0, a, b, A, B, E0, Eiv, Ecv, alpha, beta;
    float warmth;      // heat capacity, MJ/(kg K)
    float melts, melt; // melting temperature in K, and the heat that melting needs in MJ/kg
};

constexpr Matter kMatter[2] = {
    {.0035f, .5f, 1.4f, .131f, .049f, 550, 4.5f, 14.5f, 5, 5, .0011f, 1850, .42f},    // rock: olivine
    {.0078f, .5f, 1.5f, .128f, .105f, 9.5f, 2.4f, 8.67f, 5, 5, .00065f, 1810, .247f}, // iron
};

// The pressure and the square of the speed of sound.
struct Push {
    float p, c2;
};

Push tillotson(const Matter &q, float rho, float u) {
    const float eta = rho / q.rho0, mu = eta - 1, w = u / (q.E0 * eta * eta) + 1;
    u = std::max(u, 0.f);
    // Compressed or cold matter
    auto dense = [&] {
        Push r;
        // Matter that expands follows a line, thus it does not stick too much
        const float B = mu > 0 ? q.B : 0;
        r.p = (q.a + q.b / w) * rho * u + q.A * mu + B * mu * mu;
        // dP/drho + P/rho^2 dP/du
        const float f = q.b / w, k = (w - 1) / w;
        r.c2 = (q.a + f) * u + 2 * f * u * k + (q.A + 2 * B * mu) / q.rho0 + r.p / rho * (q.a + f * (1 - k));
        return r;
    };
    // Hot matter that expands: a gas
    auto gas = [&] {
        Push r;
        const float v = 1 / eta - 1, e1 = std::exp(-q.alpha * v * v), e2 = std::exp(-q.beta * v);
        r.p = q.a * rho * u + (q.b * rho * u / w + q.A * mu * e2) * e1;
        r.c2 = (q.a + q.b * e1 / (w * w)) * u * (1 + q.a) + q.A / q.rho0 * e1 * e2;
        return r;
    };
    Push r;
    if (rho >= q.rho0 || u < q.Eiv)
        r = dense();
    else if (u > q.Ecv)
        r = gas();
    else { // partly gas
        const Push d = dense(), g = gas();
        const float f = (u - q.Eiv) / (q.Ecv - q.Eiv);
        r = {g.p * f + d.p * (1 - f), g.c2 * f + d.c2 * (1 - f)};
    }
    // Broken rock cannot pull: it has no negative pressure.
    r.p = std::max(r.p, 0.f);
    r.c2 = std::max(r.c2, .1f * q.A / q.rho0);
    return r;
}

// Cold matter under pressure also holds energy, as a spring does. This energy is not heat. The table gives it
// for each density: du / drho = P / rho^2.
struct ColdTable {
    static constexpr int kSize = 512;
    static constexpr float kMost = 4; // density / normal density
    float e[2][kSize];

    ColdTable() {
        for (int i = 0; i < 2; ++i) {
            const Matter &q = kMatter[i];
            double u = 0;
            e[i][0] = 0;
            const double step = q.rho0 * (kMost - 1) / (kSize - 1);
            for (int n = 1; n < kSize; ++n) {
                for (int s = 0; s < 8; ++s) { // small steps, because the pressure also depends on u
                    const double rho = q.rho0 + (n - 1 + (s + .5) / 8) * step;
                    u += tillotson(q, float(rho), float(u)).p / (rho * rho) * step / 8;
                }
                e[i][n] = float(u);
            }
        }
    }

    float at(int i, float rho) const {
        const float s = (rho / kMatter[i].rho0 - 1) / (kMost - 1) * (kSize - 1);
        if (s <= 0) return 0;
        const int n = std::min(int(s), kSize - 2);
        return e[i][n] + (e[i][n + 1] - e[i][n]) * std::min(s - n, 1.f);
    }
};

const ColdTable &cold() {
    static const ColdTable t;
    return t;
}

// From heat to temperature. The disc starts with 300 K.
float kelvin(int i, float rho, float u) {
    const Matter &q = kMatter[i];
    const float e = std::max(u - cold().at(i, rho), 0.f), toMelt = (q.melts - 300) * q.warmth;
    if (e < toMelt) return 300 + e / q.warmth;
    if (e < toMelt + q.melt) return q.melts;
    return q.melts + (e - toMelt - q.melt) / q.warmth;
}

// The threads of the fall. The pool of parallelFor works for the picture and runs as fast as it can. This
// team has a lower priority and uses only three of five threads of the processor. The rest is for the
// picture, for the driver of the graphics card, and for the other programs of the player.
class Team {
public:
    Team() {
        const int n = std::max(1, int(std::thread::hardware_concurrency()) * 3 / 5);
        for (int i = 0; i < n; ++i)
            threads.emplace_back([this] {
                workAlone(); // lower priority
                uint64_t seen = 0;
                for (;;) {
                    {
                        std::unique_lock<std::mutex> l(m);
                        wake.wait(l, [&] { return quit || turn != seen; });
                        if (quit) return;
                        seen = turn;
                    }
                    work();
                    if (--busy == 0) {
                        std::lock_guard<std::mutex> l(m);
                        done.notify_one();
                    }
                }
            });
    }

    ~Team() {
        {
            std::lock_guard<std::mutex> l(m);
            quit = true;
        }
        wake.notify_all();
        for (auto &q : threads) q.join();
    }

    // Runs the job on the parts of [0, n). The thread that calls works too.
    void run(int n, const std::function<void(int, int)> &j, int part) {
        if (n <= part) {
            j(0, n);
            return;
        }
        {
            std::lock_guard<std::mutex> l(m);
            job = &j;
            size = n;
            piece = part;
            next = 0;
            busy = int(threads.size());
            ++turn;
        }
        wake.notify_all();
        work();
        std::unique_lock<std::mutex> l(m);
        done.wait(l, [&] { return busy == 0; });
    }

private:
    void work() {
        for (int a; (a = next.fetch_add(piece)) < size;) (*job)(a, std::min(a + piece, size));
    }

    std::vector<std::thread> threads;
    std::mutex m;
    std::condition_variable wake, done;
    const std::function<void(int, int)> *job = nullptr;
    int size = 0, piece = 1;
    std::atomic<int> next{0}, busy{0};
    uint64_t turn = 0;
    bool quit = false;
};

float sumOf(__m256 v) {
    const __m128 a = _mm_add_ps(_mm256_castps256_ps128(v), _mm256_extractf128_ps(v, 1)),
                 b = _mm_add_ps(a, _mm_movehl_ps(a, a));
    return _mm_cvtss_f32(_mm_add_ss(b, _mm_shuffle_ps(b, b, 1)));
}

// One team for all falls of the program. It starts with the first fall.
Team &team() {
    static Team t;
    return t;
}
} // namespace

double tillotson(bool iron, double density, double heat, double *sound) {
    const Push r = tillotson(kMatter[iron], float(density * 1e-6), float(heat * 1e-6));
    if (sound) *sound = std::sqrt(r.c2) * 1000;
    return r.p * 1e12;
}

double discTemperature(bool iron, double density, double heat) {
    return kelvin(iron, float(density * 1e-6), float(heat * 1e-6));
}

// ------------------------------------------------------------------ the disc that stands still
double FlatEarth::ironThickness() const {
    return mass * ironPart / (kMatter[1].rho0 * 1e6) / (k::pi * radius * radius * 1e6) / 1000;
}

double FlatEarth::thickness() const {
    return ironThickness() +
           mass * (1 - ironPart) / (kMatter[0].rho0 * 1e6) / (k::pi * radius * radius * 1e6) / 1000;
}

double FlatEarth::perArea() const { return mass / (k::pi * radius * radius * 1e6); }

FlatEarth::Pull FlatEarth::pull(double r) const {
    // The disc as a grid of small blocks in polar coordinates round the point of the observer. In these
    // coordinates the area of a block grows with its distance, thus the sum has no infinite values nearby.
    const double H = thickness();
    const int A = 360, S = 240, L = 8;
    Pull sum{0, 0};
    for (int a = 0; a < A; ++a) {
        const double f = (a + .5) * 2 * k::pi / A, c = std::cos(f);
        // From the observer to the edge in this direction
        const double in = radius * radius - r * r * (1 - c * c), far = -r * c + std::sqrt(std::max(in, 0.));
        if (far <= 0) continue;
        for (int i = 0; i < S; ++i) {
            // Steps that grow with the distance
            const double s0 = far * std::pow(double(i) / S, 3), s1 = far * std::pow(double(i + 1) / S, 3),
                         s = (s0 + s1) / 2, area = s * (s1 - s0) * 2 * k::pi / A;
            for (int l = 0; l < L; ++l) {
                const double d = (l + .5) * H / L, q = s * s + d * d, w = area / (q * std::sqrt(q));
                sum.down += w * d;
                sum.inward -= w * s * c;
            }
        }
    }
    const double f = k::G * perArea() / L * 1; // the kilometres cancel: area / distance^2
    return {sum.down * f, sum.inward * f};
}

double FlatEarth::stress() const {
    // The weight of the outer part presses on the inner part: density x pull to the middle, from the middle
    // to the edge.
    const double density = perArea() / (thickness() * 1000);
    double sum = 0;
    const int n = 24;
    for (int i = 0; i < n; ++i) sum += pull(radius * (i + .5) / n).inward * density * radius * 1000 / n;
    return sum;
}

double FlatEarth::fallTime() const {
    // Near the middle the pull grows with the distance as in a pendulum: g = w^2 r. A pendulum needs a
    // quarter of its period to the middle.
    const double r = radius * .5, w2 = pull(r).inward / (r * 1000);
    return k::pi / 2 / std::sqrt(w2);
}

FlatEarth::Sea FlatEarth::sea() const {
    // The surface of the water is at 90 degrees to the pull at each place, thus its slope is inward / down.
    // For small radii the slope grows with r, and the surface is a parabola: height = s r0^2 / 2. Its volume
    // is pi r0^4 s / 4. All seas of the Earth hold 1.335e9 km^3.
    const Pull q = pull(radius * .08);
    const double s = q.inward / q.down / (radius * .08), r0 = std::pow(4 * 1.335e9 / (k::pi * s), .25);
    return {r0, s * r0 * r0 / 2};
}

// ------------------------------------------------------------------ the simulation
void DiscFall::reset(const FlatEarth &d, double detail) {
    disc = d;
    t = 0;
    round = 0;
    fresh = false;
    for (auto *v : {&x, &y, &z, &vx, &vy, &vz, &m, &rho, &u}) v->clear();
    name.clear();
    metal.clear();
    home.clear();
    const double R = d.radius / 1000, iron = d.ironThickness() / 1000, rock = d.thickness() / 1000 - iron;
    // Two sheets of rock, one of iron, two of rock. All pieces have the same mass.
    const double M = d.mass / 1e24, pieces = 36000 * detail, one = M / pieces;
    Rng g{2026};
    auto sheet = [&](double middle, double thick, int kind) {
        const Matter &q = kMatter[kind];
        const double side = std::sqrt(one / (q.rho0 * thick)); // distance of two pieces in the sheet
        const int rings = std::max(1, int(std::round(R / side)));
        const double wide = R / rings;
        for (int i = 0; i < rings; ++i) {
            const double r = (i + .5) * wide, area = 2 * k::pi * r * wide;
            const int n = std::max(3, int(std::round(area / (side * side))));
            const double turn = g.uniform() * 2 * k::pi;
            for (int j = 0; j < n; ++j) {
                const double a = turn + j * 2 * k::pi / n;
                x.push_back(float(r * std::cos(a)));
                y.push_back(float(r * std::sin(a)));
                z.push_back(float(middle));
                m.push_back(float(area * thick * q.rho0 / n));
                rho.push_back(q.rho0);
                metal.push_back(uint8_t(kind));
            }
        }
    };
    const double q = rock / 4;
    sheet(iron / 2 + 1.5 * q, q, 0);
    sheet(iron / 2 + .5 * q, q, 0);
    sheet(0, iron, 1);
    sheet(-iron / 2 - .5 * q, q, 0);
    sheet(-iron / 2 - 1.5 * q, q, 0);
    const size_t n = x.size();
    size_ = std::cbrt(one / kMatter[0].rho0);
    h = float(1.3 * size_);
    u.assign(n, 0);
    for (auto *v :
         {&vx, &vy, &vz, &p, &c, &calm, &gx, &gy, &gz, &pot, &ax, &ay, &az, &dRho, &dU, &work, &full})
        v->assign(n, 0);
    const double w = d.dayHours > 0 ? 2 * k::pi / (d.dayHours * 3.6) : 0; // one turn in 1000 s
    name.resize(n);
    std::iota(name.begin(), name.end(), 0);
    for (size_t i = 0; i < n; ++i) {
        vx[i] = float(-w * y[i]);
        vy[i] = float(w * x[i]);
        home.push_back({x[i], y[i], z[i]});
    }
    ironFirst = metal;
    sort();
    gravity();
    startEnergy = energy();
}

void DiscFall::sort() {
    const int n = count();
    vec3 top(-1e9f);
    low = vec3(1e9f);
    for (int i = 0; i < n; ++i) {
        low = glm::min(low, vec3(x[i], y[i], z[i]));
        top = glm::max(top, vec3(x[i], y[i], z[i]));
    }
    // A cell is as wide as the reach of a piece. Pieces that fly far away would need a huge grid. Thus the
    // grid ends at 30 cells from the middle, and all pieces outside share the cells of the border. They then
    // test some neighbours too many, but the result is correct.
    const float w = 2 * h;
    low = glm::max(low, vec3(-30 * w)) - .01f;
    top = glm::min(top, vec3(30 * w));
    cells = glm::max(glm::ivec3((top - low) / w) + 1, glm::ivec3(1));
    const int total = cells.x * cells.y * cells.z;
    std::vector<int> where(n), first(size_t(total) + 1, 0), to(n);
    for (int i = 0; i < n; ++i) {
        const glm::ivec3 q =
            glm::clamp(glm::ivec3(glm::floor((vec3(x[i], y[i], z[i]) - low) / w)), glm::ivec3(0), cells - 1);
        where[i] = q.x + cells.x * (q.y + cells.y * q.z);
        ++first[size_t(where[i]) + 1];
    }
    for (int i = 0; i < total; ++i) first[size_t(i) + 1] += first[size_t(i)];
    cell = first;
    for (int i = 0; i < n; ++i) to[i] = first[size_t(where[i])]++;
    std::vector<float> buffer(n);
    for (auto *v : {&x, &y, &z, &vx, &vy, &vz, &m, &rho, &u, &calm, &gx, &gy, &gz, &pot}) {
        for (int i = 0; i < n; ++i) buffer[to[i]] = (*v)[i];
        v->swap(buffer);
    }
    std::vector<int> names(n);
    std::vector<uint8_t> kinds(n);
    for (int i = 0; i < n; ++i) {
        names[to[i]] = name[i];
        kinds[to[i]] = metal[i];
    }
    name.swap(names);
    metal.swap(kinds);
}

// The pull of all pieces on all pieces.
//
// The plain sum has 36 000 x 36 000 pairs. This function uses the tree of Barnes and Hut (1986): pieces that
// are near count one by one, and a group that is far away counts as one heavy piece in its centre of mass. A
// group is far away when it looks smaller than about 26 degrees. The result differs from the plain sum by
// less than 1 %.
//
// The cells of sort() are the smallest groups. Eight cells make a cell of the next level, and so on. All
// pieces of one cell use the same list of groups, thus AVX2 can work on 8 of them at the same time.
void DiscFall::gravity() {
    struct Group {
        vec3 middle{0};           // centre of mass
        float mass = 0, size = 0; // size: from the middle to the piece that is farthest away
    };

    struct Level {
        glm::ivec3 n;
        std::vector<Group> g;

        Group &at(int i, int j, int q) { return g[size_t(i + n.x * (j + n.y * q))]; }
    };

    std::vector<Level> tree(1);
    tree[0].n = cells;
    tree[0].g.resize(size_t(cells.x) * cells.y * cells.z);
    std::vector<int> used; // cells that hold pieces
    for (int q = 0; q < int(tree[0].g.size()); ++q) {
        Group &o = tree[0].g[size_t(q)];
        const int from = cell[size_t(q)], to = cell[size_t(q) + 1];
        if (from == to) continue;
        used.push_back(q);
        for (int i = from; i < to; ++i) {
            o.mass += m[i];
            o.middle += m[i] * vec3(x[i], y[i], z[i]);
        }
        o.middle /= o.mass;
        for (int i = from; i < to; ++i)
            o.size = std::max(o.size, glm::distance(o.middle, vec3(x[i], y[i], z[i])));
    }
    while (tree.back().g.size() > 1) {
        Level up, &old = tree.back();
        up.n = (old.n + 1) / 2;
        up.g.resize(size_t(up.n.x) * up.n.y * up.n.z);
        for (int pass = 0; pass < 2; ++pass) {
            for (int q = 0; q < old.n.z; ++q)
                for (int j = 0; j < old.n.y; ++j)
                    for (int i = 0; i < old.n.x; ++i) {
                        const Group &s = old.at(i, j, q);
                        if (s.mass <= 0) continue;
                        Group &o = up.at(i / 2, j / 2, q / 2);
                        if (pass == 0) {
                            o.mass += s.mass;
                            o.middle += s.mass * s.middle;
                        } else
                            o.size = std::max(o.size, glm::distance(o.middle, s.middle) + s.size);
                    }
            if (pass == 0)
                for (Group &o : up.g)
                    if (o.mass > 0) o.middle /= o.mass;
        }
        tree.push_back(std::move(up));
    }
    const float soft = float(.5 * size_) * float(.5 * size_); // two pieces in the same place do not pull
    team().run(
        int(used.size()),
        [&](int first, int last) {
            std::vector<float> X, Y, Z, M; // the list of heavy pieces for one cell

            struct Node {
                int level, i, j, k;
            };

            std::vector<Node> open;
            for (int u_ = first; u_ < last; ++u_) {
                const int own = used[size_t(u_)];
                const Group &me = tree[0].g[size_t(own)];
                X.clear();
                Y.clear();
                Z.clear();
                M.clear();
                open.assign(1, {int(tree.size()) - 1, 0, 0, 0});
                while (!open.empty()) {
                    const Node w = open.back();
                    open.pop_back();
                    Level &l = tree[size_t(w.level)];
                    const Group &o = l.at(w.i, w.j, w.k);
                    if (o.mass <= 0) continue;
                    if (o.size < .45f * (glm::distance(o.middle, me.middle) - me.size)) {
                        X.push_back(o.middle.x);
                        Y.push_back(o.middle.y);
                        Z.push_back(o.middle.z);
                        M.push_back(o.mass);
                    } else if (w.level == 0) { // near: all pieces
                        const int q = w.i + cells.x * (w.j + cells.y * w.k);
                        const auto add = [&](std::vector<float> &to, const std::vector<float> &v) {
                            to.insert(to.end(), v.begin() + cell[size_t(q)], v.begin() + cell[size_t(q) + 1]);
                        };
                        add(X, x);
                        add(Y, y);
                        add(Z, z);
                        add(M, m);
                    } else {
                        const glm::ivec3 below = tree[size_t(w.level) - 1].n;
                        for (int c8 = 0; c8 < 8; ++c8) {
                            const Node s{w.level - 1, w.i * 2 + (c8 & 1), w.j * 2 + (c8 >> 1 & 1),
                                         w.k * 2 + (c8 >> 2)};
                            if (s.i < below.x && s.j < below.y && s.k < below.z) open.push_back(s);
                        }
                    }
                }
                while (X.size() % 8) { // fill the last group of eight with pieces without mass
                    for (auto *v : {&X, &Y, &Z}) v->push_back(1e6f);
                    M.push_back(0);
                }
                const int n = int(X.size());
                const __m256 eps = _mm256_set1_ps(soft), half = _mm256_set1_ps(.5f),
                             three = _mm256_set1_ps(3);
                for (int i = cell[size_t(own)]; i < cell[size_t(own) + 1]; ++i) {
                    const __m256 xi = _mm256_set1_ps(x[i]), yi = _mm256_set1_ps(y[i]),
                                 zi = _mm256_set1_ps(z[i]);
                    __m256 sx = _mm256_setzero_ps(), sy = sx, sz = sx, sp = sx;
                    for (int j = 0; j < n; j += 8) {
                        const __m256 dx = _mm256_sub_ps(_mm256_loadu_ps(&X[j]), xi),
                                     dy = _mm256_sub_ps(_mm256_loadu_ps(&Y[j]), yi),
                                     dz = _mm256_sub_ps(_mm256_loadu_ps(&Z[j]), zi);
                        const __m256 q =
                            _mm256_fmadd_ps(dx, dx, _mm256_fmadd_ps(dy, dy, _mm256_fmadd_ps(dz, dz, eps)));
                        // 1 / sqrt(q): a fast estimate, and one step of Newton makes it exact to 7 digits
                        __m256 s = _mm256_rsqrt_ps(q);
                        s = _mm256_mul_ps(_mm256_mul_ps(half, s),
                                          _mm256_fnmadd_ps(_mm256_mul_ps(q, s), s, three));
                        const __m256 w = _mm256_mul_ps(_mm256_loadu_ps(&M[j]), s),
                                     f = _mm256_mul_ps(w, _mm256_mul_ps(s, s));
                        sp = _mm256_add_ps(sp, w);
                        sx = _mm256_fmadd_ps(f, dx, sx);
                        sy = _mm256_fmadd_ps(f, dy, sy);
                        sz = _mm256_fmadd_ps(f, dz, sz);
                    }
                    gx[i] = G * sumOf(sx);
                    gy[i] = G * sumOf(sy);
                    gz[i] = G * sumOf(sz);
                    pot[i] = -G * (sumOf(sp) - m[i] / std::sqrt(soft)); // without the piece itself
                }
            }
        },
        8);
    // The groups make a small error, and the pieces would then pull the whole body a little to one side. But
    // no body can move itself: take the mean away.
    dvec3 sum(0);
    double all = 0;
    for (int i = 0; i < count(); ++i) {
        sum += double(m[i]) * dvec3(gx[i], gy[i], gz[i]);
        all += m[i];
    }
    const vec3 mean(sum / all);
    for (int i = 0; i < count(); ++i) {
        gx[i] -= mean.x;
        gy[i] -= mean.y;
        gz[i] -= mean.z;
    }
}

void DiscFall::state() {
    team().run(
        count(),
        [&](int a, int b) {
            for (int i = a; i < b; ++i) {
                const Push r = tillotson(kMatter[metal[i]], rho[i], u[i]);
                p[i] = r.p;
                c[i] = std::sqrt(r.c2);
            }
        },
        2048);
}

// Pressure, friction and heat. The kernel is the curve C2 of Wendland: W = 21 / (16 pi h^3) (1 - q/2)^4 (2q +
// 1). Its slope is dW/dr / r = -5 * 21 / (16 pi h^5) (1 - q/2)^3.
void DiscFall::forces() {
    state();
    const int n = count();
    const float w = 2 * h, slope = float(-5 * 21 / (16 * k::pi * std::pow(h, 5)));
    std::atomic<float> fast{0}; // the largest speed of a wave, all threads raise it
    team().run(
        n,
        [&](int from, int to) {
            const __m256 one = _mm256_set1_ps(1), half = _mm256_set1_ps(.5f), reach = _mm256_set1_ps(w * w),
                         over = _mm256_set1_ps(.5f / h), zero = _mm256_setzero_ps(),
                         S = _mm256_set1_ps(slope), H = _mm256_set1_ps(h),
                         least = _mm256_set1_ps(.01f * h * h), four = _mm256_set1_ps(4),
                         A = _mm256_set1_ps(1.5f), B = _mm256_set1_ps(3);
            float most = 0;
            for (int i = from; i < to; ++i) {
                const glm::ivec3 q = glm::clamp(glm::ivec3(glm::floor((vec3(x[i], y[i], z[i]) - low) / w)),
                                                glm::ivec3(0), cells - 1);
                const __m256 xi = _mm256_set1_ps(x[i]), yi = _mm256_set1_ps(y[i]), zi = _mm256_set1_ps(z[i]),
                             vxi = _mm256_set1_ps(vx[i]), vyi = _mm256_set1_ps(vy[i]),
                             vzi = _mm256_set1_ps(vz[i]), pi = _mm256_set1_ps(p[i]),
                             ci = _mm256_set1_ps(c[i]), ri = _mm256_set1_ps(rho[i]),
                             oi = _mm256_set1_ps(1 / rho[i]), fi = _mm256_set1_ps(calm[i]);
                __m256 X = zero, Y = zero, Z = zero, spread = zero, heat = zero, rx = zero, room = zero,
                       ry = zero, rz = zero, hard = zero;
                for (int kz = std::max(q.z - 1, 0); kz <= std::min(q.z + 1, cells.z - 1); ++kz)
                    for (int ky = std::max(q.y - 1, 0); ky <= std::min(q.y + 1, cells.y - 1); ++ky) {
                        const int row = cells.x * (ky + cells.y * kz),
                                  a = cell[size_t(row + std::max(q.x - 1, 0))],
                                  b = cell[size_t(row + std::min(q.x + 1, cells.x - 1)) + 1];
                        for (int j = a; j < b; j += 8) {
                            // The last group can have fewer than 8 pieces. The mask switches the others off.
                            const int left = b - j;
                            __m256i lane = _mm256_cmpgt_epi32(_mm256_set1_epi32(left),
                                                              _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7));
                            auto get = [&](const std::vector<float> &v) {
                                return left >= 8 ? _mm256_loadu_ps(&v[j]) : _mm256_maskload_ps(&v[j], lane);
                            };
                            const __m256 dx = _mm256_sub_ps(xi, get(x)), dy = _mm256_sub_ps(yi, get(y)),
                                         dz = _mm256_sub_ps(zi, get(z));
                            const __m256 d2 =
                                _mm256_fmadd_ps(dx, dx, _mm256_fmadd_ps(dy, dy, _mm256_mul_ps(dz, dz)));
                            __m256 on = _mm256_and_ps(_mm256_castsi256_ps(lane),
                                                      _mm256_and_ps(_mm256_cmp_ps(d2, reach, _CMP_LT_OQ),
                                                                    _mm256_cmp_ps(d2, zero, _CMP_GT_OQ)));
                            if (!_mm256_movemask_ps(on)) continue;
                            const __m256 d = _mm256_sqrt_ps(d2), f = _mm256_fnmadd_ps(d, over, one),
                                         // mass x slope of the kernel / distance
                                g = _mm256_and_ps(on, _mm256_mul_ps(_mm256_mul_ps(get(m), S),
                                                                    _mm256_mul_ps(f, _mm256_mul_ps(f, f))));
                            const __m256 wx = _mm256_sub_ps(vxi, get(vx)), wy = _mm256_sub_ps(vyi, get(vy)),
                                         wz = _mm256_sub_ps(vzi, get(vz));
                            const __m256 vr =
                                _mm256_fmadd_ps(wx, dx, _mm256_fmadd_ps(wy, dy, _mm256_mul_ps(wz, dz)));
                            const __m256 rj = _mm256_blendv_ps(one, get(rho), on),
                                         oj = _mm256_div_ps(one, rj), both = _mm256_mul_ps(oi, oj);
                            // Friction of Monaghan, only for pieces that come nearer to each other. The
                            // factor of Balsara (`calm`) switches it off where the matter only turns.
                            __m256 mu = _mm256_div_ps(_mm256_mul_ps(H, _mm256_min_ps(vr, zero)),
                                                      _mm256_add_ps(d2, least));
                            mu = _mm256_mul_ps(mu, _mm256_mul_ps(half, _mm256_add_ps(fi, get(calm))));
                            const __m256 cm = _mm256_mul_ps(half, _mm256_add_ps(ci, get(c))),
                                         rm = _mm256_mul_ps(half, _mm256_add_ps(ri, rj));
                            const __m256 rub = _mm256_div_ps(
                                _mm256_mul_ps(mu, _mm256_fmsub_ps(B, mu, _mm256_mul_ps(A, cm))), rm);
                            hard = _mm256_max_ps(hard, _mm256_and_ps(on, _mm256_sub_ps(zero, mu)));
                            const __m256 push =
                                _mm256_mul_ps(g, _mm256_fmadd_ps(_mm256_add_ps(pi, get(p)), both, rub));
                            X = _mm256_fnmadd_ps(push, dx, X);
                            Y = _mm256_fnmadd_ps(push, dy, Y);
                            Z = _mm256_fnmadd_ps(push, dz, Z);
                            const __m256 gv = _mm256_mul_ps(g, oj); // volume x slope
                            spread = _mm256_fmadd_ps(gv, vr, spread);
                            // the kernel itself: (1 - q/2)^4 (2q + 1)
                            room = _mm256_fmadd_ps(
                                _mm256_and_ps(on, _mm256_mul_ps(get(m), oj)),
                                _mm256_mul_ps(_mm256_mul_ps(_mm256_mul_ps(f, f), _mm256_mul_ps(f, f)),
                                              _mm256_fmadd_ps(d, _mm256_mul_ps(four, over), one)),
                                room);
                            heat = _mm256_fmadd_ps(_mm256_mul_ps(g, rub), vr, heat);
                            rx = _mm256_fmadd_ps(gv, _mm256_fmsub_ps(wy, dz, _mm256_mul_ps(wz, dy)), rx);
                            ry = _mm256_fmadd_ps(gv, _mm256_fmsub_ps(wz, dx, _mm256_mul_ps(wx, dz)), ry);
                            rz = _mm256_fmadd_ps(gv, _mm256_fmsub_ps(wx, dy, _mm256_mul_ps(wy, dx)), rz);
                        }
                    }
                ax[i] = sumOf(X);
                ay[i] = sumOf(Y);
                az[i] = sumOf(Z);
                work[i] = ax[i] * vx[i] + ay[i] * vy[i] + az[i] * vz[i];
                full[i] = float(21 / (16 * k::pi) / (h * h * h)) * (sumOf(room) + m[i] / rho[i]);
                const float div = sumOf(spread); // minus the divergence of the speed
                dRho[i] = rho[i] * div;
                dU[i] = p[i] / rho[i] * div + .5f * sumOf(heat);
                const float cx = sumOf(rx), cy = sumOf(ry), cz = sumOf(rz), D = std::abs(div),
                            C = std::sqrt(cx * cx + cy * cy + cz * cz);
                calm[i] = D / (D + C + .0001f * c[i] / h);
                float lanes[8];
                _mm256_storeu_ps(lanes, hard);
                most = std::max(most, c[i] + 2 * *std::max_element(lanes, lanes + 8));
            }
            float now = fast;
            while (now < most && !fast.compare_exchange_weak(now, most)) {}
        },
        256);
    // A wave may cross only a part of a piece in one step
    dt = std::min(.16 * h / std::max(float(fast), .1f), .05);
}

// One step is a group of kSlow small steps. Gravity changes slowly, thus it pushes only at the start and at
// the end of the group, while the pressure pushes in each small step ("multiple time steps", Tuckerman 1992).
// Each push uses the places of the same moment, thus it cannot change the sum of the spin.
void DiscFall::step() {
    constexpr int kSlow = 10;
    const int n = count();
    if (!fresh) {
        sort();
        gravity();
        forces();
        fresh = true;
    }
    auto pull = [&](float s) {
        team().run(
            n,
            [&](int a, int b) {
                for (int i = a; i < b; ++i) {
                    vx[i] += s * gx[i];
                    vy[i] += s * gy[i];
                    vz[i] += s * gz[i];
                }
            },
            4096);
    };
    // Speed and heat change by half a step, then the places by a full step, then speed and heat again
    auto push = [&](float s) {
        team().run(
            n,
            [&](int a, int b) {
                for (int i = a; i < b; ++i) {
                    // forces() calculated the heat with the speed of its own moment. But the speed changes in
                    // the push, and the matter then takes up a little more energy. The heat pays for it, thus
                    // the sum of all energy stays the same.
                    const float a2 = ax[i] * ax[i] + ay[i] * ay[i] + az[i] * az[i],
                                more = ax[i] * vx[i] + ay[i] * vy[i] + az[i] * vz[i] + .5f * s * a2 - work[i];
                    vx[i] += s * ax[i];
                    vy[i] += s * ay[i];
                    vz[i] += s * az[i];
                    const Matter &q = kMatter[metal[i]];
                    rho[i] = std::clamp(rho[i] * std::exp(s * dRho[i] / rho[i]), .02f * q.rho0, 4 * q.rho0);
                    // A piece that flies alone has no neighbour that could press on it. Its matter then
                    // expands.
                    if (full[i] < .3f && rho[i] > q.rho0)
                        rho[i] = q.rho0 + (rho[i] - q.rho0) * std::exp(-s / .05f);
                    u[i] = std::max(u[i] + s * (dU[i] - more), 0.f);
                }
            },
            2048);
    };
    double whole = 0;
    for (int k = 0; k < kSlow; ++k) {
        const float s = float(dt);
        // The first half of the push of gravity needs the length of the group. It is not known yet, because
        // each small step has its own length. Thus each group uses the length that the first step promises.
        if (k == 0) {
            whole = dt * kSlow;
            pull(float(whole / 2));
        }
        const float part = k == 0 ? s : float(whole / kSlow);
        push(part / 2);
        team().run(
            n,
            [&](int a, int b) {
                for (int i = a; i < b; ++i) {
                    x[i] += part * vx[i];
                    y[i] += part * vy[i];
                    z[i] += part * vz[i];
                }
            },
            4096);
        sort();
        forces();
        push(part / 2);
        t += part;
    }
    gravity();
    pull(float(whole / 2));
}

double DiscFall::energy() const {
    double e = 0;
    for (int i = 0; i < count(); ++i)
        e += m[i] * (.5 * (double(vx[i]) * vx[i] + double(vy[i]) * vy[i] + double(vz[i]) * vz[i]) + u[i] +
                     .5 * pot[i]);
    return e * 1e30; // J
}

dvec3 DiscFall::momentum() const {
    dvec3 s(0);
    for (int i = 0; i < count(); ++i) s += double(m[i]) * dvec3(vx[i], vy[i], vz[i]);
    return s;
}

double DiscFall::spin() const {
    double s = 0;
    for (int i = 0; i < count(); ++i) s += double(m[i]) * (double(x[i]) * vy[i] - double(y[i]) * vx[i]);
    return s;
}

DiscFrame DiscFall::frame() const {
    DiscFrame f;
    const int n = count();
    f.time = t * 1000;
    f.pieces.resize(n);
    float far = 1, fast = .1f;
    for (int i = 0; i < n; ++i) {
        far = std::max({far, std::abs(x[i]), std::abs(y[i]), std::abs(z[i])});
        fast = std::max({fast, std::abs(vx[i]), std::abs(vy[i]), std::abs(vz[i])});
    }
    far = std::min(far, 400.f); // farther pieces stay at the border: nobody sees them
    f.scale = far / 32767;
    f.speed = fast / 32767;
    double M = 0;
    for (int i = 0; i < n; ++i) {
        const float T = kelvin(metal[i], rho[i], u[i]);
        auto part = [](float v, float s) { return int16_t(std::clamp(v / s, -32767.f, 32767.f)); };
        DiscFrame::Piece &q = f.pieces[name[i]];
        q = {part(x[i], f.scale),
             part(y[i], f.scale),
             part(z[i], f.scale),
             part(vx[i], f.speed),
             part(vy[i], f.speed),
             part(vz[i], f.speed),
             uint16_t(std::min(T * 4, 65535.f)),
             uint16_t(std::min(1000 * kMatter[metal[i]].rho0 / rho[i], 65535.f))};
        M += m[i];
        f.warm += m[i] * T;
        f.hottest = std::max(f.hottest, double(T));
        const Matter &a = kMatter[metal[i]];
        const float e = std::max(u[i] - cold().at(metal[i], rho[i]), 0.f),
                    toMelt = (a.melts - 300) * a.warmth;
        f.molten += m[i] * std::clamp((e - toMelt) / a.melt, 0.f, 1.f);
        if (rho[i] < a.rho0) f.vapour += m[i] * std::clamp((u[i] - a.Eiv) / (a.Ecv - a.Eiv), 0.f, 1.f);
        f.pressure = std::max(f.pressure, double(p[i]) * 1e12);
        f.heatMade += m[i] * e * 1e30;
    }
    f.warm /= M;
    f.molten /= M;
    f.vapour /= M;
    // The middle of the body: the place where the matter is densest, found by looking in smaller and smaller
    // balls
    dvec3 o(0), ov(0);
    for (double R : {20., 12., 9., 9.}) {
        dvec3 s(0), sv(0);
        double w = 0;
        for (int i = 0; i < n; ++i) {
            const dvec3 r(x[i], y[i], z[i]);
            if (glm::distance(r, o) > R) continue;
            s += double(m[i]) * r;
            sv += double(m[i]) * dvec3(vx[i], vy[i], vz[i]);
            w += m[i];
        }
        if (w > 0) {
            o = s / w;
            ov = sv / w;
        }
    }
    // Size: the borders that hold 99 % of the matter that has neighbours, along the axis and across it
    std::vector<float> up, out, fastest;
    double inertia = 0, turn = 0;
    for (int i = 0; i < n; ++i) {
        const dvec3 r = dvec3(x[i], y[i], z[i]) - o, v = dvec3(vx[i], vy[i], vz[i]) - ov;
        fastest.push_back(float(glm::length(v)));
        const double e = .5 * glm::dot(v, v) + pot[i], axis = std::hypot(r.x, r.y);
        if (e > 0 && glm::length(r) > 12) f.lost += m[i] / M;
        if (full[i] < .35f || glm::length(r) > 24) continue; // a single piece far from the others
        up.push_back(float(std::abs(r.z)));
        out.push_back(float(axis));
        if (axis < 4) {
            inertia += m[i] * axis * axis;
            turn += m[i] * (r.x * v.y - r.y * v.x);
        }
    }
    auto at = [](std::vector<float> &v, double part) {
        if (v.empty()) return 0.;
        auto q = v.begin() + ptrdiff_t(part * double(v.size() - 1));
        std::nth_element(v.begin(), q, v.end());
        return double(*q);
    };
    f.width = 2000 * at(out, .99) + size_ * 500;
    f.height = 2000 * at(up, .99) + size_ * 500;
    f.fastest = at(fastest, .99);
    const double w = inertia > 0 ? turn / inertia : 0; // for each 1000 s
    f.dayHours = std::abs(w) > 1e-4 ? 2 * k::pi / std::abs(w) / 3.6 : 0;
    f.energyError = startEnergy != 0 && f.heatMade > 1e30 ? (energy() - startEnergy) / f.heatMade : 0;
    return f;
}

// ------------------------------------------------------------------ the thread
LiveFall::LiveFall(const FlatEarth &disc, double detail) {
    fall.reset(disc, detail);
    frames.push_back(std::make_shared<DiscFrame>(fall.frame()));
    thread = std::thread([this] { work(); });
}

LiveFall::~LiveFall() {
    quit = true;
    if (thread.joinable()) thread.join();
}

void LiveFall::work() {
    workAlone();
    double turned = 0;
    while (!quit && fall.time() < kEnd) {
        const double last = fall.time();
        // One frame for each 90 seconds of the fall, and later, when the changes are slow, for each 3 minutes
        const double next = last + (last < 3 * 3600 ? 90 : 180) - 1;
        while (!quit && fall.time() < next) fall.step();
        if (quit) return;
        auto f = std::make_shared<DiscFrame>(fall.frame());
        if (f->dayHours > 0) turned += 2 * k::pi * (f->time - last) / (f->dayHours * 3600);
        f->turned = turned;
        {
            std::lock_guard<std::mutex> l(m);
            frames.push_back(std::move(f));
        }
        till = fall.time();
    }
}

void LiveFall::at(double time, DiscMoment &out) const {
    std::shared_ptr<const DiscFrame> a, b;
    {
        std::lock_guard<std::mutex> l(m);
        auto i = std::upper_bound(frames.begin(), frames.end(), time,
                                  [](double t, const auto &f) { return t < f->time; });
        const size_t n =
            std::clamp<size_t>(size_t(i - frames.begin()), 1, std::max<size_t>(frames.size() - 1, 1));
        a = frames[n - 1];
        b = frames[std::min(n, frames.size() - 1)];
    }
    const double span = b->time - a->time;
    const float f = span > 0 ? float(std::clamp((time - a->time) / span, 0., 1.)) : 0.f,
                s = float(span / 1000); // in 1000 s, because the speeds are in km/s
    // The curve of Hermite: it has the right places and the right speeds at both ends
    const float f2 = f * f, f3 = f2 * f, h0 = 2 * f3 - 3 * f2 + 1, h1 = (f3 - 2 * f2 + f) * s,
                h2 = 3 * f2 - 2 * f3, h3 = (f3 - f2) * s;
    const size_t n = a->pieces.size();
    out.place.resize(n);
    out.heat.resize(n);
    out.loose.resize(n);
    parallelFor(
        int(n),
        [&](int from, int to) {
            for (int i = from; i < to; ++i) {
                const auto &p = a->pieces[size_t(i)], &q = b->pieces[size_t(i)];
                out.place[size_t(i)] =
                    vec3(p.x, p.y, p.z) * (a->scale * h0) + vec3(p.vx, p.vy, p.vz) * (a->speed * h1) +
                    vec3(q.x, q.y, q.z) * (b->scale * h2) + vec3(q.vx, q.vy, q.vz) * (b->speed * h3);
                out.heat[size_t(i)] = (p.heat * (1 - f) + q.heat * f) * .25f;
                out.loose[size_t(i)] = (p.loose * (1 - f) + q.loose * f) * .001f;
            }
        },
        4096);
    DiscFrame &o = out.now;
    o.time = a->time + span * f;
    for (double DiscFrame::*v :
         {&DiscFrame::width, &DiscFrame::height, &DiscFrame::warm, &DiscFrame::hottest, &DiscFrame::molten,
          &DiscFrame::vapour, &DiscFrame::pressure, &DiscFrame::fastest, &DiscFrame::lost,
          &DiscFrame::dayHours, &DiscFrame::turned, &DiscFrame::heatMade, &DiscFrame::energyError})
        o.*v = (*a).*v * (1 - f) + (*b).*v * f;
}

// ------------------------------------------------------------------ the picture with three dimensions
// Does the parts 0 to n - 1 of a job on some threads. A thread that is ready takes the next part, thus a part
// with much work does not hold up the others.
template <class Job>
static void share(int n, int threads, const Job &job) {
    std::atomic<int> next{0};
    const auto work = [&] {
        for (int i; (i = next++) < n;) job(i);
    };
    std::vector<std::thread> team;
    for (int i = 1; i < std::min(threads, n); ++i) team.emplace_back(work);
    work(); // the thread that calls does its part too
    for (auto &t : team) t.join();
}

void DiscField::build(const DiscMoment &s, const std::vector<vec3> &start, const std::vector<uint8_t> &iron,
                      double spacing, int threads) {
    const int count = int(s.place.size());
    // The box holds 99.6 % of the pieces in each direction. Single pieces far outside must not make it large.
    const vec3 most(vec3(kWide, kWide, kHigh) * (kCell * .5f) - 4 * kCell);
    vec3 from, to;
    std::vector<float> line(static_cast<size_t>(count));
    for (int c = 0; c < 3; ++c) {
        for (int i = 0; i < count; ++i) line[size_t(i)] = s.place[size_t(i)][c];
        const auto at = [&](double part) {
            auto q = line.begin() + ptrdiff_t(part * (count - 1));
            std::nth_element(line.begin(), q, line.end());
            return *q;
        };
        from[c] = std::clamp(at(.002), -most[c], 0.f);
        to[c] = std::clamp(at(.998), 0.f, most[c]);
    }
    // The cells always stay at the same places, thus the picture does not flicker when the box grows.
    const glm::ivec3 a = glm::ivec3(glm::floor(from / kCell)) - 4, b = glm::ivec3(glm::ceil(to / kCell)) + 4;
    low = vec3(a) * kCell;
    n = b - a;
    const size_t total = size_t(n.x) * n.y * n.z;
    way.assign(total, vec4(0));
    matter.assign(total, vec4(0));
    weight.assign(total, 0);
    const float one = float(spacing * spacing * spacing); // the space of one piece of rock, (1000 km)^3
    // Matter that flies freely is a mist of drops and stones, not a ball. Thus a piece with few neighbours
    // spreads over more cells. Count the neighbours in a coarse grid of blocks, two cells wide.
    const glm::ivec3 nb = n / 2 + 1;
    std::vector<float> near(size_t(nb.x) * nb.y * nb.z, 0.f);
    const auto blockOf = [&](vec3 p) {
        return glm::clamp(glm::ivec3(glm::floor((p - low) / (2 * kCell))), glm::ivec3(0), nb - 1);
    };
    for (int i = 0; i < count; ++i) {
        const glm::ivec3 b = blockOf(s.place[size_t(i)]);
        near[size_t(b.x) + size_t(nb.x) * (size_t(b.y) + size_t(nb.y) * b.z)] += 1;
    }
    const float late = glm::smoothstep(1.2f, 2.5f, float(s.now.time / 3600)); // a liquid has a smooth surface
    std::vector<float> wide(static_cast<size_t>(count)); // radius of each piece in the picture, 1000 km
    constexpr int kPart = 4096;                          // pieces in one part of the work
    share((count + kPart - 1) / kPart, threads, [&](int part_) {
        for (int i = part_ * kPart; i < std::min(count, (part_ + 1) * kPart); ++i) {
            const glm::ivec3 b = blockOf(s.place[size_t(i)]), b0 = glm::max(b - 1, glm::ivec3(0)),
                             b1 = glm::min(b + 1, nb - 1);
            float sum = 0;
            for (int z = b0.z; z <= b1.z; ++z)
                for (int y = b0.y; y <= b1.y; ++y)
                    for (int x = b0.x; x <= b1.x; ++x)
                        sum += near[size_t(x) + size_t(nb.x) * (size_t(y) + size_t(nb.y) * z)];
            const float part = sum * one / (216 * kCell * kCell * kCell); // 3 x 3 x 3 blocks = 216 cells
            const float big = std::cbrt(std::clamp(s.loose[size_t(i)], .5f, 4.f)) *
                              std::clamp(std::cbrt(.25f / part), 1.f, 2.6f);
            wide[size_t(i)] = std::max((2.f + .6f * late) * float(spacing) * big, 1.6f * kCell);
        }
    });
    // Each group of layers adds up the pieces that touch it. Two threads never write into the same layer.
    constexpr int kLayers = 4;
    share((n.z + kLayers - 1) / kLayers, threads, [&](int part_) {
        const int z0 = part_ * kLayers, z1 = std::min(n.z, z0 + kLayers);
        const float zLow = low.z + z0 * kCell, zHigh = low.z + z1 * kCell;
        for (int i = 0; i < count; ++i) {
            const vec3 p = s.place[size_t(i)];
            const float r = wide[size_t(i)];
            if (p.z + r < zLow || p.z - r > zHigh) continue;
            const vec3 q = (p - low) / kCell - .5f; // in cells, from the middle of the first cell
            const float R = r / kCell;
            const glm::ivec3 i0 = glm::max(glm::ivec3(glm::ceil(q - R)), glm::ivec3(0, 0, z0)),
                             i1 = glm::min(glm::ivec3(glm::floor(q + R)), glm::ivec3(n.x, n.y, z1) - 1);
            const float metal = iron[size_t(i)],
                        room = one * s.loose[size_t(i)] * (metal > 0 ? .0035f / .0078f : 1),
                        unit = room * float(21 / (2 * k::pi)) / (r * r * r);
            const vec3 w = p - start[size_t(i)];
            const vec4 add(w, 1), add2(s.heat[size_t(i)], metal, glm::dot(w, w), 0);
            for (int z = i0.z; z <= i1.z; ++z)
                for (int y = i0.y; y <= i1.y; ++y) {
                    const float d2 = (z - q.z) * (z - q.z) + (y - q.y) * (y - q.y);
                    if (d2 >= R * R) continue;
                    size_t c = size_t(i0.x) + size_t(n.x) * (size_t(y) + size_t(n.y) * z);
                    for (int x = i0.x; x <= i1.x; ++x, ++c) {
                        const float d = std::sqrt(d2 + (x - q.x) * (x - q.x)) / R;
                        if (d >= 1) continue;
                        const float k1 = (1 - d) * (1 - d), W = unit * k1 * k1 * (4 * d + 1);
                        way[c] += add * W;
                        matter[c] += add2 * W;
                        weight[c] += W;
                    }
                }
        }
        for (size_t c = size_t(n.x) * n.y * z0; c < size_t(n.x) * n.y * z1; ++c) {
            const float w = weight[c];
            if (w <= 1e-5f) continue;
            way[c] = vec4(vec3(way[c]) / w, std::min(w, 2.f));
            matter[c] /= w;
            const vec3 u(way[c]);
            matter[c].z = std::sqrt(std::max(matter[c].z - glm::dot(u, u), 0.f));
            matter[c].w = 1;
        }
    });
    // The air above the ground and the wall of ice move with the ground below them. Thus the empty cells
    // beside the matter take the mean movement of their neighbours, three times.
    const int next[6] = {1, -1, n.x, -n.x, n.x * n.y, -n.x * n.y};
    std::vector<std::pair<size_t, vec4>> fresh;
    for (int pass = 0; pass < 3; ++pass) {
        fresh.clear();
        for (int z = 1; z < n.z - 1; ++z)
            for (int y = 1; y < n.y - 1; ++y) {
                size_t c = 1 + size_t(n.x) * (size_t(y) + size_t(n.y) * z);
                for (int x = 1; x < n.x - 1; ++x, ++c) {
                    if (weight[c] > 1e-5f) continue;
                    vec4 sum(0);
                    for (int d : next)
                        if (const size_t o = c + ptrdiff_t(d); weight[o] > 1e-5f)
                            sum += vec4(vec3(way[o]), 1);
                    if (sum.w > 0) fresh.push_back({c, sum});
                }
            }
        for (auto &[c, sum] : fresh) {
            way[c] = vec4(vec3(sum) / sum.w, 0);
            matter[c].w = 1;
            weight[c] = 1;
        }
    }
    single.clear();
    for (int i = 0; i < count; ++i) {
        const glm::ivec3 q(glm::floor((s.place[size_t(i)] - low) / kCell));
        const bool in = q.x >= 0 && q.y >= 0 && q.z >= 0 && q.x < n.x && q.y < n.y && q.z < n.z;
        if (!in || way[size_t(q.x) + size_t(n.x) * (size_t(q.y) + size_t(n.y) * q.z)].w < .09f)
            single.push_back(i);
    }
    findEmpty(s.now.time / 3600 > 1);
}

// Fills the list `empty`.
void DiscField::findEmpty(bool mist) {
    blocks = (n + kBlock - 1) / kBlock;
    empty.assign(size_t(blocks.x) * blocks.y * blocks.z, 255);
    const auto at = [&](int x, int y, int z) -> uint8_t & {
        return empty[size_t(x) + size_t(blocks.x) * (size_t(y) + size_t(blocks.y) * z)];
    };
    // A block with matter gets 0. matter.w is 1 in each cell that holds matter or stands beside it. Later the
    // whole box holds a very thin mist, which the shader does not draw below .015. It counts as empty space.
    size_t c = 0;
    for (int z = 0; z < n.z; ++z)
        for (int y = 0; y < n.y; ++y)
            for (int x = 0; x < n.x; ++x, ++c)
                if (mist ? way[c].w > .012f : matter[c].w > 0) at(x / kBlock, y / kBlock, z / kBlock) = 0;
    // The distance on a grid where a step to the side, up or across a corner counts 1. One way is enough for
    // each axis: the largest of the three distances is the result, thus the axes can follow each other.
    const auto sweep = [&](glm::ivec3 step, glm::ivec3 size, int axis) {
        for (int z = 0; z < size.z; ++z)
            for (int y = 0; y < size.y; ++y)
                for (int x = 0; x < size.x; ++x) {
                    const glm::ivec3 o(x, y, z);
                    uint8_t old[64];
                    const int count = std::min(blocks[axis], 64);
                    for (int i = 0; i < count; ++i) {
                        const glm::ivec3 q = o + step * i;
                        old[i] = at(q.x, q.y, q.z);
                    }
                    for (int i = 0; i < count; ++i) {
                        int best = 255;
                        for (int j = 0; j < count; ++j)
                            best = std::min(best, std::max<int>(old[j], std::abs(i - j)));
                        const glm::ivec3 q = o + step * i;
                        at(q.x, q.y, q.z) = uint8_t(best);
                    }
                }
    };
    sweep({1, 0, 0}, {1, blocks.y, blocks.z}, 0);
    sweep({0, 1, 0}, {blocks.x, 1, blocks.z}, 1);
    sweep({0, 0, 1}, {blocks.x, blocks.y, 1}, 2);
}
} // namespace qc
