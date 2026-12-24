#include "tectonics.h"
#include "../core/constants.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

namespace qc {
static constexpr double deg = k::pi / 180;

// Longitude and latitude in degrees -> direction from the centre of the planet.
dvec3 onGlobe(double lon, double lat) {
    lon *= deg;
    lat *= deg;
    return {std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)};
}

dvec2 lonLat(dvec3 p) {
    p = glm::normalize(p);
    return {std::atan2(p.y, p.x) / deg, std::asin(std::clamp(p.z, -1., 1.)) / deg};
}

// ---------------------------------------------------------------- outlines on the sphere
// Two directions that are perpendicular to n and to each other.
static void tangents(vec3 n, vec3 &a, vec3 &b) {
    a = glm::normalize(glm::cross(std::abs(n.z) < .9f ? vec3(0, 0, 1) : vec3(1, 0, 0), n));
    b = glm::cross(n, a);
}

bool insideRing(const std::vector<vec3> &ring, vec3 p) {
    // Stand at p and look at each corner. If the total turn is 360 degrees, the outline goes around p.
    vec3 a, b;
    tangents(p, a, b);
    float sum = 0;
    vec2 last{glm::dot(ring.back(), a), glm::dot(ring.back(), b)};
    for (auto &q : ring) {
        vec2 d{glm::dot(q, a), glm::dot(q, b)};
        sum += std::atan2(last.x * d.y - last.y * d.x, last.x * d.x + last.y * d.y);
        last = d;
    }
    return std::abs(sum) > 3.f;
}

std::vector<uint32_t> triangulate(const std::vector<vec3> &ring) {
    // Project the outline to a plane. The stereographic projection keeps small shapes correct.
    int n = int(ring.size());
    vec3 c(0), a, b;
    for (auto &p : ring) c += p;
    c = glm::normalize(c);
    tangents(c, a, b);
    std::vector<dvec2> v(n);
    for (int i = 0; i < n; ++i) {
        double s = 2 / (1 + glm::dot(dvec3(ring[i]), dvec3(c)) + 1e-9);
        v[i] = {glm::dot(ring[i], a) * s, glm::dot(ring[i], b) * s};
    }
    auto cross = [&](int i, int j, int k_) {
        return (v[j].x - v[i].x) * (v[k_].y - v[i].y) - (v[j].y - v[i].y) * (v[k_].x - v[i].x);
    };
    double area = 0;
    for (int i = 0, j = n - 1; i < n; j = i++) area += v[j].x * v[i].y - v[j].y * v[i].x;
    std::vector<int> next(n), prev(n);
    for (int i = 0; i < n; ++i) { // the list runs counterclockwise
        next[i] = area > 0 ? (i + 1) % n : (i + n - 1) % n;
        prev[i] = area > 0 ? (i + n - 1) % n : (i + 1) % n;
    }
    std::vector<uint32_t> out;
    out.reserve(size_t(n) * 3);
    // An "ear" is a corner that points outward, and its triangle holds no other corner. Cut ears until only
    // one triangle is left. Only corners that point inward can be in the way.
    const double nothing = 1e-9; // some outlines have double points. Their triangles have no area
    auto inward = [&](int i) { return cross(prev[i], i, next[i]) <= nothing; };
    int left = n, i = 0, misses = 0;
    auto cut = [&](int c) {
        next[prev[c]] = next[c];
        prev[next[c]] = prev[c];
        i = next[c];
        --left;
        misses = 0;
    };
    while (left > 3) {
        int p = prev[i], q = next[i];
        double size = cross(p, i, q);
        if (std::abs(size) <= nothing) {
            cut(i);
            continue;
        }
        bool ear = size > 0;
        for (int j = next[q]; ear && j != p; j = next[j]) {
            if (v[j] == v[p] || v[j] == v[q] || v[j] == v[i]) continue;
            if (cross(p, i, j) >= 0 && cross(i, q, j) >= 0 && cross(q, p, j) >= 0 && inward(j)) ear = false;
        }
        if (ear) {
            out.insert(out.end(), {uint32_t(p), uint32_t(i), uint32_t(q)});
            cut(i);
        } else if (++misses <= left) {
            i = q;
        } else { // the outline crosses itself: cut the smallest corner that points outward
            int best = i;
            double least = 1e9;
            for (int k_ = 0, c = i; k_ < left; ++k_, c = next[c])
                if (double a = cross(prev[c], c, next[c]); a > 0 && a < least) least = a, best = c;
            if (least < 1e9)
                out.insert(out.end(), {uint32_t(prev[best]), uint32_t(best), uint32_t(next[best])});
            cut(best);
        }
    }
    out.insert(out.end(), {uint32_t(prev[i]), uint32_t(i), uint32_t(next[i])});
    return out;
}

// ---------------------------------------------------------------- reading the files
namespace {
struct Reader { // reads numbers from a file in memory
    std::vector<char> d;
    size_t p = 0;

    bool open(const std::string &path) {
        std::ifstream f(path, std::ios::binary);
        d.assign(std::istreambuf_iterator<char>(f), {});
        return !d.empty();
    }

    template <class T>
    T get() {
        T v{};
        if (p + sizeof(T) <= d.size()) memcpy(&v, &d[p], sizeof(T));
        p += sizeof(T);
        return v;
    }

    // false: the file ended too early, or a number in it is wrong. Then nothing of it is safe to use.
    bool complete() const { return p <= d.size(); }

    // Reads the number of the parts that follow. Each part needs a minimum of `bytes` bytes in the file. Thus
    // a damaged file cannot ask for more memory than its own size allows.
    size_t count(size_t bytes) {
        size_t n = get<uint32_t>();
        if (p <= d.size() && n <= (d.size() - p) / bytes) return n;
        p = d.size() + 1;
        return 0;
    }

    std::vector<vec3> line() { // number of points, then longitude and latitude in 0.01 degree
        std::vector<vec3> v(get<uint16_t>());
        for (auto &q : v) {
            double lon = get<int16_t>() * .01, lat = get<int16_t>() * .01;
            q = vec3(onGlobe(lon, lat));
        }
        return v;
    }
};

void bound(PlateShape &s) { // the cone that contains all points of the outline
    vec3 c(0);
    for (auto &p : s.ring) c += p;
    s.centre = glm::normalize(c);
    s.reach = 1;
    for (auto &p : s.ring) s.reach = std::min(s.reach, glm::dot(p, s.centre));
    s.reach -= 1e-4f;
}
} // namespace

// ---------------------------------------------------------------- the published past
bool PlateHistory::load(const std::string &folder) {
    std::map<int, int> number;
    auto at = [&](int id) {
        auto [i, isNew] = number.try_emplace(id, int(ids.size()));
        if (isNew) {
            ids.push_back(id);
            rows.emplace_back();
        }
        return i->second;
    };
    for (auto &r : readCsv(folder + "/plate_rotations.csv")) {
        if (r.size() < 6) continue;
        double angle = toNumber(r[4]) * deg;
        // Plate 0 is the mantle below the plates: it does not move. Call at() before the push_back below,
        // because at() can move the list in the memory.
        int plate = at(int(toNumber(r[0]))), fixed = int(toNumber(r[5]));
        fixed = fixed ? at(fixed) : -1;
        rows[plate].push_back(
            {toNumber(r[1]), glm::angleAxis(angle, onGlobe(toNumber(r[3]), toNumber(r[2]))), fixed});
    }
    Reader f;
    if (rows.empty() || !f.open(folder + "/plate_shapes.bin")) return false;
    f.p = 4;
    shapes.resize(f.count(10));
    for (auto &s : shapes) {
        s.plate = at(int(f.get<uint32_t>()));
        s.land = f.get<uint8_t>() != 0;
        f.p += 1;
        s.from = f.get<int16_t>() * .25f;
        s.ring = f.line();
        if (s.ring.size() < 3) return false; // an outline needs a minimum of three points
        bound(s);
    }
    if (!f.complete()) return false;
    Reader g;
    if (g.open(folder + "/plate_borders.bin")) {
        g.p = 4;
        lines.resize(g.count(4));
        for (auto &t : lines) {
            g.get<uint16_t>(); // the age: 0, 5, 10, ... million years
            t.resize(g.get<uint16_t>());
            for (auto &b : t) {
                b.type = g.get<uint8_t>();
                b.side = g.get<uint8_t>();
                b.line = g.line();
            }
        }
        if (!g.complete()) lines.clear(); // the plates move correctly also without the lines
    }
    return true;
}

int PlateHistory::index(int id) const {
    auto i = std::find(ids.begin(), ids.end(), id);
    return i == ids.end() ? -1 : int(i - ids.begin());
}

// The file gives each plate relative to another plate, and only for some ages. Between two ages, the plate
// turns with a constant speed around one pole. This is a "spherical linear interpolation" (slerp).
dquat PlateHistory::relative(int plate, double age, int &fixed) const {
    auto &r = rows[plate];
    fixed = -1;
    if (r.empty()) return dquat(1, 0, 0, 0);
    const Row *best = &r[0];
    for (size_t i = 0; i < r.size(); ++i) {
        if (std::abs(r[i].age - age) < std::abs(best->age - age)) best = &r[i];
        if (i + 1 < r.size() && r[i].fixed == r[i + 1].fixed && r[i].age <= age && age <= r[i + 1].age &&
            r[i + 1].age > r[i].age) {
            fixed = r[i].fixed;
            return glm::slerp(r[i].q, r[i + 1].q, (age - r[i].age) / (r[i + 1].age - r[i].age));
        }
    }
    fixed = best->fixed;
    return best->q;
}

dquat PlateHistory::rotation(int plate, double age) const {
    // Example: India moves relative to Antarctica, Antarctica relative to Africa, Africa relative to the
    // mantle. Multiply the rotations of this chain.
    auto chain = [&](double t) {
        dquat q(1, 0, 0, 0);
        for (int p = plate, n = 0; p >= 0 && n < 40; ++n) {
            int fixed;
            q = relative(p, t, fixed) * q;
            p = fixed;
        }
        return q;
    };
    return glm::normalize(chain(age) * glm::inverse(chain(0)));
}

int PlateHistory::shapeAt(dvec3 p, double age) const {
    // Calculate each rotation only once, and only when it is necessary. Today, no plate has moved.
    std::vector<dquat> q(ids.size(), age > 0 ? dquat(0, 0, 0, 0) : dquat(1, 0, 0, 0));
    int found = -1;
    for (int i = 0; i < int(shapes.size()); ++i) {
        auto &s = shapes[i];
        if (s.from < age || (found >= 0 && !s.land)) continue; // continents are above the ocean floor
        if (q[s.plate] == dquat(0, 0, 0, 0)) q[s.plate] = glm::inverse(rotation(s.plate, age));
        vec3 old = vec3(q[s.plate] * p);
        if (glm::dot(old, s.centre) > s.reach && insideRing(s.ring, old)) {
            found = i;
            if (s.land) break;
        }
    }
    return found;
}

// The file has the borders for each 5 million years. This function gives the nearest ones.
const std::vector<PlateBorder> &PlateHistory::borders(double age) const {
    static const std::vector<PlateBorder> none;
    if (lines.empty()) return none;
    return lines[std::clamp(int(std::lround(age / 5)), 0, int(lines.size()) - 1)];
}

// ---------------------------------------------------------------- today
bool PlatesNow::load(const std::string &folder) {
    for (auto &r : readCsv(folder + "/plates_now.csv"))
        if (r.size() >= 5)
            plates.push_back({r[0], r[1], onGlobe(toNumber(r[3]), toNumber(r[2])) * toNumber(r[4]) * deg, 0});
    Reader f;
    if (plates.empty() || !f.open(folder + "/plates_now.bin")) return false;
    f.p = 4;
    shapes.resize(f.count(4));
    for (auto &s : shapes) {
        s.plate = f.get<uint16_t>();
        s.ring = f.line();
        if (s.ring.size() < 3 || s.plate >= int(plates.size())) return false;
        bound(s);
    }
    if (!f.complete()) return false;
    // The file gives all speeds relative to the Pacific plate. It is better to use the mean of all plates as
    // the reference ("no net rotation"). Then the plates together do not turn relative to the inner Earth.
    CubeGrid g(40);
    dvec3 net(0);
    for (int c = 0; c < g.cells; ++c) {
        int k_ = plateAt(g.centre[c]);
        if (k_ < 0) continue;
        dvec3 p = g.centre[c];
        plates[k_].area += g.area[c] / (4 * k::pi);
        net += glm::cross(p, glm::cross(plates[k_].spin, p)) * double(g.area[c]);
    }
    net *= 3 / (8 * k::pi); // for a ball that turns as one body, this integral gives its rotation vector
    for (auto &p : plates) p.spin -= net;
    static const std::map<std::string, int> kinds{
        {"OSR", BorderRidge},     {"CRB", BorderRidge},     {"SUB", BorderTrench},   {"OCB", BorderTrench},
        {"CCB", BorderCollision}, {"OTF", BorderTransform}, {"CTF", BorderTransform}};
    for (auto &r : readCsv(folder + "/plate_steps.csv")) {
        if (r.size() < 10) continue;
        PlateStep s;
        s.a = vec3(onGlobe(toNumber(r[0]), toNumber(r[1])));
        s.b = vec3(onGlobe(toNumber(r[2]), toNumber(r[3])));
        s.plates = r[4];
        s.type = r[5];
        s.speed = float(toNumber(r[6]));
        s.azimuth = float(toNumber(r[7]));
        s.height = float(toNumber(r[8]));
        s.age = float(toNumber(r[9]));
        auto k_ = kinds.find(s.type);
        s.kind = k_ == kinds.end() ? BorderOther : k_->second;
        steps.push_back(s);
    }
    return true;
}

// Finds the plate of today at a place. A place is inside a shape when it is inside one of its triangles.
int PlatesNow::plateAt(dvec3 p) const {
    vec3 q(p);
    for (auto &s : shapes)
        if (glm::dot(q, s.centre) > s.reach && insideRing(s.ring, q)) return s.plate;
    return -1;
}

dvec3 PlatesNow::velocity(int plate, dvec3 p) const {
    return glm::cross(plates[plate].spin, glm::normalize(p)) * 6371.;
}

std::string regionName(dvec3 p) {
    // The nearest point of this list gives the name. Large continents have more than one point.
    static const std::vector<std::pair<const char *, dvec2>> list{
        {"North America", {-110, 58}}, {"North America", {-92, 38}},  {"North America", {-150, 65}},
        {"North America", {-72, 52}},  {"Mexico", {-102, 23}},        {"Greenland", {-42, 72}},
        {"South America", {-60, -5}},  {"South America", {-64, -30}}, {"South America", {-70, -48}},
        {"Europe", {10, 48}},          {"Europe", {32, 52}},          {"Scandinavia", {18, 64}},
        {"Iberia", {-4, 40}},          {"Africa", {0, 18}},           {"Africa", {22, 22}},
        {"Africa", {22, 0}},           {"Africa", {24, -22}},         {"East Africa", {41, 5}},
        {"Arabia", {46, 23}},          {"Madagascar", {47, -20}},     {"Siberia", {100, 64}},
        {"Siberia", {75, 62}},         {"Siberia", {145, 65}},        {"Central Asia", {68, 42}},
        {"India", {78, 21}},           {"China", {108, 33}},          {"Southeast Asia", {104, 14}},
        {"Indonesia", {114, -2}},      {"New Guinea", {142, -6}},     {"Japan", {138, 37}},
        {"Australia", {134, -25}},     {"Australia", {120, -27}},     {"Australia", {146, -27}},
        {"New Zealand", {172, -42}},   {"Antarctica", {90, -75}},     {"Antarctica", {0, -80}},
        {"Antarctica", {-100, -78}},   {"Turkey", {33, 39}},          {"Iran", {54, 33}}};
    const char *name = "";
    double best = -2;
    for (auto &[text, at] : list)
        if (double d = glm::dot(p, onGlobe(at.x, at.y)); d > best) best = d, name = text;
    return name;
}

// Sea level, ice and plants of the past. The table has rounded values from the geological literature. Between
// two lines of the table, the function mixes the values.
Climate pastClimate(double age) {
    Climate c;
    // The sea level follows the volume of the oceans: many young, high ridges push the water onto the land.
    // The numbers are between the curves of Haq (1987, 2005) and Miller (2005).
    static const double sea[][2] = {{0, 0},     {3, 20},    {15, 40},   {34, 65},   {50, 120},  {66, 130},
                                    {80, 170},  {95, 170},  {120, 130}, {145, 90},  {165, 80},  {180, 30},
                                    {200, 10},  {225, 20},  {250, 5},   {280, 30},  {320, 30},  {340, 90},
                                    {360, 130}, {380, 140}, {400, 80},  {420, 110}, {450, 200}, {470, 170},
                                    {510, 100}, {541, 10},  {600, 0}};
    c.sea = 0;
    for (size_t i = 1; i < std::size(sea); ++i)
        if (age >= sea[i - 1][0] && age < sea[i][0])
            c.sea = glm::mix(sea[i - 1][1], sea[i][1], (age - sea[i - 1][0]) / (sea[i][0] - sea[i - 1][0]));

    // Ice ages: {start, end, ice in the north, ice in the south}
    static const double ice[][4] = {{2.6, 0, 78, 66},   {34, 2.6, 91, 67}, {335, 260, 91, 58},
                                    {450, 440, 91, 60}, {650, 635, 0, 0},  {717, 661, 0, 0}};
    c.iceNorth = c.iceSouth = 91;
    for (auto &i : ice)
        if (age <= i[0] && age >= i[1]) {
            c.iceNorth = i[2];
            c.iceSouth = i[3];
            break;
        }
    // The first small land plants lived about 470 million years ago. The first forests grew 385 million years
    // ago.
    c.plants = std::clamp((470 - age) / 85, 0., 1.);
    return c;
}

const char *periodName(double time) {
    // The time scale of the International Commission on Stratigraphy: start of each period in Ma.
    static const std::pair<double, const char *> list[] = {
        {2.58, "Quaternary"}, {23, "Neogene"},     {66, "Paleogene"},     {145, "Cretaceous"},
        {201.4, "Jurassic"},  {251.9, "Triassic"}, {298.9, "Permian"},    {358.9, "Carboniferous"},
        {419.2, "Devonian"},  {443.8, "Silurian"}, {485.4, "Ordovician"}, {538.8, "Cambrian"},
        {635, "Ediacaran"},   {720, "Cryogenian"}, {1000, "Tonian"}};
    if (time > 0) return "Future";
    for (auto &[start, name] : list)
        if (-time <= start) return name;
    return "Tonian";
}

// Reads the small height map of the Earth for the physics. The picture uses a larger one.
bool EarthHeights::load(const std::string &folder) {
    Reader f;
    if (!f.open(folder + "/earth_height.bin") || f.d.size() != 720 * 360 * 2) return false;
    v.resize(720 * 360);
    memcpy(v.data(), f.d.data(), f.d.size());
    return true;
}

// Mean height in m near a direction.
double EarthHeights::at(dvec3 p) const {
    dvec2 l = lonLat(p);
    int x = std::clamp(int((l.x + 180) * 2), 0, 719), y = std::clamp(int((90 - l.y) * 2), 0, 359);
    return double(v[size_t(y) * 720 + x]) - 32768;
}

// Makes the start of the force model: the crust, the plates and the speeds of today.
EarthStart earthToday(const CubeGrid &g, const PlatesNow &now, const PlateHistory &past,
                      const EarthHeights &h, const std::atomic<bool> *quit) {
    EarthStart s;
    s.cells.resize(g.cells);
    parallelFor(
        g.cells,
        [&](int b, int e) {
            for (int c = b; c < e; ++c) {
                if (quit && *quit) return;
                dvec3 p = g.centre[c];
                auto &q = s.cells[c];
                q.plate = std::max(0, now.plateAt(p));
                int i = past.shapeAt(p, 0);
                double height = h.at(p);
                // The shapes know what is continent and what is ocean floor. The height gives the thickness.
                if (height > -200 || (i >= 0 && past.shapes[i].land && height > -3500))
                    q.land = float(std::clamp(landThickness(height), 16., 70.));
                q.age = i >= 0 && !past.shapes[i].land ? past.shapes[i].from : 100;
            }
        },
        256);
    for (auto &p : now.plates) s.spins.push_back(p.spin);
    // "NZ\\SA" means that the first plate (Nazca) sinks. "SU/AU" means that the second plate (Australia)
    // sinks.
    std::map<std::string, int> number;
    for (size_t i = 0; i < now.plates.size(); ++i) number[now.plates[i].code] = int(i);
    std::map<std::pair<int, int>, double> length;
    for (auto &t : now.steps) {
        if (t.type != "SUB" || t.plates.size() < 5) continue;
        int a = number[t.plates.substr(0, 2)], b = number[t.plates.substr(3, 2)];
        length[t.plates[2] == '/' ? std::pair(b, a) : std::pair(a, b)] += glm::distance(t.a, t.b) * 6371.;
    }
    for (auto &[pair, l] : length)
        if (l > 200) s.slabs.push_back(pair);
    return s;
}

// ---------------------------------------------------------------- the grid on the sphere
vec3 CubeGrid::direction(int face, double u, double v) const {
    // The tangent makes the cells almost equal: the largest cell has 1.4 times the area of the smallest.
    float a = float(std::tan(u * k::pi / 4)), b = float(std::tan(v * k::pi / 4));
    switch (face) { // the axes of the OpenGL cube map
    case 0:
        return glm::normalize(vec3(1, -b, -a));
    case 1:
        return glm::normalize(vec3(-1, -b, a));
    case 2:
        return glm::normalize(vec3(a, 1, b));
    case 3:
        return glm::normalize(vec3(a, -1, -b));
    case 4:
        return glm::normalize(vec3(a, -b, 1));
    default:
        return glm::normalize(vec3(-a, -b, -1));
    }
}

// Finds the cell that contains a direction.
int CubeGrid::at(vec3 p) const {
    float x = std::abs(p.x), y = std::abs(p.y), z = std::abs(p.z), a, b, m;
    int f;
    if (x >= y && x >= z) {
        f = p.x > 0 ? 0 : 1;
        m = x;
        a = p.x > 0 ? -p.z : p.z;
        b = -p.y;
    } else if (y >= z) {
        f = p.y > 0 ? 2 : 3;
        m = y;
        a = p.x;
        b = p.y > 0 ? p.z : -p.z;
    } else {
        f = p.z > 0 ? 4 : 5;
        m = z;
        a = p.z > 0 ? p.x : -p.x;
        b = -p.y;
    }
    // atan(t) for |t| <= 1 as a polynomial. The largest error is 0.0004 degree, and it is much faster.
    auto angle = [](float t) {
        float s = t * t;
        return t *
               (.99997726f +
                s * (-.33262347f + s * (.19354346f + s * (-.11643287f + s * (.05265332f - s * .01172120f)))));
    };
    int i = std::clamp(int((angle(a / m) * 1.27323954f + 1) * .5f * n), 0, n - 1),
        j = std::clamp(int((angle(b / m) * 1.27323954f + 1) * .5f * n), 0, n - 1);
    return (f * n + j) * n + i;
}

CubeGrid::CubeGrid(int size) : n(size), cells(6 * size * size), centre(cells), area(cells), next(cells) {
    // Solid angle of a rectangle on a cube face, measured from the centre of the face
    auto corner = [](double a, double b) { return std::atan2(a * b, std::sqrt(a * a + b * b + 1)); };
    auto edge = [&](int i) { return std::tan((2. * i / n - 1) * k::pi / 4); };
    for (int f = 0; f < 6; ++f)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                int c = (f * n + j) * n + i;
                double u = (2. * i + 1) / n - 1, v = (2. * j + 1) / n - 1, d = 2. / n;
                centre[c] = direction(f, u, v);
                area[c] = float(corner(edge(i + 1), edge(j + 1)) - corner(edge(i), edge(j + 1)) -
                                corner(edge(i + 1), edge(j)) + corner(edge(i), edge(j)));
                // A point just behind each side of the cell is in the neighbour cell. This is also correct
                // when the neighbour is on the next face of the cube.
                d *= .52;
                next[c] = {at(direction(f, u + d, v)), at(direction(f, u - d, v)), at(direction(f, u, v + d)),
                           at(direction(f, u, v - d))};
            }
}

// ---------------------------------------------------------------- heights
double oceanDepth(double t) {
    // New ocean floor is hot and thus high. It cools, becomes heavier and sinks.
    t = std::max(t, 0.);
    return t < 20 ? 2600 + 365 * std::sqrt(t) : 5651 - 2473 * std::exp(-.0278 * t);
}

// Continental crust (2830 kg/m3) floats on the mantle (3300 kg/m3) as ice floats on water. Crust with a
// thickness of 34 km has its surface at sea level. Below the sea, the weight of the water pushes it down.
static constexpr double floatAbove = 1000 * (1 - 2830. / 3300),
                        floatBelow = floatAbove * 3300 / (3300 - 1030);

double landHeight(double t) { return (t - 34) * (t > 34 ? floatAbove : floatBelow); }

double landThickness(double h) { return 34 + h / (h > 0 ? floatAbove : floatBelow); }

// ---------------------------------------------------------------- can the plates move?
PlateBudget plateBudget(double F, double Ts, double Tm, double depth, double g, double water) {
    const double conduct = 3.3, rho = 3300, expand = 3e-5; // W/(m K), kg/m3, 1/K
    PlateBudget b;
    double D = conduct * (Tm - Ts) / F; // the cold layer in which heat moves only by conduction
    b.plateThickness = D / 1000;
    b.friction = .6 * std::pow(.1, std::clamp(water, 0., 1.));
    double L = std::min(700e3, depth * 1000);          // a slab hangs down to the lower mantle
    b.pull = rho * g * expand * (Tm - Ts) / 2 * D * L; // the cold slab is heavier than the hot mantle
    double brittle = D / 2;                            // the hot lower half does not break, it flows
    b.resist = b.friction * rho * g * brittle * brittle + 5e8 * D * D / (6 * 300e3); // friction + bending
    b.ratio = b.pull / b.resist;
    return b;
}
} // namespace qc
