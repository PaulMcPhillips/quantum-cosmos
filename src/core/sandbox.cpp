// The sandbox, part 1: the objects, the forces, and one step of the simulation.
// Part 2 (collisions, tides, explosions) is in crashes.cpp.
#include "sandbox.h"
#include "constants.h"
#include <cstdarg>
#include <immintrin.h>
#include <map>
#include <mutex>

namespace qc {
// ------------------------------------------------------------------ Objects

// Radius (km) of a planet. The full calculation of the inside (planetStructure) needs 4 ms. Thus this
// function calculates it for fixed masses only, 10 for each power of ten, stores the results and
// interpolates.
static double planetRadius(double mass, const Layers &mix) {
    double sum = mix.iron + mix.rock + mix.water + mix.gas;
    if (sum <= 0) return 1;
    if (mass <
        1e20) { // Too small: gravity does not compress the material. The density is that of the material.
        double volume = (mix.iron / 7870 + mix.rock / 3000 + mix.water / 930 + mix.gas / 300) / sum * mass;
        return std::cbrt(3 * volume / (4 * k::pi)) / 1000;
    }
    static std::map<std::array<int, 5>, double> table; // key: the four layers in steps of 1/64, and the mass
    static std::mutex m;
    std::lock_guard lock(m);
    double x = std::log10(mass) * 10, lower = std::floor(x), logR[2];
    for (int i = 0; i < 2; ++i) {
        std::array<int, 5> key{int(std::lround(mix.iron / sum * 64)), int(std::lround(mix.rock / sum * 64)),
                               int(std::lround(mix.water / sum * 64)), int(std::lround(mix.gas / sum * 64)),
                               int(lower) + i};
        auto it = table.find(key);
        if (it == table.end()) {
            Layers l{key[0] / 64., key[1] / 64., key[2] / 64., key[3] / 64.};
            it = table.emplace(key, planetStructure(std::pow(10., (lower + i) / 10), l).radius / 1000).first;
        }
        logR[i] = std::log(it->second);
    }
    return std::exp(logR[0] + (logR[1] - logR[0]) * (x - lower));
}

// Calculates the values that follow from the mass: type, radius, light and temperature.
void measure(Thing &t) {
    double suns = t.mass / k::Msun;
    // Hydrogen gas under high pressure starts nuclear fusion. Then the planet becomes a brown dwarf or a
    // star.
    if (t.kind == Kind::Planet && suns > .0124 && t.mix.gas > .3) t.kind = Kind::BrownDwarf;
    if (t.kind == Kind::BrownDwarf && suns > .075) t.kind = Kind::Star;
    if (t.kind == Kind::Star && suns > 300) t.kind = Kind::BlackHole; // no star can be so heavy
    if (t.kind == Kind::NeutronStar && suns > neutronStarLimit) t.kind = Kind::BlackHole;
    // Light (Sun = 1) of a sphere with the radius (km) and the temperature of the object. Stefan-Boltzmann
    // law.
    auto power = [&] { return std::pow(t.radius / 695700, 2) * std::pow(t.temperature / 5772, 4); };
    t.light = t.temperature = 0;
    switch (t.kind) {
    case Kind::Planet:
        // A small change of the mass changes the radius by less than 1 %. Do not calculate it again.
        if (t.sized > 0 && std::abs(t.mass / t.sized - 1) < .02) return;
        t.radius = planetRadius(t.mass, t.mix);
        break;
    case Kind::BrownDwarf:
        t.radius = k::Rjup / 1000;
        t.temperature = std::min(2900., 2800 * std::pow(suns / .075, .83) * std::pow(10., -.32));
        t.light = power();
        break;
    case Kind::Star: {
        // The fit gives a new star. The Sun is in the middle of its life, and it is 43 % brighter than it was
        // as a new star. Light stars do not change so much.
        double age = std::clamp((suns - .3) / .5, 0., 1.);
        t.light = starLuminosity(suns) * (1 + age * (1 / starLuminosity(1) - 1));
        t.radius = starRadius(suns) * (1 + age * (1 / starRadius(1) - 1)) * 695700;
        t.temperature = 5772 * std::pow(t.light, .25) / std::sqrt(t.radius / 695700);
        break;
    }
    case Kind::WhiteDwarf:
        t.radius = whiteDwarfRadius(std::min(suns, 1.43) * k::Msun) / 1000;
        t.temperature = 12000;
        t.light = power();
        break;
    case Kind::NeutronStar:
        t.radius = neutronStarRadius(std::min(suns, 2.04) * k::Msun) / 1000;
        t.temperature = 1e6;
        t.light = power();
        break;
    case Kind::BlackHole:
        t.radius = schwarzschildRadius(t.mass) / 1000;
        t.heat = 0;
        break;
    }
    t.sized = t.mass;
}

// Moment of inertia. 0.4 is a sphere with constant density. A dense centre makes the number smaller.
double inertia(const Thing &t) {
    double f = t.kind == Kind::Planet       ? (t.mix.gas > .5  ? .26
                                               : t.mass > 1e21 ? .34
                                                               : .4)
               : t.kind == Kind::Star       ? .07
               : t.kind == Kind::BrownDwarf ? .22
                                            : .36;
    return f * t.mass * t.radius * t.radius;
}

// Makes an object with a usual rotation. The axis has a small tilt.
Thing makeThing(Kind kind, double mass, Layers mix, const std::string &name) {
    Thing t;
    t.kind = kind;
    t.mass = mass;
    t.mix = mix;
    t.name = name;
    measure(t);
    uint64_t h = hash64(uint64_t(mass / 1e10) + std::hash<std::string>{}(name));
    t.seed = float(h % 1000) * .37f;
    double hours = t.kind == Kind::Star ? 600 : t.kind == Kind::Planet ? (mix.gas > .1 ? 10 : 24) : 1;
    if (t.kind == Kind::NeutronStar) hours = 1. / 3600; // one turn each second
    double tilt = .4 * double((h >> 20) % 1000) / 1000, a = 2 * k::pi * double((h >> 40) % 1000) / 1000;
    t.spin = inertia(t) * 2 * k::pi / (hours * 3600) *
             dvec3(std::sin(tilt) * std::cos(a), std::sin(tilt) * std::sin(a), std::cos(tilt));
    return t;
}

// The name of the type for the menu.
const char *typeName(const Thing &t) {
    switch (t.kind) {
    case Kind::BrownDwarf:
        return "Brown dwarf";
    case Kind::Star:
        return t.mass < .45 * k::Msun ? "Red dwarf star" : t.mass < 8 * k::Msun ? "Star" : "Giant star";
    case Kind::WhiteDwarf:
        return "White dwarf";
    case Kind::NeutronStar:
        return "Neutron star";
    case Kind::BlackHole:
        return "Black hole";
    default:
        break;
    }
    double earths = t.mass / k::Mearth;
    if (t.mix.gas > .5) return "Gas giant";
    if (t.mix.gas > .02) return "Ice giant";
    if (t.mass < 5e19) return t.mix.water > .4 ? "Comet" : "Asteroid";
    if (earths < .03) return t.mix.water > .25 ? "Icy moon" : "Rocky moon";
    if (t.mix.water > .1) return "Ocean planet";
    return earths > 1.8 ? "Super-Earth" : "Rocky planet";
}

// Distance (km) from the host at which its tides are as strong as the gravity of the object itself. The exact
// number for a fluid is 2.456 (Roche 1849). Friction keeps small bodies together until they are nearer. The
// gas of a star is dense in the centre, thus it survives until it is much nearer.
double rocheLimit(const Thing &t, double hostMass) {
    double small = std::clamp((t.radius - 100) / 200, 0., 1.);
    double factor = t.kind == Kind::Planet || t.kind == Kind::BrownDwarf ? 1.6 + .856 * small : 1.2;
    return factor * t.radius * std::cbrt(hostMass / t.mass);
}

// In the habitable zone, a planet with air like the Earth can have liquid water. The formula gives the light
// on the planet (Earth = 1) at the two edges. The colour of the star has an influence.
void habitableZone(const Thing &star, double &inner, double &outer) {
    double T = std::clamp(star.temperature, 2600., 7200.) - 5780;
    double in = 1.107 + T * (1.332e-4 + T * (1.580e-8 + T * (-8.308e-12 - T * 1.931e-15)));
    double out = .356 + T * (6.171e-5 + T * (1.698e-9 + T * (-3.198e-12 - T * 5.575e-16)));
    inner = std::sqrt(star.light / in) * k::au_km;
    outer = std::sqrt(star.light / out) * k::au_km;
}

// White dwarfs, neutron stars and black holes.
static bool isCompact(const Thing &t) { return t.kind >= Kind::WhiteDwarf; }

// Distance between the centres at which two things are in contact. Two black holes have no surface. They fall
// together without help when the distance is less than the last stable orbit, 6 G M / c^2.
static double contactDistance(const Thing &a, const Thing &b) {
    double D = a.radius + b.radius;
    if (isCompact(a) && isCompact(b)) D = std::max(D, 6 * kmG * (a.mass + b.mass) / (k::c_km * k::c_km));
    return D;
}

// ------------------------------------------------------------------ Simple functions of the sandbox

double Sandbox::random() { return double(hash64(s.dice++) >> 11) * 0x1.0p-53; }

dvec3 Sandbox::randomDirection() {
    double z = random() * 2 - 1, a = random() * 2 * k::pi, q = std::sqrt(1 - z * z);
    return {q * std::cos(a), q * std::sin(a), z};
}

Thing *Sandbox::find(uint32_t id) {
    for (auto &t : s.things)
        if (t.id == id) return &t;
    return nullptr;
}

const Thing *Sandbox::find(uint32_t id) const { return const_cast<Sandbox *>(this)->find(id); }

void Sandbox::clear() {
    s = State{};
    before = s;
    changed();
}

// Loads a saved state.
void Sandbox::load(const State &x) {
    s = before = x;
    changed();
}

// The lists changed. Thus the lists of the last step are not correct, and the step must find the discs again.
void Sandbox::changed() {
    path.clear();
    pieceR.clear();
    pieceV.clear();
    discsReady = false;
}

uint32_t Sandbox::add(Thing t) {
    if (t.sized == 0) measure(t);
    t.id = s.next++;
    s.things.push_back(std::move(t));
    s.h = std::min(s.h, 1000.); // the new object can need smaller steps
    before = s;
    changed();
    return s.things.back().id;
}

bool Sandbox::remove(uint32_t id) {
    size_t n = s.things.size();
    std::erase_if(s.things, [&](const Thing &t) { return t.id == id; });
    std::erase_if(s.touches, [&](const Touch &c) { return c.a == id || c.b == id; });
    before = s;
    changed();
    return s.things.size() < n;
}

// Adds a line to the log. Only the last 60 lines stay.
void Sandbox::tell(Event::Type type, uint32_t id, dvec3 at, double energy, double size, const char *text,
                   ...) {
    if (quiet) return;
    char b[256];
    va_list a;
    va_start(a, text);
    vsnprintf(b, sizeof b, text, a);
    va_end(a);
    s.events.push_back({type, s.t, b, id, at, energy, size});
    if (s.events.size() > 60) s.events.erase(s.events.begin());
}

double Sandbox::totalMass() const {
    double m = 0;
    for (auto &t : s.things) m += t.mass;
    for (auto &p : s.pieces) m += p.mass;
    for (auto &b : s.blasts) m += b.mass;
    return m;
}

dvec3 Sandbox::momentum() const {
    dvec3 p = s.lostMomentum;
    for (auto &t : s.things) p += t.mass * t.v;
    for (auto &q : s.pieces) p += q.mass * q.v;
    for (auto &b : s.blasts) p += b.mass * b.v;
    return p;
}

// Angular momentum around the origin: orbits and rotations.
dvec3 Sandbox::angularMomentum() const {
    dvec3 L = s.pieceSpin;
    for (auto &t : s.things) L += t.mass * glm::cross(t.r, t.v) + t.spin;
    for (auto &q : s.pieces) L += q.mass * glm::cross(q.r, q.v);
    return L;
}

// Energy of the motion and of gravity. Pieces do not attract other pieces here.
double Sandbox::energy() const {
    double e = 0, g = kmG * opt.gravity;
    for (size_t i = 0; i < s.things.size(); ++i) {
        auto &a = s.things[i];
        e += .5 * a.mass * glm::dot(a.v, a.v);
        for (size_t j = i + 1; j < s.things.size(); ++j)
            e -= g * a.mass * s.things[j].mass / std::max(1e-9, glm::distance(a.r, s.things[j].r));
    }
    for (auto &p : s.pieces) {
        e += .5 * p.mass * glm::dot(p.v, p.v);
        for (auto &a : s.things) e -= g * a.mass * p.mass / std::max(1e-9, glm::distance(a.r, p.r));
    }
    return e;
}

// The thing that this one orbits: the heavier thing with the strongest tides that also holds it.
int Sandbox::parent(size_t i) const {
    int best = -1;
    double strongest = 0;
    auto &a = s.things[i];
    for (size_t j = 0; j < s.things.size(); ++j) {
        auto &b = s.things[j];
        if (j == i || b.mass < a.mass || (b.mass == a.mass && j > i)) continue;
        double d = glm::distance(a.r, b.r), mu = kmG * opt.gravity * (a.mass + b.mass);
        dvec3 u = a.v - b.v;
        if (.5 * glm::dot(u, u) - mu / d >= 0) continue; // too fast: it does not stay
        double tide = b.mass / (d * d * d);
        if (tide > strongest) {
            strongest = tide;
            best = int(j);
        }
    }
    return best;
}

// Temperature of a grey ground that receives the light of all stars and radiates it again as heat.
double Sandbox::warmth(dvec3 place) const {
    double light = 0; // Earth = 1
    for (auto &t : s.things)
        if (t.light > 0) {
            dvec3 x = place - t.r;
            light += t.light * k::au_km * k::au_km / std::max(glm::dot(x, x), t.radius * t.radius);
        }
    return 278.6 * std::pow(light, .25);
}

// ------------------------------------------------------------------ Forces between the things

// Accelerations of all things. The last entry of the lists is a clock: a body with the speed 1. Its position
// is the time. The gas sphere of an exploded star needs the time, but the integrator does not give it to us.
void Sandbox::forces(const std::vector<dvec3> &r, const std::vector<dvec3> &v, std::vector<dvec3> &a) const {
    size_t N = s.things.size();
    a.assign(N + 1, dvec3(0));
    const double c2 = k::c_km * k::c_km, c5 = c2 * c2 * k::c_km;
    for (size_t i = 0; i < N; ++i)
        for (size_t j = i + 1; j < N; ++j) {
            double sum = gm[i] + gm[j];
            if (sum <= 0) continue;
            dvec3 x = r[i] - r[j], u = v[i] - v[j], rel; // rel = acceleration of i relative to j
            double d2 = glm::dot(x, x), d = std::sqrt(d2);
            if (int c = pairTouch[i * N + j]) {
                // In contact: the two objects overlap. The force becomes smaller towards the centre, as
                // inside of a planet. Friction makes the lighter object slower.
                double D = contactDistance(s.things[i], s.things[j]);
                rel = -sum / (D * D * D) * std::min(1., D * D * D / (d2 * d)) * x - s.touches[c - 1].drag * u;
            } else {
                rel = -sum / (d2 * d) * x;                            // Newton
                if (opt.relativity && std::max(gm[i], gm[j]) > 5e9) { // a star or something heavier
                    // Einstein's correction of the order 1/c^2 for two bodies. It turns the orbit slowly.
                    double eta = gm[i] * gm[j] / (sum * sum), v2 = glm::dot(u, u), rate = glm::dot(x, u) / d;
                    dvec3 n = x / d;
                    rel -= sum / (c2 * d2) *
                           (n * ((1 + 3 * eta) * v2 - 2 * (2 + eta) * sum / d - 1.5 * eta * rate * rate) -
                            2 * (2 - eta) * rate * u);
                    // Order 1/c^5: gravitational waves take energy away. Only very dense objects can orbit so
                    // near to each other that this is important.
                    if (isCompact(s.things[i]) && isCompact(s.things[j]))
                        rel += 1.6 * eta * sum * sum / (c5 * d2 * d) *
                               (rate * (3 * v2 + 17. / 3 * sum / d) * n - (v2 + 3 * sum / d) * u);
                }
            }
            a[i] += gm[j] / sum * rel; // the lighter object gets the larger part
            a[j] -= gm[i] / sum * rel;
        }
    // The gas of exploded stars. Inside of the sphere, only the gas that is nearer to the centre attracts.
    for (auto &b : s.blasts) {
        double t = r[N].x, R = b.radius(t), g = kmG * opt.gravity * b.mass;
        dvec3 centre = b.r + b.v * (t - b.time);
        for (size_t i = 0; i < N; ++i) {
            dvec3 x = r[i] - centre;
            double d = std::max(glm::length(x), R);
            a[i] -= g / (d * d * d) * x;
        }
    }
}

// The step must not jump over a near passage. Thus it is not longer than the time in which the gap between
// two objects can become half as large.
double Sandbox::longestStep() const {
    double limit = 1e15;
    size_t N = s.things.size();
    for (size_t i = 0; i < N; ++i)
        for (size_t j = i + 1; j < N; ++j) {
            double D = contactDistance(s.things[i], s.things[j]);
            double gap = std::max(glm::distance(s.things[i].r, s.things[j].r) - D, .25 * D);
            limit = std::min(limit, .5 * gap / (glm::distance(s.things[i].v, s.things[j].v) + 1e-12));
        }
    // An explosion grows by not more than 20 % in each step while it passes the objects.
    for (auto &b : s.blasts) {
        double R = b.radius(s.t), farthest = 0;
        for (auto &t : s.things)
            farthest = std::max(farthest, glm::distance(t.r, b.r + b.v * (s.t - b.time)));
        if (R < 1.5 * farthest) limit = std::min(limit, .2 * R / b.speed);
    }
    return std::min(limit, pieceStep);
}

// Makes one smooth path for each thing from the positions, velocities and accelerations at both ends of a
// step.
std::vector<Sandbox::Curve> Sandbox::curves(double H, const std::vector<dvec3> &r,
                                            const std::vector<dvec3> &v) const {
    size_t N = s.things.size();
    std::vector<dvec3> a1;
    forces(r, v, a1);
    std::vector<Curve> list(N);
    for (size_t i = 0; i < N; ++i) {
        auto &c = list[i].c;
        c[0] = s.things[i].r;
        c[1] = H * s.things[i].v;
        c[2] = .5 * H * H * integrator.a0[i];
        // The last three numbers follow from the conditions at the end of the step.
        dvec3 p = r[i] - c[0] - c[1] - c[2], q = H * v[i] - c[1] - 2. * c[2], w = H * H * a1[i] - 2. * c[2];
        c[3] = 10. * p - 4. * q + .5 * w;
        c[4] = -15. * p + 7. * q - w;
        c[5] = 6. * p - 3. * q + .5 * w;
    }
    return list;
}

// Looks for the first contact in the step, or for the end of a contact of the type "through". The result is
// false if there is none. `when` is the time after the start of the step.
bool Sandbox::nextContact(double H, double &when, int &I, int &J) const {
    size_t N = s.things.size();
    bool found = false;
    when = H;
    for (size_t i = 0; i < N; ++i)
        for (size_t j = i + 1; j < N; ++j) {
            int c = pairTouch[i * N + j];
            bool leaving = c && s.touches[c - 1].through;
            if (c && !leaving) continue;
            double D = contactDistance(s.things[i], s.things[j]);
            // f(x) is negative while the two objects overlap.
            auto f = [&](double x) {
                double g = glm::length(path[i].at(x) - path[j].at(x)) - D;
                return leaving ? -g : g;
            };
            dvec3 x0 = path[i].c[0] - path[j].c[0], u0 = path[i].c[1] - path[j].c[1],
                  u1 = path[i].slope(1) - path[j].slope(1);
            double gap = glm::length(x0) - D;
            if (!leaving && gap > 1.5 * std::max(glm::length(u0), glm::length(u1))) continue; // too far away
            // They overlap at the start and come nearer. This can be a new object of the player.
            if (!leaving && gap <= 0) {
                if (glm::dot(x0, u0) < 0) {
                    when = 0;
                    I = int(i);
                    J = int(j);
                    return true;
                }
                continue;
            }
            // Look at 16 points of the path. If the objects overlap at one of them, or if they are nearest
            // between two of them, search for the exact time.
            double last = 0, lastF = f(0), lastButOne = 0;
            for (int q = 1; q <= 16; ++q) {
                double x = q / 16., fx = f(x), hit = -1;
                if (fx < 0)
                    hit = x;
                else if (q > 1 && !leaving && lastF < fx) { // the lowest point is before x: find it
                    double a = lastButOne, b = x;
                    for (int e = 0; e < 40; ++e) {
                        double p = a + (b - a) / 3, w = b - (b - a) / 3;
                        (f(p) < f(w) ? b : a) = f(p) < f(w) ? w : p;
                    }
                    if (f((a + b) / 2) < 0) {
                        hit = (a + b) / 2;
                        last = lastButOne;
                    }
                }
                if (hit >= 0) {
                    double a = last, b = hit; // f changes its sign between a and b
                    for (int e = 0; e < 60; ++e) {
                        double p = (a + b) / 2;
                        (f(p) < 0 ? b : a) = p;
                    }
                    if (b * H < when) {
                        when = b * H;
                        I = int(i);
                        J = int(j);
                        found = true;
                    }
                    break;
                }
                lastButOne = last;
                last = x;
                lastF = fx;
            }
        }
    return found;
}

// ------------------------------------------------------------------ Debris

// Finds the debris that is near a thing. If it is heavy, its own gravity is important, and moons can grow in
// it. The function also finds the longest step at which the debris still moves smoothly in the picture.
void Sandbox::findDiscs() {
    discs.clear();
    discsReady = true;
    pieceStep = 1e300;
    size_t n = s.pieces.size(), N = s.things.size();
    if (!n || !N) return;
    std::vector<float> rate(n); // speed of the orbit in radians for each second
    std::vector<int> host(n), planet(N);
    // Debris near a moonlet belongs to the disc of the planet that the moonlet orbits.
    for (size_t j = 0; j < N; ++j) {
        int up = s.things[j].minor ? parent(j) : -1;
        planet[j] = up >= 0 ? up : int(j);
    }
    parallelFor(
        int(n),
        [&](int b, int e) {
            for (int i = b; i < e; ++i) {
                double strongest = 0;
                host[i] = -1;
                for (size_t j = 0; j < N; ++j) {
                    dvec3 x = s.pieces[i].r - s.things[j].r;
                    double d2 = glm::dot(x, x), w = gm[j] / (d2 * std::sqrt(d2));
                    if (w > strongest) {
                        strongest = w;
                        // 10 Roche limits. Farther away, the pieces are too far from each other.
                        double roche = 2.456 * std::cbrt(3 * s.things[j].mass / (4 * k::pi * 3e12));
                        host[i] = d2 < 100 * roche * roche ? planet[j] : -1;
                    }
                }
                rate[i] = float(std::sqrt(strongest));
            }
        },
        256);
    // 0.35 radians for each step. A few very fast pieces do not count, because they would stop everything.
    std::vector<float> sorted = rate;
    auto nth = sorted.begin() + std::min(n - 1, size_t(n * .96));
    std::nth_element(sorted.begin(), nth, sorted.end());
    if (*nth > 0) pieceStep = .35 / *nth;
    if (!opt.discs) return;
    for (size_t j = 0; j < N; ++j) {
        Disc D{int(j), 0, {}};
        float fastest = 0;
        for (size_t i = 0; i < n; ++i)
            if (host[i] == int(j) && s.pieces[i].mass > 0 && s.pieces[i].stuff != Piece::Gas) {
                D.pieces.push_back(int(i));
                D.mass += s.pieces[i].mass;
                fastest = std::max(fastest, rate[i]);
            }
        if (D.pieces.size() < 2 || D.mass < 1e-5 * s.things[j].mass) continue;
        pieceStep = std::min(pieceStep, .2 / fastest); // collisions between pieces need smaller steps
        discs.push_back(std::move(D));
    }
}

// Gravity between the pieces of each disc. AVX instructions calculate 8 pairs at the same time.
void Sandbox::discGravity() {
    pull.assign(s.pieces.size(), dvec3(0));
    for (auto &D : discs) {
        int n = int(D.pieces.size()), m = (n + 7) / 8 * 8; // the lists have a length that is a multiple of 8
        std::vector<float> X(m), Y(m), Z(m), W(m), F(3 * n);
        dvec3 centre = s.things[D.host].r;
        double size = 0;
        for (int i = 0; i < n; ++i) {
            auto &p = s.pieces[D.pieces[i]];
            dvec3 x = p.r - centre; // small numbers, because a float has only 7 digits
            X[i] = float(x.x);
            Y[i] = float(x.y);
            Z[i] = float(x.z);
            W[i] = float(kmG * opt.gravity * p.mass);
            size += p.radius;
        }
        // Softening: at distances less than the mean radius, the force stops to grow.
        const __m256 eps = _mm256_set1_ps(float(std::pow(size / n, 2)));
        parallelFor(
            n,
            [&](int b, int e) {
                for (int i = b; i < e; ++i) {
                    __m256 xi = _mm256_set1_ps(X[i]), yi = _mm256_set1_ps(Y[i]), zi = _mm256_set1_ps(Z[i]);
                    __m256 ax = _mm256_setzero_ps(), ay = ax, az = ax;
                    for (int j = 0; j < m; j += 8) {
                        __m256 dx = _mm256_sub_ps(_mm256_loadu_ps(&X[j]), xi),
                               dy = _mm256_sub_ps(_mm256_loadu_ps(&Y[j]), yi),
                               dz = _mm256_sub_ps(_mm256_loadu_ps(&Z[j]), zi);
                        __m256 q =
                            _mm256_fmadd_ps(dx, dx, _mm256_fmadd_ps(dy, dy, _mm256_fmadd_ps(dz, dz, eps)));
                        // G m / d^3
                        __m256 w = _mm256_div_ps(_mm256_loadu_ps(&W[j]), _mm256_mul_ps(q, _mm256_sqrt_ps(q)));
                        ax = _mm256_fmadd_ps(w, dx, ax);
                        ay = _mm256_fmadd_ps(w, dy, ay);
                        az = _mm256_fmadd_ps(w, dz, az);
                    }
                    float t[3][8];
                    _mm256_storeu_ps(t[0], ax);
                    _mm256_storeu_ps(t[1], ay);
                    _mm256_storeu_ps(t[2], az);
                    for (int c = 0; c < 3; ++c)
                        for (int q = 0; q < 8; ++q) F[3 * i + c] += t[c][q];
                }
            },
            32);
        // The sum of all forces must be zero. The rounding of the floats makes a small error. Remove it.
        dvec3 sum(0);
        for (int i = 0; i < n; ++i)
            sum += s.pieces[D.pieces[i]].mass * dvec3(F[3 * i], F[3 * i + 1], F[3 * i + 2]);
        for (int i = 0; i < n; ++i)
            pull[D.pieces[i]] = dvec3(F[3 * i], F[3 * i + 1], F[3 * i + 2]) - sum / D.mass;
    }
}

// Moves all pieces by one step in the gravity of the things. The things pull the pieces, and the pieces pull
// the things. Thus the total momentum does not change. Each piece has its own small steps.
void Sandbox::drift(double H) {
    size_t n = s.pieces.size(), N = s.things.size();
    hitBy.assign(n, -1);
    if (!n) return;
    // A symplectic method of order 4 with four forces for each step ("PEFRL", Omelyan and others 2002): it
    // moves and accelerates in turn. The energy of an orbit then stays constant also after thousands of
    // turns.
    constexpr double xi = .1786178958448091, lambda = -.2123418310626054, chi = -.06626458266981849;
    constexpr double go[5] = {xi, chi, 1 - 2 * (chi + xi), chi, xi};
    constexpr double push[4] = {(1 - 2 * lambda) / 2, lambda, lambda, (1 - 2 * lambda) / 2};
    std::vector<double> swallow(N), inner(N, 0.);
    for (size_t j = 0; j < N; ++j) {
        auto &t = s.things[j];
        swallow[j] = t.radius;
        // Near a black hole, the formula of Paczynski & Wiita gives the correct last stable orbit.
        if (t.kind == Kind::BlackHole) {
            inner[j] = t.radius;
            swallow[j] = 2 * t.radius;
        } else if (isCompact(t)) // gas near a small star falls in quickly because of friction
            swallow[j] = std::max(t.radius, .02 * 2.456 * std::cbrt(3 * t.mass / (4 * k::pi * 3e12)));
    }
    // Fixed groups of 64 pieces. Each group has its own sums, and the sums are added in the same sequence.
    // Thus the result does not depend on the number of threads.
    int groups = int(n + 63) / 64;
    std::vector<dvec3> kick(groups * N, dvec3(0)), shift(groups * N, dvec3(0));
    double g = kmG * opt.gravity;
    parallelFor(
        groups,
        [&](int b, int e) {
            std::vector<dvec3> place(N);
            for (int q = b; q < e; ++q)
                for (size_t i = q * size_t(64); i < std::min(n, (q + 1) * size_t(64)); ++i) {
                    auto &p = s.pieces[i];
                    double t = 0;
                    while (t < H && hitBy[i] < 0) {
                        // The strongest attraction decides the length of the small step: 0.2 radians of an
                        // orbit.
                        double w = 0;
                        for (size_t j = 0; j < N; ++j) {
                            dvec3 x = p.r - path[j].at(t / H);
                            double d2 = glm::dot(x, x);
                            w = std::max(w, gm[j] / (d2 * std::sqrt(d2)));
                        }
                        double left = H - t, count = std::ceil(left * std::sqrt(w) / .2 + 1e-9);
                        double h = left / std::max(1., count), at = t;
                        for (int k = 0; k < 5 && hitBy[i] < 0; ++k) {
                            p.r += go[k] * h * p.v;
                            at += go[k] * h;
                            if (k == 4) break;
                            dvec3 a(0);
                            for (size_t j = 0; j < N; ++j) {
                                dvec3 x = p.r - path[j].at(at / H);
                                double d = glm::length(x);
                                if (d < swallow[j] + p.radius) {
                                    // Gas passes a planet, but a star or a black hole collects it.
                                    if (p.stuff != Piece::Gas || s.things[j].kind != Kind::Planet) {
                                        hitBy[i] = int(j);
                                        break;
                                    }
                                    d = swallow[j] + p.radius;
                                }
                                double z = d - inner[j];
                                dvec3 aj = -gm[j] / (z * z * d) * x;
                                a += aj;
                                dvec3 back = p.mass * push[k] * h * aj; // the momentum that the thing loses
                                kick[q * N + j] -= back;
                                shift[q * N + j] -= back * (H - at);
                            }
                            for (auto &bl : s.blasts) {
                                double T = before.t + at;
                                dvec3 x = p.r - bl.r - bl.v * (T - bl.time);
                                double d = std::max(glm::length(x), bl.radius(T));
                                a -= g * bl.mass / (d * d * d) * x;
                            }
                            p.v += push[k] * h * a;
                        }
                        t += h;
                        if (count <= 1) break;
                    }
                }
        },
        1);
    for (int q = 0; q < groups; ++q)
        for (size_t j = 0; j < N; ++j)
            if (s.things[j].mass > 0) {
                s.things[j].v += kick[q * N + j] / s.things[j].mass;
                s.things[j].r += shift[q * N + j] / s.things[j].mass;
            }
}

// ------------------------------------------------------------------ The step

void Sandbox::step(double until) {
    if (until <= s.t) return;
    before = s;
    size_t N = s.things.size();
    gm.resize(N);
    for (size_t i = 0; i < N; ++i) gm[i] = kmG * opt.gravity * s.things[i].mass;
    pairTouch.assign(N * N, 0);
    for (size_t c = 0; c < s.touches.size(); ++c) {
        size_t i = 0, j = 0;
        for (size_t q = 0; q < N; ++q) {
            if (s.things[q].id == s.touches[c].a) i = q;
            if (s.things[q].id == s.touches[c].b) j = q;
        }
        pairTouch[i * N + j] = pairTouch[j * N + i] = int(c) + 1;
    }
    if (!discsReady) {
        findDiscs();
        discGravity();
    }

    // 1. The things. The last body is the clock, see forces().
    std::vector<dvec3> r(N + 1), v(N + 1);
    auto start = [&] {
        for (size_t i = 0; i < N; ++i) {
            r[i] = s.things[i].r;
            v[i] = s.things[i].v;
        }
        r[N] = {s.t, 0, 0};
        v[N] = {1, 0, 0};
    };
    auto force = [this](const std::vector<dvec3> &x, const std::vector<dvec3> &u, std::vector<dvec3> &a) {
        forces(x, u, a);
    };
    auto exists = [N](size_t i) { return i < N; };
    integrator.smallest = 1e-9;
    double limit = std::min(until - s.t, longestStep());
    start();
    double H = integrator.advance(r, v, 1, s.h, limit, force, exists);
    path = curves(H, r, v);
    int I = -1, J = -1;
    double when;
    bool contact = nextContact(H, when, I, J);
    if (contact && when <= 1e-9 * H) { // they already overlap
        beginTouch(I, J);
        path.clear();
        return;
    }
    if (contact) { // calculate the step again. It then ends exactly at the contact.
        start();
        double h = when;
        double done = integrator.advance(r, v, 1, h, when, force, exists);
        contact = done > when * (1 - 1e-9);
        H = done;
        path = curves(H, r, v);
    }
    for (size_t i = 0; i < N; ++i) {
        s.things[i].r = r[i];
        s.things[i].v = v[i];
    }

    // 2. The debris: half a push from the other debris, the motion, and later the second half.
    for (auto &D : discs)
        for (int i : D.pieces) s.pieces[i].v += .5 * H * pull[i];
    drift(H);
    pieceR.resize(s.pieces.size());
    pieceV.resize(s.pieces.size());
    for (size_t i = 0; i < s.pieces.size(); ++i) {
        pieceR[i] = s.pieces[i].r;
        pieceV[i] = s.pieces[i].v;
    }
    s.t = H >= until - s.t ? until : s.t + H;

    // 3. Rotation and cooling. A hot surface loses heat with the fourth power of its temperature.
    for (auto &t : s.things) {
        double I0 = inertia(t);
        if (I0 > 0) t.turn = std::fmod(t.turn + glm::length(t.spin) / I0 * H, 2 * k::pi);
        if (t.heat > 0) {
            double R = t.radius * 1000, K = 4 * k::pi * R * R * k::sigmaSB / (t.mass * 1200);
            t.heat = std::pow(std::pow(t.heat, -3.) + 3 * K * H, -1. / 3);
            if (t.heat < 300) t.heat = 0;
        }
    }
    for (auto &p : s.pieces) // the surface of a small piece becomes dark after some hours to days
        if (p.heat > 0) p.heat = float(std::pow(std::pow(double(p.heat), -3.) + 1e-15 * H, -1. / 3));

    // 4. Everything that can happen to the objects.
    discCollisions(H);
    swallowPieces();
    if (contact) {
        int c = pairTouch[I * N + J];
        if (c)
            s.touches[c - 1].done = true; // it went through the other object and leaves it now
        else
            beginTouch(I, J);
    }
    endTouches();
    if (opt.tides) tides(H);
    sweep();

    // 5. Find the discs again, and give the debris the second half of the push.
    N = s.things.size();
    gm.resize(N);
    for (size_t i = 0; i < N; ++i) gm[i] = kmG * opt.gravity * s.things[i].mass;
    findDiscs();
    discGravity();
    for (auto &D : discs)
        for (int i : D.pieces) s.pieces[i].v += .5 * H * pull[i];
}

// Position and velocity of a thing between the last two states.
void Sandbox::between(size_t i, double t, dvec3 &r, dvec3 &v) const {
    double H = s.t - before.t;
    if (i >= path.size() || H <= 0) {
        r = before.things[i].r;
        v = before.things[i].v;
        return;
    }
    double x = std::clamp((t - before.t) / H, 0., 1.);
    r = path[i].at(x);
    v = path[i].slope(x) / H;
}

// The same for a piece of debris: a polynomial of degree 3 (Hermite).
dvec3 Sandbox::pieceBetween(size_t i, double t) const {
    auto &p = before.pieces[i];
    double H = s.t - before.t;
    if (i >= pieceR.size() || H <= 0) return p.r;
    double x = std::clamp((t - before.t) / H, 0., 1.), y = 1 - x;
    return y * y * (1 + 2 * x) * p.r + x * x * (3 - 2 * x) * pieceR[i] +
           x * y * H * (y * p.v - x * pieceV[i]);
}
} // namespace qc
