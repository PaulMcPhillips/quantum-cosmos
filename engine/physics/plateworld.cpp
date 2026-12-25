// The forces that move plates, and the events at their borders. See PlateWorld in tectonics.h.
//
// Each plate is a rigid shell. It has its own grid of crust cells and one rotation. In each step:
//   1. All plates turn by their rotation speed.
//   2. For each cell of the planet, the program looks which plates have crust there.
//      Two or more: one plate sinks below the other one. None: new sea floor comes from the mantle.
//   3. Volcanoes, collisions and erosion change the thickness of the continents.
//   4. The balance of all forces gives the new rotation speeds.
#include "../core/constants.h"
#include "tectonics.h"
#include <algorithm>
#include <bit>
#include <cmath>

namespace qc {
using glm::mat3;

static constexpr double fullSlab = 660; // km. At this depth the hard lower mantle carries the slab

// Matrices are faster than quaternions for many points.
static mat3 matrixOf(const dquat &q) { return mat3(glm::mat3_cast(q)); }

// Fills the globe with crust. Each cell of the grid gets one piece that belongs to one plate.
PlateWorld::PlateWorld(std::shared_ptr<const CubeGrid> grid_, Settings s, const std::vector<Cell> &start,
                       std::vector<dvec3> spins, uint64_t seed, const std::vector<std::pair<int, int>> &slabs)
    : set(s), grid(std::move(grid_)), turn(most, dquat(1, 0, 0, 0)), spin(most, dvec3(0)),
      top(grid->cells, -1), origins(1, dquat(1, 0, 0, 0)), slot(most), area(most, 0.),
      slab(size_t(most) * most, 0.), contact(size_t(most) * most, 0.), quiet(most, 0.), serial(most) {
    rng.s = hash64(seed);
    for (int &s_ : serial) s_ = ++lastSerial;
    crust.reserve(size_t(grid->cells) * 5 / 4);
    for (int c = 0; c < grid->cells; ++c) {
        int p = std::clamp(start[c].plate, 0, most - 1);
        addCrust(c, p, start[c].land, -start[c].age, 0);
        area[p] += grid->area[c];
    }
    for (auto &c : crust) c.first = c.land;
    for (size_t p = 0; p < spins.size() && p < size_t(most); ++p) spin[p] = spins[p];
    for (auto &[under, over] : slabs) slab[under * most + over] = fullSlab;
    locate();
    findEdges();
    if (slabs.empty()) { // an unknown planet: some borders start as trenches
        std::map<std::pair<int, int>, double> pairs;
        for (auto &e : edges) pairs[{e.a, e.b}] += e.length;
        for (auto &[k_, length] : pairs)
            if (rng.uniform() < .45) {
                bool first = rng.uniform() < .5;
                slab[first ? k_.first * most + k_.second : k_.second * most + k_.first] = fullSlab * .6;
            }
        // The types of the borders depend on the motion. Start with a small motion to the trenches.
        for (auto &e : edges) {
            double pull = slab[e.a * most + e.b] - slab[e.b * most + e.a];
            dvec3 axis = glm::cross(dvec3(e.mid), dvec3(e.across)) * double(e.length) * pull * 1e-9;
            spin[e.a] += axis / std::max(area[e.a], .02);
            spin[e.b] -= axis / std::max(area[e.b], .02);
        }
        findEdges();
    }
    // The type of a border and the motion depend on each other. Some repetitions find both.
    for (int i = 0; i < 6; ++i) {
        solveSpins();
        findEdges();
    }
}

// Adds one piece of crust in a cell of a plate. The result is its number in the list `crust`.
int PlateWorld::addCrust(int cell, int plate, float land, float born, uint8_t origin) {
    if (slot[plate].empty()) slot[plate].assign(grid->cells, -1);
    slot[plate][cell] = int(crust.size());
    crust.push_back({plate, cell, land, born, land, 0, origin});
    return int(crust.size()) - 1;
}

// Removes the marked crust and closes the holes in the list.
void PlateWorld::removeCrust(std::vector<char> &dead) {
    std::vector<int> now(crust.size(), -1);
    size_t n = 0;
    for (size_t i = 0; i < crust.size(); ++i) {
        auto &c = crust[i];
        if (dead[i]) {
            if (slot[c.plate][c.cell] == int(i)) slot[c.plate][c.cell] = -1;
            continue;
        }
        now[i] = int(n);
        slot[c.plate][c.cell] = int(n);
        if (n != i) crust[n] = c;
        if (place.size() > i) place[n] = place[i];
        ++n;
    }
    crust.resize(n);
    if (place.size() > n) place.resize(n);
    for (auto &t : top)
        if (t >= 0) t = now[t];
}

// Does crust a sink below crust b?
bool PlateWorld::heavier(const Crust &a, const Crust &b) const {
    bool la = isLand(a), lb = isLand(b);
    if (la != lb) return lb; // sea floor is heavy, a continent always floats
    // A border keeps its direction: the plate that already sinks continues to sink.
    double down = slab[a.plate * most + b.plate], up = slab[b.plate * most + a.plate];
    if (down != up) return down > up;
    if (la && area[a.plate] != area[b.plate]) return area[a.plate] < area[b.plate];
    if (!la && a.born != b.born) return a.born < b.born; // old sea floor is colder and thus heavier
    return a.plate < b.plate;
}

// Finds which crust is visible. Each plate has its own grid that turns with the plate. For each cell of the
// planet, this function looks into all plates at this place and selects the crust on top.
void PlateWorld::locate() {
    const CubeGrid &g = *grid;
    std::vector<mat3> out(most), in(most);
    for (int p = 0; p < most; ++p) {
        out[p] = matrixOf(turn[p]);
        in[p] = glm::transpose(out[p]);
    }
    // 1. Where is each piece of crust now? Mark its plate in a block of 8 x 8 cells.
    place.resize(crust.size());
    parallelFor(
        int(crust.size()),
        [&](int b, int e) {
            for (int i = b; i < e; ++i) place[i] = g.at(out[crust[i].plate] * g.centre[crust[i].cell]);
        },
        4096);
    int nb = (g.n + 7) / 8;
    auto block = [&](int c) {
        int f = c / (g.n * g.n), r = c % (g.n * g.n);
        return (f * nb + r / g.n / 8) * nb + r % g.n / 8;
    };
    std::vector<uint64_t> near(size_t(6) * nb * nb, 0);
    for (size_t i = 0; i < crust.size(); ++i) {
        uint64_t bit = 1ull << crust[i].plate;
        near[block(place[i])] |= bit;
        for (int k_ : g.next[place[i]]) near[block(k_)] |= bit;
    }
    // 2. For each cell of the planet, ask only the plates that can be there. The lightest crust is on top.
    parallelFor(
        g.cells,
        [&](int b, int e) {
            for (int c = b; c < e; ++c) {
                int best = -1;
                for (uint64_t m = near[block(c)]; m; m &= m - 1) {
                    int p = std::countr_zero(m), i = slot[p][g.at(in[p] * g.centre[c])];
                    if (i >= 0 && (best < 0 || heavier(crust[best], crust[i]))) best = i;
                }
                top[c] = best;
            }
        },
        4096);
    std::fill(area.begin(), area.end(), 0.);
    for (int c = 0; c < g.cells; ++c)
        if (top[c] >= 0) area[crust[top[c]].plate] += g.area[c];
}

// Finds the borders. A border is between two neighbour cells with different plates. The difference of the two
// speeds gives the type: the plates move apart, together or past each other.
void PlateWorld::findEdges() {
    const CubeGrid &g = *grid;
    edges.clear();
    std::vector<int> first(g.cells, -1), other; // for each cell: a chain of the borders on its sides
    for (int c = 0; c < g.cells; ++c)
        for (int d : g.next[c]) {
            if (d < c || top[c] < 0 || top[d] < 0) continue;
            int a = crust[top[c]].plate, b = crust[top[d]].plate;
            if (a == b) continue;
            Edge e{a, b, c, d};
            if (a > b) {
                std::swap(e.a, e.b);
                std::swap(e.cellA, e.cellB);
            }
            e.mid = glm::normalize(g.centre[c] + g.centre[d]);
            e.length = float(std::sqrt(g.area[c]) * set.radius);
            other.push_back(first[e.cellA]);
            first[e.cellA] = int(edges.size());
            edges.push_back(e);
        }
    // The border runs along square cells, thus it looks like stairs. The mean direction of all border
    // parts in the neighbourhood is much better.
    std::vector<vec3> smooth(edges.size());
    parallelFor(
        int(edges.size()),
        [&](int begin, int end) {
            std::vector<int> area_;
            for (int i = begin; i < end; ++i) {
                auto &e = edges[i];
                area_.assign(1, e.cellA);
                for (size_t k_ = 0, stop = 1, ring = 0; ring < 3; ++ring, stop = area_.size())
                    for (; k_ < stop; ++k_)
                        for (int d : g.next[area_[k_]])
                            if (std::find(area_.begin(), area_.end(), d) == area_.end()) area_.push_back(d);
                vec3 sum(0);
                for (int c : area_)
                    for (int j = first[c]; j >= 0; j = other[j])
                        if (edges[j].a == e.a && edges[j].b == e.b)
                            sum += g.centre[edges[j].cellB] - g.centre[edges[j].cellA];
                sum -= e.mid * glm::dot(sum, e.mid);
                smooth[i] = glm::dot(sum, sum) > 1e-12f ? glm::normalize(sum) : vec3(0);
            }
        },
        256);
    for (size_t i = 0; i < edges.size(); ++i) {
        auto &e = edges[i];
        vec3 raw = g.centre[e.cellB] - g.centre[e.cellA];
        raw = glm::normalize(raw - e.mid * glm::dot(raw, e.mid));
        e.across = smooth[i] == vec3(0) ? raw : smooth[i];
        e.length *= std::abs(glm::dot(raw, e.across)); // the true length without the stairs
        dvec3 v = glm::cross(spin[e.b] - spin[e.a], dvec3(e.mid)) * set.radius;
        e.opening = float(glm::dot(v, dvec3(e.across)));
        double along = glm::length(v - dvec3(e.across) * double(e.opening)),
               limit = std::max(1.5, .3 * along);
        auto &ca = crust[top[e.cellA]], &cb = crust[top[e.cellB]];
        e.under = -1;
        if (e.opening > limit) {
            e.type = BorderRidge;
        } else if (e.opening < -limit) {
            e.type = isLand(ca) && isLand(cb) ? BorderCollision : BorderTrench;
            e.under = heavier(ca, cb) ? e.a : e.b;
        } else {
            e.type = BorderTransform;
        }
    }
}

// The plates have no momentum that matters: the forces on each plate are always in balance.
// Forces that push are on the right side of the equation. Forces that resist grow with the speed and are in
// the matrix. The unknowns are the three parts of the rotation vector of each plate.
void PlateWorld::solveSpins() {
    const CubeGrid &g = *grid;
    const Forces &f = set.f;
    const double R = set.radius;
    std::vector<int> row(most, -1), who;
    for (int p = 0; p < most; ++p)
        if (area[p] > 0) {
            row[p] = int(who.size()) * 3;
            who.push_back(p);
        }
    int n = int(who.size()) * 3;
    std::vector<double> A(size_t(n) * n, 0.), x(n, 0.);
    auto addMatrix = [&](int p, int q, const dmat3 &m) {
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) A[size_t(row[p] + i) * n + row[q] + j] += m[j][i];
    };
    // A force on plate p at the position r turns the plate: torque = r x F.
    auto push = [&](int p, dvec3 r, dvec3 F) {
        dvec3 t = glm::cross(r, F);
        for (int i = 0; i < 3; ++i) x[row[p] + i] += t[i];
    };
    // Friction between plate a and plate b (or the mantle, b = -1). It acts on the part of the speed in the
    // direction d, or on all directions when d is zero.
    auto resist = [&](int a, int b, dvec3 r, dvec3 d, double c) {
        dmat3 m = d == dvec3(0) ? dmat3(1) - glm::outerProduct(r, r)
                                : glm::outerProduct(glm::cross(r, d), glm::cross(r, d));
        m *= c * R;
        addMatrix(a, a, m);
        if (b < 0) return;
        addMatrix(b, b, m);
        addMatrix(a, b, -m);
        addMatrix(b, a, -m);
    };
    // 1. Forces on the area of the plates: the drag of the mantle and the ridge push.
    std::vector<dmat3> dragOf(most, dmat3(0));
    std::vector<dvec3> slide(most, dvec3(0));
    for (int c = 0; c < g.cells; ++c) {
        if (top[c] < 0) continue;
        auto &q = crust[top[c]];
        dvec3 r = g.centre[c];
        double w = (isLand(q) ? f.landDrag : f.drag) * set.drag * g.area[c] * R * R;
        dragOf[q.plate] += (dmat3(1) - glm::outerProduct(r, r)) * w;
        if (isLand(q)) continue;
        double age = std::min(time - q.born, 80.);
        for (int d : g.next[c]) {
            if (d < c || top[d] < 0) continue;
            auto &o = crust[top[d]];
            if (o.plate != q.plate || isLand(o)) continue;
            double more = std::min(time - o.born, 80.) - age; // sea floor slides from young to old
            if (more != 0)
                slide[q.plate] += glm::cross(r, glm::normalize(dvec3(g.centre[d]) - r)) *
                                  (f.ridge * set.pull * more / 80 * std::sqrt(g.area[c]) * R);
        }
    }
    for (int p : who) {
        addMatrix(p, p, dragOf[p] * R);
        for (int i = 0; i < 3; ++i) x[row[p] + i] += slide[p][i];
    }
    // 2. Forces at the borders.
    for (auto &e : edges) {
        dvec3 r = e.mid, d = e.across;
        double l = e.length;
        auto &ca = crust[top[e.cellA]], &cb = crust[top[e.cellB]];
        double v = glm::length(glm::cross(spin[e.b] - spin[e.a], r)) * R;
        if (e.type == BorderRidge) {
            // Where a continent breaks, hot mantle lifts the land. It slides away from the rift.
            if (isLand(ca) || isLand(cb)) {
                push(e.a, r, -d * (.8 * f.ridge * l));
                push(e.b, r, d * (.8 * f.ridge * l));
            }
            continue;
        }
        resist(e.a, e.b, r, dvec3(0), f.friction * l / (v + 10));
        if (e.type == BorderCollision) {
            resist(e.a, e.b, r, d, f.collision * l);
            double high = std::max(0., double(std::max(ca.land, cb.land)) - 40);
            push(e.a, r, -d * (f.mountain * high * l));
            push(e.b, r, d * (f.mountain * high * l));
        }
        if (e.type != BorderTrench || e.under < 0) continue;
        int under = e.under, over = under == e.a ? e.b : e.a;
        dvec3 down = under == e.a ? d : -d; // horizontal direction in which the plate sinks
        auto &cu = under == e.a ? ca : cb;
        double part = slab[under * most + over] / fullSlab;
        if (isLand(cu) || part <= 0) continue;
        // The weight grows with the thickness of the cold plate, thus with the square root of its age.
        // Sea floor below 10 million years is too warm and light to sink by itself.
        double age = std::sqrt(std::max(0., time - cu.born));
        double weight = std::clamp((age - std::sqrt(10.)) / (std::sqrt(80.) - std::sqrt(10.)), 0., 1.3);
        push(under, r, down * (f.slab * set.pull * part * weight * l));
        push(over, r, -down * (f.suction * set.pull * part * l));
        resist(under, -1, r, down, f.slabDrag * set.drag * part * l);
    }
    // 3. Solve the equations. The matrix is symmetric and positive: Cholesky's method is correct for it.
    for (int j = 0; j < n; ++j) {
        double d = A[size_t(j) * n + j] + 1e-9;
        for (int k_ = 0; k_ < j; ++k_) d -= A[size_t(j) * n + k_] * A[size_t(j) * n + k_];
        d = std::sqrt(std::max(d, 1e-12));
        A[size_t(j) * n + j] = d;
        for (int i = j + 1; i < n; ++i) {
            double s = A[size_t(i) * n + j];
            for (int k_ = 0; k_ < j; ++k_) s -= A[size_t(i) * n + k_] * A[size_t(j) * n + k_];
            A[size_t(i) * n + j] = s / d;
        }
    }
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < i; ++j) x[i] -= A[size_t(i) * n + j] * x[j];
        x[i] /= A[size_t(i) * n + i];
    }
    for (int i = n - 1; i >= 0; --i) {
        for (int j = i + 1; j < n; ++j) x[i] -= A[size_t(j) * n + i] * x[j];
        x[i] /= A[size_t(i) * n + i];
    }
    for (int p : who) {
        dvec3 w(x[row[p]], x[row[p] + 1], x[row[p] + 2]);
        double fast = glm::length(w) * R / 200; // no known plate was faster than about 200 mm in a year
        spin[p] = fast > 1 ? w / fast : w;
    }
}

// Two plates that move together cover the same cells. This function removes the lower one: sea floor sinks
// into the mantle, and continental rock is pushed onto the other plate, where it makes mountains.
void PlateWorld::sink(double dt) {
    const CubeGrid &g = *grid;
    // 1. The slabs become longer. When the motion stops, the slab breaks off and sinks into the deep mantle.
    std::vector<double> length(slab.size(), 0.), closing(slab.size(), 0.), folded(slab.size(), 0.);
    for (auto &e : edges) {
        if (e.under < 0) continue;
        int k_ = e.under * most + (e.under == e.a ? e.b : e.a);
        (e.type == BorderTrench ? length : folded)[k_] += e.length;
        if (e.type == BorderTrench) closing[k_] -= e.length * e.opening;
    }
    for (size_t k_ = 0; k_ < slab.size(); ++k_) {
        if (length[k_] > 150 && folded[k_] < 2 * length[k_])
            slab[k_] = std::min(slab[k_] + closing[k_] / length[k_] * dt, fullSlab);
        else if (slab[k_] > 0)
            slab[k_] = std::max(0., slab[k_] - 60 * dt);
    }
    // 2. Remove crust that is completely below another plate. An overlap of one cell is normal, because the
    //    cells of two plates never fit exactly.
    std::vector<char> dead(crust.size(), 0);
    double lost = 0;
    bool any = false;
    for (size_t i = 0; i < crust.size(); ++i) {
        int c = place[i], t = top[c], p = crust[i].plate;
        if (t < 0 || crust[t].plate == p) continue;
        bool covered = true;
        for (int d : g.next[c]) covered &= top[d] < 0 || crust[top[d]].plate != p;
        if (!covered) continue;
        dead[i] = 1;
        any = true;
        double cell = g.area[crust[i].cell];
        if (crust[i].land > 0) {
            // Continental crust is too light to sink into the mantle. It stays and makes the crust above
            // thicker. This is how the Himalayas grow.
            int to[5] = {t, top[g.next[c][0]], top[g.next[c][1]], top[g.next[c][2]], top[g.next[c][3]]},
                n = 0;
            for (int k_ : to) n += k_ >= 0 && isLand(crust[k_]);
            bool all = n == 0;
            if (all)
                for (int k_ : to) n += k_ >= 0;
            for (int k_ : to)
                if (k_ >= 0 && (all || isLand(crust[k_])))
                    crust[k_].land += float(crust[i].land * cell / (n * g.area[crust[k_].cell]));
        }
        if (!isLand(crust[i])) lost += cell;
    }
    if (any) removeCrust(dead);
    consumed = lost * set.radius * set.radius / (dt * 1e6);
}

// Two plates that move apart leave empty cells. Hot rock comes up and fills them with new sea floor.
double PlateWorld::fillGaps() {
    const CubeGrid &g = *grid;
    std::vector<int> holes, later;
    for (int c = 0; c < g.cells; ++c)
        if (top[c] < 0) holes.push_back(c);
    std::vector<mat3> in(most);
    for (int p = 0; p < most; ++p) in[p] = matrixOf(glm::inverse(turn[p]));
    double fresh = 0;
    std::vector<std::pair<int, int>> filled;
    for (int pass = 0; pass < 40 && !holes.empty(); ++pass) {
        later.clear();
        filled.clear();
        for (int c : holes) {
            // The gap belongs to the side with the oldest crust. Thus both sides of a ridge grow equally.
            int side = -1, spot = -1, lands = 0;
            bool young = false;
            for (int d : g.next[c]) {
                int t = top[d];
                if (t < 0) continue;
                int k_ = g.at(in[crust[t].plate] * g.centre[c]);
                if (slot[crust[t].plate][k_] >= 0) continue;
                if (side < 0 || crust[t].born < crust[side].born) side = t, spot = k_;
            }
            for (int d : g.next[c])
                if (int t = top[d]; t >= 0) {
                    lands += isLand(crust[t]);
                    young |= !isLand(crust[t]) && time - crust[t].born < 5;
                }
            if (side < 0) { // no free place: show the neighbour, or wait for the next pass
                int t = -1;
                for (int d : g.next[c])
                    if (top[d] >= 0) t = top[d];
                if (t >= 0)
                    filled.push_back({c, t});
                else
                    later.push_back(c);
                continue;
            }
            // A continent does not break at once. It becomes longer and thinner, and its edge sinks below
            // the sea. New sea floor comes when the crust is too thin. The volume of the rock stays the same.
            float land = 0;
            int plate = crust[side].plate;
            if (lands >= 2 && !young)
                for (int d : g.next[c])
                    if (int t = top[d]; t >= 0 && isLand(crust[t])) {
                        float give = crust[t].land * .25f;
                        crust[t].land -= give;
                        land += give * g.area[crust[t].cell] / g.area[spot];
                    }
            if (land == 0) fresh += g.area[spot];
            filled.push_back({c, addCrust(spot, plate, land, float(time), 255)});
        }
        for (auto &[c, t] : filled) top[c] = t;
        holes.swap(later);
    }
    return fresh;
}

// The hot lower part of very thick crust flows like honey. Thus no crust stays much thicker than 65 km, and
// high plains form, for example Tibet. The flow is fast, thus it needs more than one pass.
void PlateWorld::spread() {
    const CubeGrid &g = *grid;
    std::vector<int> thick, more;
    for (int c = 0; c < g.cells; ++c)
        if (top[c] >= 0 && crust[top[c]].land > 62) thick.push_back(c);
    for (int pass = 0; pass < 30 && !thick.empty(); ++pass) {
        more.clear();
        for (int k_ : thick) {
            auto &c = crust[top[k_]];
            for (int d : g.next[k_]) {
                if (top[d] < 0 || top[d] == top[k_]) continue;
                auto &o = crust[top[d]];
                float move = std::min((c.land - std::max(o.land, 20.f)) * .2f, (c.land - 58) * .4f);
                if (move <= 0) continue;
                c.land -= move;
                o.land += move * g.area[c.cell] / g.area[o.cell];
                if (o.land > 62) more.push_back(d);
            }
            if (c.land > 62) more.push_back(k_);
        }
        std::sort(more.begin(), more.end());
        more.erase(std::unique(more.begin(), more.end()), more.end());
        thick.swap(more);
    }
}

// Volcanoes beside the trenches add rock. Rain and rivers (erosion) remove rock from high mountains.
void PlateWorld::mountains(double dt) {
    const CubeGrid &g = *grid;
    const double R2 = set.radius * set.radius;
    for (auto &c : crust) c.volcano *= float(std::exp(-dt / 4));
    // 1. The sinking plate carries water down. Water makes the hot rock melt, and volcanoes grow about
    //    100 to 300 km behind the trench. They make 40 km3 of new crust for each km of trench in 1 Ma.
    double grown = 0;
    for (auto &e : edges) {
        if (e.type != BorderTrench || e.opening > -5) continue;
        int over = e.under == e.a ? e.b : e.a;
        vec3 inland = over == e.a ? -e.across : e.across;
        float far = float(rng.range(120, 280) / set.radius);
        int t = top[g.at(glm::normalize(e.mid + inland * far))];
        if (t < 0 || crust[t].plate != over) continue;
        double volume = 40 * e.length * std::min(1.5, -e.opening / 50.) * dt;
        crust[t].land += float(volume / (g.area[crust[t].cell] * R2));
        crust[t].volcano = std::min(1.f, crust[t].volcano + float(.25 * dt));
        grown += volume;
    }
    // 2. Rivers and glaciers carry rock from high to low land. This is diffusion.
    for (auto &c : crust) {
        if (c.land < 34.5f) continue; // below the sea there is almost no erosion
        for (int d : g.next[c.cell]) {
            int j = slot[c.plate][d];
            if (j < 0 || crust[j].land <= 0 || crust[j].land >= c.land) continue;
            float move =
                (c.land - crust[j].land) * float(std::min(300 * dt / (g.area[c.cell] * R2), .2)); // km2/Ma
            c.land -= move;
            crust[j].land += move * g.area[c.cell] / g.area[d];
        }
    }
    // 3. Trenches also carry mud from the land into the mantle. On the Earth this loss is about equal to the
    //    new crust from volcanoes, thus the total volume of the continents stays constant.
    double high = 0;
    for (auto &c : crust)
        if (c.land > 34.5f) high += (c.land - 34) * g.area[c.cell] * R2;
    double part = high > 0 ? std::min(grown / high, .5) : 0;
    double taken = 0;
    for (auto &c : crust)
        if (c.land > 34.5f) {
            float loss = float((c.land - 34) * part);
            c.land -= loss;
            taken += loss * g.area[c.cell] * R2;
        }
    fromMantle += grown - taken;
}

dvec3 PlateWorld::startOf(const Crust &c) const {
    return origins[c.origin == 255 ? 0 : c.origin] * dvec3(grid->centre[c.cell]);
}

// Finds a name for the text of an event, for example "Africa". The name comes from the land that is nearest.
std::string PlateWorld::nameNear(int plate, dvec3 place) const {
    if (!set.earth) return "";
    // Collect the names of all land within 2500 km. The most frequent name is the best description.
    std::map<std::string, double> names;
    double best = -2;
    std::string nearest = "the islands";
    for (auto &c : crust) {
        if (c.plate != plate || !isLand(c) || c.origin == 255) continue;
        double d = glm::dot(turn[plate] * dvec3(grid->centre[c.cell]), glm::normalize(place));
        if (d > best) best = d, nearest = regionName(startOf(c));
        if (d > std::cos(2500 / set.radius)) names[regionName(startOf(c))] += grid->area[c.cell];
    }
    double most_ = 0;
    for (auto &[name, a] : names)
        if (a > most_) most_ = a, nearest = name;
    return nearest;
}

// Finds a number that no plate uses. The result is -1 when all numbers are in use.
int PlateWorld::freePlate() const {
    std::vector<char> used(most, 0);
    for (auto &c : crust) used[c.plate] = 1;
    for (int p = 0; p < most; ++p)
        if (!used[p]) return p;
    return -1;
}

// Makes a new plate from the marked cells of a plate. The new plate starts with the same motion.
int PlateWorld::split(int plate, const std::vector<char> &side) {
    int to = freePlate();
    if (to < 0) return -1;
    turn[to] = turn[plate];
    spin[to] = spin[plate];
    slot[to].assign(grid->cells, -1);
    for (size_t i = 0; i < crust.size(); ++i)
        if (side[i] && crust[i].plate == plate) {
            slot[plate][crust[i].cell] = -1;
            slot[to][crust[i].cell] = int(i);
            crust[i].plate = to;
        }
    for (int p = 0; p < most; ++p) { // the new plate keeps the slabs of the old one
        slab[to * most + p] = slab[plate * most + p];
        slab[p * most + to] = slab[p * most + plate];
        contact[to * most + p] = contact[p * most + to] = 0;
    }
    slab[to * most + to] = slab[to * most + plate] = slab[plate * most + to] = 0;
    quiet[to] = quiet[plate] = 0;
    serial[to] = ++lastSerial;
    return to;
}

// Joins two plates. The cells of the two plates do not fit exactly. For each empty cell of the plate `to`,
// the function looks which crust of the plate `from` is there.
void PlateWorld::weld(int from, int to) {
    const CubeGrid &g = *grid;
    dquat back = glm::normalize(glm::inverse(turn[from]) * turn[to]); // axes of `to` -> axes of `from`
    mat3 m = matrixOf(back);
    // Crust remembers its place at the start. Find free numbers for the changed rotations.
    std::vector<char> used(256, 0);
    for (auto &c : crust) used[c.origin] = 1;
    std::vector<int> number(256, -1);
    number[255] = 255;
    auto newOrigin = [&](int o) {
        if (number[o] >= 0) return number[o];
        size_t k_ = 0;
        while (k_ < 254 && k_ < origins.size() && used[k_]) ++k_;
        if (k_ == origins.size()) origins.push_back({});
        used[k_] = 1;
        origins[k_] = glm::normalize(origins[o] * back);
        return number[o] = int(k_);
    };
    double before = 0, after = 0;
    std::vector<char> dead(crust.size(), 0);
    size_t old = crust.size();
    for (size_t i = 0; i < old; ++i)
        if (crust[i].plate == from) {
            dead[i] = 1;
            before += crust[i].land * g.area[crust[i].cell];
        }
    for (int c = 0; c < g.cells; ++c) {
        if (slot[to][c] >= 0) continue;
        int i = slot[from][g.at(m * g.centre[c])];
        if (i < 0) continue;
        Crust q = crust[i]; // a copy, because the list can move in the memory
        int j = addCrust(c, to, q.land, q.born, uint8_t(newOrigin(q.origin)));
        crust[j].first = q.first;
        crust[j].volcano = q.volcano;
        after += q.land * g.area[c];
    }
    if (after > 0) { // the copy is not exact. Correct the thickness, thus no rock disappears
        float scale = float(before / after);
        for (size_t i = old; i < crust.size(); ++i) crust[i].land *= scale;
    }
    dead.resize(crust.size(), 0);
    place.resize(crust.size(), 0);
    std::fill(top.begin(), top.end(), -1);
    removeCrust(dead);
    for (int p = 0; p < most; ++p) {
        slab[to * most + p] = std::max(slab[to * most + p], slab[from * most + p]);
        slab[p * most + to] = std::max(slab[p * most + to], slab[p * most + from]);
        slab[from * most + p] = slab[p * most + from] = contact[from * most + p] = contact[p * most + from] =
            0;
    }
    slab[to * most + to] = 0;
    spin[from] = dvec3(0);
    area[from] = 0;
    locate();
    findEdges();
}

// Breaks a large continent into two parts.
bool PlateWorld::rift(int plate) {
    const CubeGrid &g = *grid;
    std::vector<int> land;
    for (size_t i = 0; i < crust.size(); ++i)
        if (crust[i].plate == plate && isLand(crust[i])) land.push_back(int(i));
    if (land.size() < 50) return false;
    // The line is a great circle with random waves. Try some lines. A good line is short and breaks the
    // continent in the middle. It prefers thick, young mountains, because their crust is hot and weak.
    double best = 1e30;
    std::vector<char> side(crust.size(), 0), test(crust.size(), 0);
    dvec3 hinge(0), away(0);
    for (int k_ = 0; k_ < 30; ++k_) {
        dvec3 o = g.centre[crust[land[size_t(rng.uniform() * land.size())]].cell];
        dvec3 n = glm::normalize(glm::cross(o, rng.direction()));
        dvec3 wave[3]{rng.direction() * rng.range(5, 9), rng.direction() * rng.range(12, 20),
                      rng.direction() * rng.range(25, 45)};
        dvec3 shift;
        for (int i = 0; i < 3; ++i) shift[i] = rng.range(0, 6.28);
        auto value = [&](vec3 q) {
            dvec3 p(q);
            return glm::dot(p, n) + .09 * std::sin(glm::dot(p, wave[0]) + shift.x) +
                   .05 * std::sin(glm::dot(p, wave[1]) + shift.y) +
                   .025 * std::sin(glm::dot(p, wave[2]) + shift.z);
        };
        double start = value(vec3(o)), one = 0, all = 0, cut = 0;
        for (size_t i = 0; i < crust.size(); ++i)
            if (crust[i].plate == plate) test[i] = value(g.centre[crust[i].cell]) > start;
        for (int i : land) {
            double a = g.area[crust[i].cell];
            all += a;
            one += test[i] * a;
            for (int d : g.next[crust[i].cell])
                if (int j = slot[plate][d]; j >= 0 && test[j] != test[i]) cut += crust[i].land > 45 ? .4 : 1;
        }
        double part = std::min(one, all - one) / all;
        if (part < .2 || cut == 0) continue;
        double score = cut / part;
        if (score < best) best = score, side = test, hinge = o, away = n;
    }
    if (best > 1e29) return false;
    int other = split(plate, side);
    if (other < 0) return false;
    dvec3 r = turn[plate] * hinge, d = turn[plate] * away; // to the axes of the planet
    spin[other] += glm::cross(r, d) * (6 / set.radius);    // the parts start to move away from each other
    spin[plate] -= glm::cross(r, d) * (6 / set.radius);
    std::string first = nameNear(plate, r - d * .1), second = nameNear(other, r + d * .1);
    events.push_back({time, vec3(r),
                      !set.earth        ? "A plate breaks"
                      : first == second ? first + " breaks into two parts"
                                        : first + " and " + second + " move apart. A new ocean opens"});
    return true;
}

// Very old sea floor next to a continent is heavy. It breaks from the continent and starts to sink.
bool PlateWorld::newTrench(int plate) {
    const CubeGrid &g = *grid;
    int seed = -1;
    for (size_t i = 0; i < crust.size(); ++i) {
        auto &c = crust[i];
        if (c.plate != plate || isLand(c) || (seed >= 0 && c.born >= crust[seed].born)) continue;
        for (int d : g.next[c.cell])
            if (int j = slot[plate][d]; j >= 0 && isLand(crust[j])) seed = int(i);
    }
    if (seed < 0) return false;
    // All sea floor of this plate that is connected to the first point becomes a new plate.
    std::vector<char> side(crust.size(), 0);
    std::vector<int> list{seed};
    side[seed] = 1;
    double size = 0;
    dvec3 coast(0);
    for (size_t k_ = 0; k_ < list.size(); ++k_) {
        auto &c = crust[list[k_]];
        size += g.area[c.cell];
        for (int d : g.next[c.cell]) {
            int j = slot[plate][d];
            if (j < 0) continue;
            if (list[k_] == seed && isLand(crust[j])) coast = g.centre[d];
            if (!side[j] && !isLand(crust[j])) {
                side[j] = 1;
                list.push_back(j);
            }
        }
    }
    if (size < .05 || size > .95 * area[plate]) return false;
    dvec3 r = turn[plate] * dvec3(g.centre[crust[seed].cell]), d = turn[plate] * coast;
    int sea = split(plate, side);
    if (sea < 0) return false;
    events.push_back({time, vec3(r),
                      set.earth ? "The sea floor starts to sink at the coast of " + nameNear(plate, d)
                                : "Old crust starts to sink"});
    slab[sea * most + plate] = 150; // km: the first part of the slab
    spin[sea] += glm::cross(r, glm::normalize(d - r)) * (15 / set.radius);
    return true;
}

void PlateWorld::reorganise(double dt) {
    // 1. Very small plates join the neighbour with the longest common border.
    for (int p = 0; p < most; ++p) {
        if (area[p] == 0 || area[p] / (4 * k::pi) > 1.5e-3) continue;
        std::map<int, double> shared;
        for (auto &e : edges)
            if (e.a == p || e.b == p) shared[e.a == p ? e.b : e.a] += e.length;
        if (shared.empty()) continue;
        auto to = std::max_element(shared.begin(), shared.end(),
                                   [](auto &a, auto &b) { return a.second < b.second; });
        weld(p, to->first);
    }
    // 2. Two continents that press against each other become slow. Then they weld together.
    std::map<std::pair<int, int>, std::array<double, 3>> pairs; // length of collisions, of trenches, speed
    for (auto &e : edges) {
        auto &q = pairs[{e.a, e.b}];
        bool lands = isLand(crust[top[e.cellA]]) && isLand(crust[top[e.cellB]]);
        double v = glm::length(glm::cross(spin[e.b] - spin[e.a], dvec3(e.mid))) * set.radius;
        if (lands && e.type != BorderRidge)
            q[0] += e.length, q[2] += e.length * v;
        else
            q[1] += e.length;
    }
    for (int a = 0; a < most; ++a)
        for (int b = a + 1; b < most; ++b) {
            auto it = pairs.find({a, b});
            double &t = contact[a * most + b];
            if (it == pairs.end() || it->second[0] < 700 || it->second[1] > it->second[0] * 1.5 ||
                it->second[2] / it->second[0] > 14) {
                t = std::max(0., t - dt);
                continue;
            }
            if ((t += dt) < 10 || area[a] == 0 || area[b] == 0) continue;
            // The middle of the contact gives the names for the message.
            dvec3 mid(0);
            for (auto &e : edges)
                if (e.a == a && e.b == b) mid += dvec3(e.mid) * double(e.length);
            mid = glm::normalize(mid);
            std::string first = nameNear(a, mid), second = nameNear(b, mid);
            bool large = std::min(area[a], area[b]) > .06, aSmall = area[a] < area[b];
            weld(aSmall ? a : b, aSmall ? b : a);
            quiet[aSmall ? b : a] = 0;
            if (large && first != second)
                events.push_back({time, vec3(mid), first + " and " + second + " are now one plate"});
            else if (large && !set.earth)
                events.push_back({time, vec3(mid), "Two plates join"});
        }
    // 3. Large continents keep the heat of the mantle inside, as a lid does. After some time they break.
    //    A plate without borders that pull on it cannot move, thus a planet with few plates breaks earlier.
    std::vector<double> landArea(most, 0.), oldCoast(most, 0.);
    const CubeGrid &g = *grid;
    for (auto &c : crust)
        if (isLand(c)) {
            landArea[c.plate] += g.area[c.cell] / (4 * k::pi);
        } else if (time - c.born > 130) {
            for (int d : g.next[c.cell])
                if (int j = slot[c.plate][d]; j >= 0 && isLand(crust[j])) {
                    oldCoast[c.plate] += std::sqrt(g.area[c.cell]) * set.radius * (time - c.born - 130) / 50;
                    break;
                }
        }
    int count = plates();
    double few = count < 8 ? 3 : count > 16 ? .3 : 1;
    for (int p = 0; p < most; ++p) {
        quiet[p] += dt;
        if (area[p] == 0 || count > 30 || quiet[p] < 30) continue;
        double big = std::max(0., (landArea[p] - .06) / .1);
        if (rng.uniform() < 1 - std::exp(-.012 * big * big * few * dt)) {
            if (rift(p)) {
                locate();
                findEdges();
                continue;
            }
        }
        // 4. Old sea floor at a quiet coast starts to sink.
        if (oldCoast[p] > 1500 &&
            rng.uniform() < 1 - std::exp(-.012 * std::min(oldCoast[p] / 4000, 2.) * few * dt))
            if (newTrench(p)) {
                locate();
                findEdges();
            }
    }
}

// One time step: calculate the speeds from the forces, move the plates, then repair the crust at the borders.
void PlateWorld::step(double dt) {
    for (int p = 0; p < most; ++p) {
        double w = glm::length(spin[p]);
        if (area[p] > 0 && w > 0) turn[p] = glm::normalize(glm::angleAxis(w * dt, spin[p] / w) * turn[p]);
    }
    double last = time;
    time += dt;
    locate();
    sink(dt);
    created = fillGaps() * set.radius * set.radius / (dt * 1e6);
    spread();
    findEdges();
    // Mountains and forces change slowly. It is sufficient to calculate them every 2 million years.
    if (std::floor(time / 2) > std::floor(last / 2)) {
        mountains(2);
        if (set.changes) {
            reorganise(2);
            fillGaps(); // small gaps can stay when two plates join
            findEdges();
        }
        std::vector<dvec3> old = spin;
        solveSpins();
        // Real plates need some million years to change their motion.
        for (int p = 0; p < most; ++p)
            if (area[p] > 0) spin[p] = glm::mix(old[p], spin[p], .5);
        findEdges();
    }
}

// Volume of all continental rock in km3. The tests use it: this rock must not appear or disappear without a
// cause.
double PlateWorld::landVolume() const {
    double v = 0;
    for (auto &c : crust) v += c.land * grid->area[c.cell];
    return v * set.radius * set.radius;
}

int PlateWorld::plates() const {
    return int(std::count_if(area.begin(), area.end(), [](double a) { return a > 0; }));
}

double PlateWorld::cover(int p) const { return area[p] / (4 * k::pi); }

// Mean speed of a plate in mm per year (root mean square of all its cells).
double PlateWorld::speed(int plate) const {
    double sum = 0, w = 0;
    for (int c = 0; c < grid->cells; ++c)
        if (top[c] >= 0 && crust[top[c]].plate == plate) {
            sum += glm::length(glm::cross(spin[plate], dvec3(grid->centre[c]))) * grid->area[c];
            w += grid->area[c];
        }
    return w > 0 ? sum / w * set.radius : 0;
}

double PlateWorld::heightOf(const Crust &c) const {
    // Continental crust on top of sea floor also carries the 7 km of the ocean crust.
    double sea = -oceanDepth(time - c.born);
    return c.land <= 0 ? sea : std::max(sea, landHeight(c.land));
}

// Makes a small copy of the present state for the picture.
PlateFrame PlateWorld::frame() const {
    const CubeGrid &g = *grid;
    PlateFrame f;
    f.time = float(time);
    f.id.resize(g.cells);
    f.height.resize(g.cells);
    f.change.resize(g.cells);
    f.age.resize(g.cells);
    f.volcano.resize(g.cells);
    std::vector<int> number(size_t(most) * 256, -1); // (plate, origin) -> number in `parts`
    for (int c = 0; c < g.cells; ++c) {
        int t = top[c];
        for (int k_ = 0; t < 0 && k_ < 4; ++k_) t = top[g.next[c][k_]];
        if (t < 0) continue;
        auto &q = crust[t];
        int &n = number[q.plate * 256 + q.origin];
        if (n < 0) {
            n = std::min(int(f.parts.size()), 255);
            dquat back = glm::inverse(turn[q.plate]);
            if (q.origin != 255) back = origins[q.origin] * back;
            if (f.parts.size() < 256) f.parts.push_back({glm::quat(back), uint8_t(q.plate), q.origin == 255});
        }
        f.id[c] = uint8_t(n);
        double h = heightOf(q);
        if (h > 0) f.dry += g.area[c] / float(4 * k::pi);
        f.highest = std::max(f.highest, float(h));
        f.height[c] = int16_t(std::clamp(h, -12000., 12000.));
        if (q.origin != 255) { // sea floor becomes deeper with age, land follows its thickness
            double sea = -oceanDepth(-q.born), old = q.first > 0 ? std::max(landHeight(q.first), sea) : sea;
            f.change[c] = int16_t(std::clamp(h - old, -12000., 12000.));
        }
        f.age[c] = isLand(q) ? 255 : uint8_t(std::clamp(time - q.born, 0., 254.));
        f.volcano[c] = uint8_t(q.volcano * 255);
        f.speed += float(glm::length(glm::cross(spin[q.plate], dvec3(g.centre[c]))) * set.radius * g.area[c] /
                         (4 * k::pi));
    }
    f.created = float(created);
    for (int p = 0; p < most; ++p)
        f.plates.push_back({serial[p], glm::quat(turn[p]), vec3(spin[p]), float(cover(p))});
    f.marks.reserve(edges.size());
    for (auto &e : edges)
        f.marks.push_back({e.mid, e.across, e.length, e.opening, uint8_t(e.type),
                           uint8_t(e.under < 0      ? 0
                                   : e.under == e.b ? 1
                                                    : 2)});
    return f;
}

// Starts a thread that calculates the future in advance. The time slider can then go to each time at once.
void PlateFilm::start(std::function<std::unique_ptr<PlateWorld>(const std::atomic<bool> &)> make,
                      double end) {
    stop();
    quit = false;
    done = 0;
    frames.clear();
    story.clear();
#ifdef __EMSCRIPTEN__
    // A page in a browser has one thread, thus the plates do not run in the background there. No scene of
    // the browser version uses them yet.
    (void)make;
    (void)end;
#else
    worker = std::thread([this, make, end] {
        auto w = make(quit);
        while (w && !quit) {
            auto f = std::make_shared<const PlateFrame>(w->frame());
            {
                std::lock_guard<std::mutex> hold(lock);
                frames.push_back(f);
                story = w->events;
            }
            done = w->time;
            if (w->time >= end) break;
            for (int i = 0; i < 4 && !quit; ++i) w->step(.5);
        }
    });
#endif
}

// Stops the calculation in the background and waits for the end of its thread.
void PlateFilm::stop() {
    quit = true;
    if (worker.joinable()) worker.join();
}

// Gives the frame before the time t and the frame after it. The picture mixes the two frames.
std::pair<std::shared_ptr<const PlateFrame>, std::shared_ptr<const PlateFrame>>
PlateFilm::around(double t) const {
    std::lock_guard<std::mutex> hold(lock);
    if (frames.empty()) return {};
    int i = std::clamp(int(t / 2), 0, int(frames.size()) - 1);
    return {frames[i], frames[std::min(i + 1, int(frames.size()) - 1)]};
}

std::vector<PlateWorld::Event> PlateFilm::events() const {
    std::lock_guard<std::mutex> hold(lock);
    return story;
}

std::vector<PlateWorld::Cell> randomPlates(const CubeGrid &g, int count, uint64_t seed) {
    // Each cell belongs to the nearest of `count` random points (a Voronoi diagram). Small waves make the
    // straight borders irregular.
    Rng rng;
    rng.s = hash64(seed);
    std::vector<dvec3> point(count), wave(6), shift(6);
    std::vector<double> size(count);
    for (auto &p : point) p = rng.direction();
    for (auto &s : size) s = rng.range(-.25, .25);
    for (auto &w : wave) w = rng.direction() * rng.range(4, 16);
    for (auto &s : shift) s = rng.direction() * 6.;
    std::vector<PlateWorld::Cell> out(g.cells);
    for (int c = 0; c < g.cells; ++c) {
        dvec3 p = g.centre[c], q = p;
        for (size_t i = 0; i < wave.size(); ++i)
            q += glm::sin(dvec3(glm::dot(p, wave[i])) + shift[i]) * (.35 / glm::length(wave[i]));
        q = glm::normalize(q);
        double best = -9;
        for (int i = 0; i < count; ++i)
            if (double d = glm::dot(q, point[i]) + size[i]; d > best) best = d, out[c].plate = i;
        out[c].age = 90;
    }
    return out;
}

std::unique_ptr<PlateWorld> randomWorld(std::shared_ptr<const CubeGrid> g, PlateWorld::Settings s, int count,
                                        uint64_t seed) {
    Rng rng;
    rng.s = hash64(seed + 99);
    std::vector<dvec3> spins;
    for (int i = 0; i < count; ++i) spins.push_back(rng.direction() * (40 / s.radius));
    // At half of the borders, one of the plates already hangs in the mantle and pulls.
    std::vector<std::pair<int, int>> slabs;
    for (int a = 0; a < count; ++a)
        for (int b = a + 1; b < count; ++b)
            if (rng.uniform() < .5) slabs.push_back(rng.uniform() < .5 ? std::pair(a, b) : std::pair(b, a));
    auto cells = randomPlates(*g, count, seed);
    return std::make_unique<PlateWorld>(std::move(g), s, cells, spins, seed, slabs);
}
} // namespace qc
