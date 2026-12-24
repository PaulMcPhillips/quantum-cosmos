#include "tissue.h"
#include <algorithm>
#include <cmath>

namespace qc {
static vec3 unit(vec3 v) {
    const float l = glm::length(v);
    return l > 1e-9f ? v / l : vec3(0, 0, 1);
}

// Any direction at a right angle to n
static vec3 beside(vec3 n) {
    return unit(glm::cross(n, std::abs(n.z) < .8f ? vec3(0, 0, 1) : vec3(1, 0, 0)));
}

void Tissue::ball(int n, uint64_t seed) {
    s = {};
    Rng g{hash64(seed * 3 + 11)};
    const float R = std::cbrt(float(n)) * 1.05f;
    for (int i = 0; i < n; ++i) {
        Cell c;
        c.pos = vec3(g.direction()) * (R * float(std::cbrt(g.uniform())));
        c.p = vec3(g.direction());
        c.q = beside(c.p);
        c.id = s.ids++;
        s.cell.push_back(c);
    }
    neighbours();
}

void Tissue::hollow(int n, uint64_t seed, bool order) {
    s = {};
    Rng g{hash64(seed * 5 + 1)};
    // One cell needs the area 0.866 rest^2 in a sheet.
    const float R = std::sqrt(n * .866f * rest * rest / 12.566f);
    for (int i = 0; i < n; ++i) { // the spiral of Fibonacci gives equal distances
        const float z = 1 - 2 * (i + .5f) / n, a = i * 2.399963f, r = std::sqrt(1 - z * z);
        Cell c;
        c.p = vec3(r * std::cos(a), r * std::sin(a), z);
        c.pos = c.p * R + vec3(g.direction()) * .05f;
        // Ordered: the arrows q go around the axis, as the circles of latitude on a globe.
        const vec3 around = glm::cross(vec3(0, 0, 1), c.p);
        c.q = order && glm::length(around) > .05f ? unit(around) : beside(c.p);
        if (!order) {
            const float t = float(g.uniform() * 6.283);
            c.q = c.q * std::cos(t) + glm::cross(c.p, c.q) * std::sin(t);
        }
        c.id = s.ids++;
        s.cell.push_back(c);
    }
    neighbours();
}

void Tissue::sheet(int n, uint64_t seed) {
    s = {};
    Rng g{hash64(seed * 7 + 5)};
    const int w = int(std::sqrt(n * .8f)), h = n / std::max(1, w);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) { // a pattern of hexagons, as in a honeycomb
            Cell c;
            c.pos = vec3((x + .5f * (y & 1) - w * .5f) * rest, (y - h * .5f) * rest * .866f,
                         float(g.normal()) * .05f);
            c.p = vec3(0, 0, 1);
            c.q = vec3(0, 1, 0);
            c.id = s.ids++;
            s.cell.push_back(c);
        }
    neighbours();
}

void Tissue::egg(int divisions) {
    s = {};
    Cell c;
    c.pos = vec3(0);
    c.p = vec3(0, 0, 1);
    c.q = vec3(1, 0, 0);
    c.size = std::cbrt(float(1 << divisions));
    c.id = s.ids++;
    c.next = 1; // the first division
    s.cell.push_back(c);
    neighbours();
}

// ---- Which cells touch? First find all cells that are near, with a grid. Then use the rule of Gabriel: two
// cells touch if no other cell is in the ball between them.
void Tissue::neighbours() {
    const int n = int(s.cell.size());
    float large = 1;
    for (auto &c : s.cell) large = std::max(large, c.size);
    const float side = 3.1f * large;
    vec3 lo(1e9f), hi(-1e9f);
    for (auto &c : s.cell) lo = glm::min(lo, c.pos), hi = glm::max(hi, c.pos);
    const glm::ivec3 dim = glm::clamp(glm::ivec3((hi - lo) / side) + 1, glm::ivec3(1), glm::ivec3(200));
    std::vector<int> head(size_t(dim.x) * dim.y * dim.z + 1, 0), order(n), box(n);
    for (int i = 0; i < n; ++i) {
        const glm::ivec3 q = glm::clamp(glm::ivec3((s.cell[i].pos - lo) / side), glm::ivec3(0), dim - 1);
        box[i] = (q.z * dim.y + q.y) * dim.x + q.x;
        ++head[box[i] + 1];
    }
    for (size_t i = 1; i < head.size(); ++i) head[i] += head[i - 1];
    std::vector<int> at(head.begin(), head.end() - 1);
    for (int i = 0; i < n; ++i) order[at[box[i]]++] = i;
    std::vector<std::vector<int>> found(n);
    touch.assign(n, {});
    parallelFor(
        n,
        [&](int a, int e) {
            std::vector<std::pair<float, int>> near_;
            for (int i = a; i < e; ++i) {
                near_.clear();
                const glm::ivec3 q(box[i] % dim.x, box[i] / dim.x % dim.y, box[i] / dim.x / dim.y);
                for (int z = std::max(0, q.z - 1); z <= std::min(dim.z - 1, q.z + 1); ++z)
                    for (int y = std::max(0, q.y - 1); y <= std::min(dim.y - 1, q.y + 1); ++y)
                        for (int x = std::max(0, q.x - 1); x <= std::min(dim.x - 1, q.x + 1); ++x) {
                            const int b = (z * dim.y + y) * dim.x + x;
                            for (int k = head[b]; k < head[b + 1]; ++k) {
                                const int j = order[k];
                                if (j == i) continue;
                                const vec3 d = s.cell[j].pos - s.cell[i].pos;
                                const float m = (s.cell[i].size + s.cell[j].size) * .5f,
                                            r = glm::length(d) / m;
                                if (r < 3.4f) near_.push_back({r, j});
                            }
                        }
                std::sort(near_.begin(), near_.end());
                if (near_.size() > 34) near_.resize(34);
                for (auto &[r, j] : near_) found[i].push_back(j);
                for (auto &[r, j] : near_) {
                    const vec3 mid = (s.cell[i].pos + s.cell[j].pos) * .5f;
                    const vec3 d = s.cell[j].pos - s.cell[i].pos;
                    const float quarter = glm::dot(d, d) * .25f;
                    bool free_ = true;
                    for (auto &[r2, k] : near_) {
                        if (k == j) continue;
                        const vec3 c = s.cell[k].pos - mid;
                        if (glm::dot(c, c) < quarter) {
                            free_ = false;
                            break;
                        }
                    }
                    if (free_) touch[i].push_back(j);
                }
            }
        },
        64);
    start.assign(n + 1, 0);
    list.clear();
    size_t sum = 0;
    for (int i = 0; i < n; ++i) {
        start[i] = int(list.size());
        list.insert(list.end(), found[i].begin(), found[i].end());
        sum += touch[i].size();
    }
    start[n] = int(list.size());
    meanNear = n ? float(sum) / n : 0;
}

// ---- Motion. The cells move in a thick liquid: their speed follows the force ("overdamped").
void Tissue::step(int count) {
    const float beta = 5; // the pull between two cells has 5 times the range of the push
    for (int it = 0; it < count; ++it) {
        const int n = int(s.cell.size());
        if (s.steps % 4 == 0 || int(touch.size()) != n) neighbours();
        force.assign(n, vec3(0));
        turnP.assign(n, vec3(0));
        turnQ.assign(n, vec3(0));
        vec3 mid(0);
        for (auto &c : s.cell) mid += c.pos / float(n);
        parallelFor(
            n,
            [&](int a, int e) {
                for (int i = a; i < e; ++i) {
                    const Cell &c = s.cell[i];
                    const vec3 ni = glm::cross(c.p, c.q);
                    for (int j : touch[i]) {
                        const Cell &o = s.cell[j];
                        const float m = (c.size + o.size) * .5f;
                        const vec3 d = (o.pos - c.pos) / m; // relative to the size of the cells
                        const float r = std::max(.05f, glm::length(d));
                        const vec3 u = d / r;
                        const float push = std::exp(-r), pull = std::exp(-r / beta);
                        // Two kinds of cells next to each other use the mean of their rules.
                        const Kind &x = kind[c.kind], &y = kind[o.kind];
                        const float glue = c.kind == o.kind ? x.stick : unlike;
                        if (x.plain || y.plain) {
                            // Without arrows, the pull has the full strength in all directions.
                            force[i] += u * (glue * pull / beta - push);
                            continue;
                        }
                        const float l1 = (x.side + y.side) * .5f, l2 = (x.order + y.order) * .5f,
                                    l3 = (x.along + y.along) * .5f;
                        const float pu = glm::dot(c.p, u), ou = glm::dot(o.p, u), qu = glm::dot(c.q, u),
                                    wu = glm::dot(o.q, u);
                        const vec3 nj = glm::cross(o.p, o.q);
                        // If the outer sides point in opposite directions, the second arrow has no meaning.
                        const float S1 = glm::dot(c.p, o.p) - pu * ou, S2 = glm::dot(ni, nj),
                                    S3 = glm::dot(c.q, o.q) - qu * wu;
                        // A narrow outer side: the energy is low when the arrow p leans to the neighbour. A
                        // sheet of these cells bends, and its outer side becomes the inner side of the fold.
                        const float lean = x.bend * pu - y.bend * ou;
                        const float S = (l1 * S1 + l2 * S2 + l3 * S3 + lean) * glue;
                        // V = exp(-r) - S exp(-r / beta). The force is the change of V with the place of cell
                        // i.
                        const vec3 g = x.bend * c.p - y.bend * o.p - l1 * (o.p * pu + c.p * ou) -
                                       l3 * (o.q * qu + c.q * wu);
                        force[i] += u * (S * pull / beta - push) - (g - u * glm::dot(u, g)) * (pull / r);
                        turnP[i] += (l1 * (o.p - u * ou) + l2 * glm::cross(c.q, nj) + x.bend * u) * pull;
                        turnQ[i] += (l3 * (o.q - u * wu) + l2 * glm::cross(nj, c.p)) * pull;
                    }
                }
            },
            64);
        const float h = dt;
        parallelFor(
            n,
            [&](int a, int e) {
                for (int i = a; i < e; ++i) {
                    Cell &c = s.cell[i];
                    Rng g{hash64(s.steps * 0x9E3779B97F4A7C15ull + c.id)};
                    const float w = noise * std::sqrt(h) * 10;
                    vec3 f = force[i];
                    if (pressure > 0 && c.kind == 0) f += c.p * pressure;
                    if (squeeze > 0 && std::abs(c.pos.x) > 12) f.x -= std::copysign(squeeze, c.pos.x);
                    if (skin > 0) {
                        const float l = std::max(.01f, glm::length(c.pos)),
                                    gap = skin - l - (stuck ? 0 : c.size);
                        if (stuck || gap < 0) f += c.pos / l * (gap * .25f);
                    }
                    const float l = glm::length(f);
                    if (l > 1.5f) f *= 1.5f / l;
                    c.pos += f * (h * c.size) +
                             vec3(float(g.normal()), float(g.normal()), float(g.normal())) * (w * .4f);
                    c.p = unit(c.p + turnP[i] * h +
                               vec3(float(g.normal()), float(g.normal()), float(g.normal())) * w);
                    vec3 q = c.q + turnQ[i] * h +
                             vec3(float(g.normal()), float(g.normal()), float(g.normal())) * w;
                    c.q = unit(q - c.p * glm::dot(q, c.p));
                    if (kind[c.kind].growing && c.size < 1) c.size = std::min(1.f, c.size + h * .012f);
                    if (c.kind == 3) c.size -= h * .008f; // a dead cell becomes small. Its neighbours eat it
                }
            },
            256);
        s.time += dt;
        ++s.steps;
        const size_t was = s.cell.size();
        for (size_t i = 0, all = s.cell.size(); i < all && int(s.cell.size()) < most; ++i)
            if (kind[s.cell[i].kind].divide > 0 && s.time >= s.cell[i].next) split(i);
        for (size_t i = s.cell.size(); i-- > 0;)
            if (s.cell[i].size < .3f) {
                s.cell[i] = s.cell.back();
                s.cell.pop_back();
            }
        // New cells and dead cells change the numbers of all cells. The lists of neighbours must follow at
        // once, because the picture uses them after this function.
        if (s.cell.size() != was) neighbours();
        if (s.steps % 32 == 0) // the picture follows the tissue
            for (auto &c : s.cell) c.pos -= mid;
    }
}

// Cell i divides. The two daughters lie side by side in the sheet.
void Tissue::split(size_t i) {
    Cell &c = s.cell[i];
    Rng g{hash64(c.id * 977 + 13)};
    vec3 d;
    if (c.age < 3) // the first three walls of an embryo stand at right angles to each other
        d = c.age == 0 ? vec3(1, 0, 0) : c.age == 1 ? vec3(0, 1, 0) : vec3(0, 0, 1);
    else {
        const float t = float(g.uniform() * 6.283);
        d = kind[c.kind].plain ? vec3(g.direction())
                               : unit(c.q * std::cos(t) + glm::cross(c.p, c.q) * std::sin(t));
    }
    Cell o = c;
    // Without growth, each daughter has half of the volume.
    const Kind &k = kind[c.kind];
    const float small = k.growing ? .8f : std::max(1.f, c.size * .7937f);
    c.size = o.size = small;
    c.pos -= d * (small * .62f);
    o.pos += d * (small * .62f);
    o.id = s.ids++;
    o.mother = c.id;
    ++c.age;
    o.age = c.age;
    // The daughters do not divide at exactly the same time.
    c.next = float(s.time + k.divide * (.92 + .16 * g.uniform()));
    o.next = float(s.time + k.divide * (.92 + .16 * g.uniform()));
    if (c.age <= 3) o.family = c.family | 1 << (3 - c.age); // the families of the first 8 cells
    s.cell.push_back(o);                                    // the reference c is not valid after this line
}

void Tissue::remove(size_t i) {
    s.cell[i] = s.cell.back();
    s.cell.pop_back();
    neighbours();
}

void Tissue::outward() {
    vec3 mid(0);
    for (auto &c : s.cell) mid += c.pos / float(s.cell.size());
    for (auto &c : s.cell) {
        c.p = unit(c.pos - mid);
        c.q = beside(c.p);
    }
}

int Tissue::find(uint32_t id) const {
    for (size_t i = 0; i < s.cell.size(); ++i)
        if (s.cell[i].id == id && id) return int(i);
    return -1;
}

void Tissue::lower(float part) {
    std::vector<float> z;
    for (auto &c : s.cell) z.push_back(c.pos.z);
    if (z.empty()) return;
    std::sort(z.begin(), z.end());
    const float limit = z[size_t(std::clamp(part, 0.f, .999f) * z.size())];
    for (auto &c : s.cell) c.kind = c.pos.z < limit;
}

double Tissue::hollowness() const {
    vec3 mid(0);
    const float n = float(s.cell.size());
    for (auto &c : s.cell) mid += c.pos / n;
    double mean = 0, square = 0;
    for (auto &c : s.cell) {
        const double r = glm::length(c.pos - mid);
        mean += r / n;
        square += r * r / n;
    }
    // In a full ball, the distances from the middle vary by 26 %. On a sphere, they are all equal.
    return mean > 0 ? std::clamp(1 - std::sqrt(std::max(0., square - mean * mean)) / mean / .258, 0., 1.) : 0;
}
} // namespace qc
