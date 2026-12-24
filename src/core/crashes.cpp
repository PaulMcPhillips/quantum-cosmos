// The sandbox, part 2: collisions, tides, explosions, and moons that grow from debris.
// The laws for the results of the collisions are in collision.h.
#include "sandbox.h"
#include "constants.h"

namespace qc {
namespace {
bool isCompact(const Thing &t) { return t.kind >= Kind::WhiteDwarf; }

bool isStar(const Thing &t) { return t.kind == Kind::Star || t.kind == Kind::BrownDwarf; }

// Radius (km) of a piece with this mass (kg).
float pieceRadius(double mass, uint8_t stuff) {
    static const double density[] = {3e12, 1e12, 7.8e12, 5e11}; // kg/km^3: rock, ice, iron, gas
    return float(std::cbrt(3 * mass / (4 * k::pi * density[stuff])));
}

// A unit vector that is at 90 degrees to `a`.
dvec3 across(dvec3 a) {
    return glm::normalize(glm::cross(a, std::abs(a.z) < .9 ? dvec3(0, 0, 1) : dvec3(1, 0, 0)));
}

// The layers of two bodies after they became one body.
Layers together(const Layers &a, double ma, const Layers &b, double mb) {
    double t = ma + mb;
    auto f = [&](double x, double y) { return (x * ma + y * mb) / t; };
    return {f(a.iron, b.iron), f(a.rock, b.rock), f(a.water, b.water), f(a.gas, b.gas)};
}

// Heats a planet. `energy` in kg km^2/s^2. Rock needs 1200 J to heat 1 kg by 1 K. At 7000 K all rock is gas.
void warm(Thing &t, double energy) {
    if (t.kind != Kind::Planet) return;
    double rise = energy * 1e6 / (t.mass * 1200) * (t.mix.gas > .3 ? .1 : 1);
    if (rise > 60) t.heat = std::min(7000., std::max(t.heat, 250.) + rise);
}

// Marks the place of an impact. `way` is the direction from the centre of the planet.
void mark(Thing &t, dvec3 way, double size, double time) {
    auto *oldest = &t.scars[0];
    for (auto &q : t.scars)
        if (q.time < oldest->time) oldest = &q;
    *oldest = {vec3(glm::transpose(orientation(t)) * way), float(std::min(size, 1.2)), time};
}
} // namespace

// The axes of a turning object: the third axis is the axis of its rotation.
dmat3 orientation(const Thing &t) {
    double L = glm::length(t.spin);
    dvec3 z = L > 0 ? t.spin / L : dvec3(0, 0, 1), x = across(z), y = glm::cross(z, x);
    double c = std::cos(t.turn), q = std::sin(t.turn);
    return {c * x + q * y, c * y - q * x, z};
}

// ------------------------------------------------------------------ Contact

// The surfaces of the things i and j touch. This decides what will happen.
void Sandbox::beginTouch(int i, int j) {
    if (s.things[i].mass < s.things[j].mass) std::swap(i, j);
    Thing &A = s.things[i], &B = s.things[j]; // A is heavier
    dvec3 x = B.r - A.r, u = B.v - A.v;
    double d = glm::length(x), V = glm::length(u), sum = A.mass + B.mass, mu = A.mass * B.mass / sum;
    Touch c;
    c.a = A.id;
    c.b = B.id;
    c.start = s.t;
    c.side = d > 0 ? x / d : dvec3(1, 0, 0);
    c.way = V > 0 ? u / V : -c.side;
    c.orbit = mu * glm::cross(x, u);
    c.energy = .5 * mu * V * V;
    c.hit = {A.mass,          A.radius * 1000, B.mass,
             B.radius * 1000, V * 1000,        std::min(1., glm::length(glm::cross(c.side, c.way)))};
    if (isCompact(A) && isCompact(B)) {
        mergeCompact(c);
        return;
    }
    if ((A.kind == Kind::Planet && B.kind == Kind::Planet) || (isStar(A) && isStar(B)))
        c.result = crash(c.hit);
    else
        c.result.escape = std::sqrt(2 * k::G * sum / (c.hit.R + c.hit.r));
    c.through = c.result.type == Crash::HitAndRun;
    // Friction: the lighter object loses its speed on a way of approximately one planet radius.
    double fall = std::sqrt(kmG * opt.gravity * sum / (A.radius + B.radius));
    c.drag = c.through ? 0 : 1.5 * std::max(V, fall) / (A.radius + B.radius);
    ++A.hits;
    ++B.hits;
    if (A.minor) ++quiet; // the log does not show the collisions of moonlets and fragments
    double part = B.radius / A.radius;
    mark(A, c.side, 1.6 * std::min(part, 1.) * (part < .2 ? 3 : 1), s.t); // small bodies make large craters
    mark(B, -c.side, 1.2, s.t);
    tell(Event::Hit, A.id, x * (A.radius / (A.radius + B.radius)), c.energy * 1e6, B.radius,
         "%s hits %s at %.3g km/s (%.2f x escape speed), angle %.0f\u00b0", B.name.c_str(), A.name.c_str(), V,
         V * 1000 / c.result.escape, std::asin(c.hit.b) * 180 / k::pi);
    quiet = 0;
    s.touches.push_back(c);
}

// Looks at all contacts and finishes those that are complete.
void Sandbox::endTouches() {
    for (size_t q = 0; q < s.touches.size();) {
        Touch c = s.touches[q];
        Thing *A = find(c.a), *B = find(c.b);
        bool end = !A || !B;
        if (!end) {
            dvec3 x = B->r - A->r;
            double d = glm::length(x), D = A->radius + B->radius;
            if (c.through)
                end = c.done;
            else // the lighter object is deep inside, or it stopped, or the contact is already very long
                end = d < std::max(A->radius - B->radius, .35 * D) || glm::dot(x, B->v - A->v) > 0 ||
                      (s.t - c.start) * c.drag > 6;
        }
        if (!end) {
            ++q;
            continue;
        }
        s.touches.erase(s.touches.begin() + q);
        quiet = A && A->minor;
        if (A && B) (c.through ? leave(c) : settle(c));
        quiet = 0;
    }
}

// Throws pieces with the total mass `mass` away from the place of a collision. The pieces start near the
// surface of `from`. `way` is the direction of the projectile and `b` the sine of the impact angle: after a
// head-on hit the pieces fly to all sides, after a grazing hit most of them fly forward.
//   largest: mass of the largest piece. The others follow the power law of Leinhardt & Stewart.
//   speed:   typical speed that remains far away from the planet
//   drift:   mean velocity of all pieces relative to `from`
void Sandbox::spray(const Thing &from, double mass, int count, double largest, dvec3 way, dvec3 side,
                    double b, double speed, dvec3 drift, Layers stuff, float heat) {
    size_t first = s.pieces.size();
    dvec3 e3 = glm::cross(side, way);
    e3 = glm::length(e3) > 1e-6 ? glm::normalize(e3) : across(way);
    dvec3 e2 = glm::cross(e3, way), mean(0);
    double sum = 0;
    std::vector<double> m(count);
    for (int i = 0; i < count; ++i) sum += m[i] = largest * std::pow(i + 1., -3 / 2.85);
    // The law gives more mass to very small dust than to all large pieces. The program cannot show the dust.
    // Thus each piece stands for itself and for a part of the dust.
    for (auto &x : m) x = sum > mass ? x * mass / sum : x + (mass - sum) / count;
    double total = stuff.iron + stuff.rock + stuff.water + stuff.gas,
           escape = 2 * kmG * opt.gravity * from.mass;
    for (int i = 0; i < count; ++i) {
        Piece p;
        double pick = random() * total, a = random() * 2 * k::pi;
        p.stuff = pick < stuff.iron                ? Piece::Iron
                  : pick < stuff.iron + stuff.rock ? Piece::Rock
                  : pick < total - stuff.gas       ? Piece::Ice
                                                   : Piece::Gas;
        dvec3 out = way * (1.2 * b + .7 * (random() - .5)) +
                    (std::cos(a) * e2 + std::sin(a) * e3) * (1 - .55 * b) * (.4 + .6 * random()) +
                    side * .5 * b;
        out = glm::normalize(out);
        double far = -speed * std::log(1 - .999 * random()); // exponential law
        double R = from.radius * (1.02 + .5 * random());
        p.r = R * out;
        p.v = std::sqrt(far * far + escape / R) * glm::normalize(out + way * .5 * b + .2 * randomDirection());
        p.mass = m[i];
        p.radius = pieceRadius(p.mass, p.stuff);
        p.heat = heat * float(.6 + .4 * random());
        p.born = s.t;
        p.id = s.next++;
        mean += p.mass * p.v;
        s.pieces.push_back(p);
    }
    for (size_t i = first; i < s.pieces.size(); ++i) {
        s.pieces[i].v += drift - mean / mass + from.v;
        s.pieces[i].r += from.r;
    }
}

// Two things become one, and a part of the mass flies away. All sums stay the same: mass, momentum, position
// of the centre of mass, and angular momentum.
void Sandbox::settle(const Touch &c) {
    Thing A = *find(c.a), B = *find(c.b);
    double sum = A.mass + B.mass, q = B.mass / A.mass;
    dvec3 centre = (A.mass * A.r + B.mass * B.r) / sum, speed = (A.mass * A.v + B.mass * B.v) / sum;
    dvec3 L = A.spin + B.spin + c.orbit;
    double V = c.hit.V / 1000, E = c.energy;
    bool planets = A.kind == Kind::Planet && B.kind == Kind::Planet;
    int room = opt.maxPieces - int(s.pieces.size());

    Thing N = A; // the new object keeps the name of the heavier one
    N.sized = 0;
    N.strain = 0;
    N.mix = together(A.mix, A.mass, B.mix, B.mass);
    double fly = 0, disc = 0; // parts of the mass: away from the planet, and into its orbit
    if (planets) {
        fly = 1 - c.result.largest;
        if (c.result.type == Crash::Merge && sum > 1e22) disc = std::min(.06, discFraction(c.hit));
        if (disc < 1e-4) disc = 0;
    } else if (isStar(A) && isStar(B)) {
        fly = c.result.type == Crash::Merge ? starLoss(q) : 1 - c.result.largest;
    } else if (isStar(A) != isStar(B) && (isCompact(A) || isCompact(B))) {
        // A dense object and a star. Its gravity destroys the star. A part of the gas falls onto it.
        const Thing &dense = isCompact(A) ? A : B, &star = isCompact(A) ? B : A;
        N = dense;
        N.sized = 0;
        fly = .7 * star.mass / sum;
    } else if (isCompact(B)) { // a small black hole in a planet eats the planet from the inside
        N = B;
        N.sized = 0;
    }
    int flying = fly > 1e-9 ? std::min(room, int(60 + 640 * std::sqrt(fly))) : 0,
        orbiting = disc > 0 ? std::min(room - flying, 1000) : 0;
    if (flying < 10) fly = flying = 0;
    if (orbiting < 100) disc = orbiting = 0;
    N.mass = sum * (1 - fly - disc);

    if (planets && fly > 0) {
        // Iron cores. The result is between two cases: the cores always become one, or only if the target
        // grows.
        double a = A.mix.iron * A.mass, b = B.mix.iron * B.mass, M = N.mass;
        double core = .5 * (std::min(M, a + b) + (M > A.mass ? a + std::min(b, M - A.mass) : std::min(a, M)));
        double old = N.mix.iron, share = core / M;
        if (old < 1)
            for (double *x : {&N.mix.rock, &N.mix.water, &N.mix.gas}) *x *= (1 - share) / (1 - old);
        N.mix.iron = share;
    }
    measure(N);
    N.r = centre;
    N.v = speed;
    size_t first = s.pieces.size();
    float glow = float(std::clamp(300 + V * V * 60, 800., 5000.));
    if (flying) {
        // Mean velocity of the pieces: zero after a head-on hit. After a grazing hit they keep a part of the
        // velocity of the projectile.
        double mass = fly * sum, keep = std::min(.8, N.mass * B.mass / (mass * A.mass));
        dvec3 drift = c.way * (V * A.mass / sum * std::min(1., c.hit.b / .7) * keep);
        double typical = std::min(std::sqrt(.3 * E / mass), .4 * V);
        Layers stuff = together(A.mix, A.mass, B.mix, B.mass);
        if (!planets) stuff = {0, 0, 0, 1};
        spray(N, mass, flying, std::max(c.result.second * sum, mass / flying), c.way, c.side, c.hit.b,
              typical, drift, stuff, planets ? glow : 9000.f);
    }
    if (orbiting) makeDisc(N, disc * sum, orbiting, L, c.side, glow);

    // The rest of the momentum and of the angular momentum stays in the new object.
    dvec3 P(0), X(0), S(0);
    for (size_t i = first; i < s.pieces.size(); ++i) {
        auto &p = s.pieces[i];
        P += p.mass * (p.v - speed);
        X += p.mass * (p.r - centre);
        S += p.mass * glm::cross(p.r - centre, p.v - speed);
    }
    N.r = centre - X / N.mass;
    N.v = speed - P / N.mass;
    N.spin = L - S - N.mass * glm::cross(N.r - centre, N.v - speed);
    // A planet cannot turn faster than a satellite at its surface. The rest goes to dust that is not visible.
    double most = .8 * inertia(N) * std::sqrt(kmG * N.mass / std::pow(N.radius, 3)),
           have = glm::length(N.spin);
    if (N.kind != Kind::BlackHole && have > most) {
        s.pieceSpin += N.spin * (1 - most / have);
        N.spin *= most / have;
    }
    // The energy of the motion becomes heat. The bodies also fall into each other, this gives more heat.
    if (planets) {
        auto self = [](const Thing &t) { return .6 * kmG * t.mass * t.mass / t.radius; };
        double gravity = self(N) - self(A) - self(B) - kmG * A.mass * B.mass / (A.radius + B.radius);
        N.heat = std::max(A.heat * A.mass, B.heat * B.mass) / sum;
        warm(N, .4 * (E + std::max(0., gravity)));
    }
    s.heat += E;

    const char *a = A.name.c_str(), *b = B.name.c_str();
    double part = sum > 0 ? N.mass / sum * 100 : 0;
    uint32_t id = N.id;
    if (planets && c.result.type == Crash::Merge && disc > 0)
        tell(Event::Merge, id, dvec3(0), E * 1e6, N.radius,
             "%s and %s become one planet. %.1f %% of the mass goes into orbit", a, b, disc * 100);
    else if (planets && c.result.type == Crash::Merge)
        tell(Event::Merge, id, dvec3(0), E * 1e6, N.radius, "%s becomes a part of %s", b, a);
    else if (planets && c.result.type == Crash::Accretion)
        tell(Event::Merge, id, dvec3(0), E * 1e6, N.radius,
             "%s keeps %.1f %% of the total mass. The rest escapes", a, part);
    else if (planets)
        tell(Event::Shatter, id, dvec3(0), E * 1e6, N.radius,
             c.result.type == Crash::Shatter
                 ? "%s and %s break into pieces. The largest one has %.1f %% of the mass"
                 : "%s and %s break. The largest piece has %.0f %% of the mass",
             a, b, part);
    else if (isStar(A) && isStar(B))
        tell(Event::Merge, id, dvec3(0), E * 1e6, N.radius, "%s and %s become one star of %.3g Suns", a, b,
             N.mass / k::Msun);
    else if (isStar(N) || N.kind == Kind::BlackHole || fly == 0)
        tell(Event::Swallow, id, dvec3(0), E * 1e6, N.radius, "%s swallows %s", N.name.c_str(),
             N.id == A.id ? b : a);
    else
        tell(Event::Swallow, id, dvec3(0), E * 1e6, N.radius, "%s destroys %s and takes 30 %% of its gas",
             N.name.c_str(), N.id == A.id ? b : a);

    uint32_t gone = N.id == A.id ? B.id : A.id;
    *find(N.id) = N;
    std::erase_if(s.things, [&](const Thing &t) { return t.id == gone; });
    // The largest pieces of a heavy collision are bodies with their own gravity.
    // This is not useful for collisions between moonlets.
    if (planets && fly > 0 && !(A.minor && B.minor))
        for (size_t i = first, count = 0; i < s.pieces.size() && count < 3; ++i)
            if (s.pieces[i].mass > .003 * sum && s.pieces[i].mass > 1e18) {
                promote(i, "Fragment");
                ++count;
            }
    if (N.kind == Kind::WhiteDwarf && N.mass > chandrasekharMass * k::Msun) collapse(N.id);
}

// A disc of debris around a planet after a giant impact. The angular momentum for each kg is 0.98 in units of
// sqrt(G M a), where a is the Roche limit. This is the mean value of the published simulations (0.8 to 1.1).
void Sandbox::makeDisc(const Thing &N, double mass, int count, dvec3 L, dvec3 side, float heat) {
    dvec3 z = glm::normalize(L), x = side - glm::dot(side, z) * z;
    x = glm::length(x) > 1e-6 ? glm::normalize(x) : across(z);
    dvec3 y = glm::cross(z, x);
    double roche = 2.456 * std::cbrt(3 * N.mass / (4 * k::pi * 3e12)), mu = kmG * opt.gravity * N.mass;
    double a1 = std::max(.5 * roche, 1.15 * N.radius), a2 = 2.6 * roche;
    for (int i = 0; i < count; ++i) {
        Piece p;
        p.stuff = random() < .06 ? Piece::Iron : Piece::Rock; // the iron of both cores is now in the planet
        p.mass = mass / count;
        p.radius = pieceRadius(p.mass, Piece::Rock);
        // The amount of mass at each distance falls with the third power of the distance.
        double a = 1 / (1 / a1 + random() * (1 / a2 - 1 / a1)), e = .12 * random(),
               tilt = .06 * (random() - .5);
        // The debris starts on one side of the planet. It becomes a spiral, and then a disc.
        double f = (random() + random() - 1) * 1.9 + 1.2, node = random() * 2 * k::pi;
        double R = a * (1 - e * e) / (1 + e * std::cos(f)), h = std::sqrt(mu * a * (1 - e * e));
        dvec3 out = std::cos(f) * x + std::sin(f) * y, along = std::cos(f) * y - std::sin(f) * x;
        p.r = N.r + R * (out + tilt * std::sin(f + node) * z);
        p.v = N.v + mu / h * e * std::sin(f) * out + h / R * (along + tilt * std::cos(f + node) * z);
        p.heat = heat;
        p.born = s.t;
        p.id = s.next++;
        s.pieces.push_back(p);
    }
}

// The lighter object leaves the other one after a grazing hit.
void Sandbox::leave(const Touch &c) {
    Thing &A = *find(c.a), &B = *find(c.b);
    double sum = A.mass + B.mass, mu = A.mass * B.mass / sum;
    dvec3 x = B.r - A.r, u = B.v - A.v, speed = (A.mass * A.v + B.mass * B.v) / sum;
    double V = glm::length(u), escape = c.result.escape / 1000, merge = c.result.mergeSpeed / 1000;
    // The loss of energy is that of the slowest hit after which the two bodies still separate.
    double after = std::sqrt(std::max(V * V - (merge * merge - escape * escape), 1.002 * escape * escape));
    double keep = std::min(1., after / V);
    A.v = speed - u * keep * (B.mass / sum);
    B.v = speed + u * keep * (A.mass / sum);
    // Friction between the surfaces turns both bodies. This keeps the angular momentum constant.
    dvec3 lost = mu * glm::cross(x, u) * (1 - keep);
    A.spin += lost * (A.radius / (A.radius + B.radius));
    B.spin += lost * (B.radius / (A.radius + B.radius));
    double heat = .5 * mu * V * V * (1 - keep * keep);
    s.heat += heat;
    warm(A, heat * .3);
    warm(B, heat * .3);
    double rest = c.result.second * sum, broken = B.mass - rest;
    int count = std::min(opt.maxPieces - int(s.pieces.size()), int(60 + 500 * std::sqrt(broken / sum)));
    bool planets = A.kind == Kind::Planet;
    uint32_t a = A.id;
    std::string nameA = A.name, nameB = B.name;
    if (broken > .01 * B.mass && count >= 20) {
        B.mass = rest;
        measure(B);
        // The pieces keep the mean velocity of the projectile, thus the momentum does not change.
        spray(B, broken, count, std::max(.03 * broken, broken / count), glm::normalize(u), x / glm::length(x),
              0, .4 * escape, dvec3(0), planets ? B.mix : Layers{0, 0, 0, 1}, planets ? 2500.f : 9000.f);
        tell(Event::Shatter, a, x * .5, heat * 1e6, B.radius,
             "%s passes through the outer layers of %s. %.0f %% of it breaks into pieces", nameB.c_str(),
             nameA.c_str(), broken / (broken + rest) * 100);
    } else
        tell(Event::Hit, a, x * .5, heat * 1e6, B.radius, "%s leaves %s again. Both lose speed",
             nameB.c_str(), nameA.c_str());
}

// Two very dense objects become one. This needs less than one second.
void Sandbox::mergeCompact(const Touch &c) {
    Thing A = *find(c.a), B = *find(c.b), N = A;
    double sum = A.mass + B.mass, q = B.mass / A.mass;
    dvec3 centre = (A.mass * A.r + B.mass * B.r) / sum, speed = (A.mass * A.v + B.mass * B.v) / sum;
    dvec3 L = A.spin + B.spin + c.orbit;
    bool holes = A.kind == Kind::BlackHole && B.kind == Kind::BlackHole,
         dwarfs = A.kind == Kind::WhiteDwarf && B.kind == Kind::WhiteDwarf;
    N.kind = std::max(A.kind, B.kind); // the list of types goes from light to dense
    HoleMerger h = holes ? mergeHoles(q) : HoleMerger{dwarfs ? 1 : .975, .6, 0};
    N.mass = sum * h.mass;
    N.sized = 0;
    measure(N);
    // Waves in one direction push the black hole in the other direction, in the plane of the orbit.
    dvec3 plane = glm::length(L) > 0 ? across(glm::normalize(L)) : dvec3(1, 0, 0);
    N.r = centre;
    N.v = speed + h.kick * plane;
    s.lostMass += sum - N.mass;
    s.lostMomentum += sum * speed - N.mass * N.v;
    dvec3 axis = glm::length(L) > 0 ? glm::normalize(L) : dvec3(0, 0, 1);
    N.spin = N.kind == Kind::BlackHole ? axis * (h.spin * kmG * N.mass * N.mass / k::c_km) : L * .5;
    s.pieceSpin += L - N.spin;
    double joules = (sum - N.mass) * k::c * k::c;
    if (dwarfs)
        tell(Event::Merge, A.id, dvec3(0), c.energy * 1e6, N.radius,
             "%s and %s become one object of %.2f Suns", A.name.c_str(), B.name.c_str(), N.mass / k::Msun);
    else
        tell(
            Event::Waves, A.id, dvec3(0), joules, N.radius,
            "%s and %s become one. The result is a %s of %.4g Suns. Gravitational waves carry away %.3g Suns",
            A.name.c_str(), B.name.c_str(), N.kind == Kind::BlackHole ? "black hole" : "neutron star",
            N.mass / k::Msun, (sum - N.mass) / k::Msun);
    if (h.kick > 1)
        tell(Event::Info, A.id, dvec3(0), 0, 0, "The waves push the new black hole to %.0f km/s", h.kick);
    *find(A.id) = N;
    uint32_t gone = B.id;
    std::erase_if(s.things, [&](const Thing &t) { return t.id == gone; });
    if (N.kind == Kind::WhiteDwarf && N.mass > chandrasekharMass * k::Msun) collapse(N.id);
}

// ------------------------------------------------------------------ Explosions

// A white dwarf above the limit of Chandrasekhar. The carbon burns in one second, and nothing remains.
void Sandbox::collapse(uint32_t id) {
    Thing t = *find(id);
    tell(Event::Nova, 0, t.r, 1.5e44, t.radius,
         "%s is heavier than 1.44 Suns. It explodes as a supernova of the type Ia", t.name.c_str());
    burst(t, t.mass, 1.5e44);
    std::erase_if(s.things, [&](const Thing &x) { return x.id == id; });
}

// The end of a heavy star: its core collapses to a neutron star or a black hole, the rest flies away.
void Sandbox::explode(uint32_t id) {
    Thing *t = find(id);
    if (!t || t->kind != Kind::Star || t->mass < 8 * k::Msun) return;
    double suns = t->mass / k::Msun, rest = suns < 22 ? 1.2 + .04 * (suns - 8) : .35 * suns;
    tell(Event::Nova, 0, t->r, 1e44, t->radius, "%s explodes. A %s of %.2f Suns remains", t->name.c_str(),
         suns < 22 ? "neutron star" : "black hole", rest);
    burst(*t, (suns - rest) * k::Msun, 1e44);
    t->kind = suns < 22 ? Kind::NeutronStar : Kind::BlackHole;
    t->mass = rest * k::Msun;
    t->sized = 0;
    t->spin *= .001;
    measure(*t);
    before = s;
    changed();
}

// Makes the gas sphere of an explosion with this mass (kg) and energy (J).
void Sandbox::burst(const Thing &t, double mass, double energy) {
    // A sphere with constant density in which the speed grows with the radius has the energy 0.3 m v^2.
    double speed = std::min(.3 * k::c_km, std::sqrt(energy / (.3 * mass)) / 1000);
    s.blasts.push_back({s.t, mass, speed, t.radius, t.r, t.v});
    int count = std::clamp(opt.maxPieces - int(s.pieces.size()), 0, 700);
    for (int i = 0; i < count; ++i) { // these pieces only show where the gas is
        Piece p;
        p.stuff = Piece::Gas;
        dvec3 way = randomDirection();
        double part = std::cbrt(random());
        p.r = t.r + way * t.radius * part;
        p.v = t.v + way * speed * part;
        p.radius = float(t.radius);
        p.heat = 20000;
        p.born = s.t;
        p.id = s.next++;
        s.pieces.push_back(p);
    }
}

// ------------------------------------------------------------------ Tides

// Near a heavy object, the side of a body that is nearer feels a stronger pull than the other side. Inside of
// the Roche limit this difference is larger than the gravity of the body. The body then becomes longer, and
// it breaks when this has enough time. `strain` counts this time in units of the free-fall time of the body.
// The limit 5.25 follows from Sridhar & Tremaine (1992): a body on a parabola breaks if it comes nearer than
// 0.69 Roche limits. On a circular orbit it breaks at the limit itself after some turns.
void Sandbox::tides(double H) {
    for (size_t i = 0; i < s.things.size(); ++i) {
        auto &t = s.things[i];
        bool busy = false; // a collision is in progress. Then settle() decides about the result
        for (auto &c : s.touches) busy |= c.a == t.id || c.b == t.id;
        if (busy || isCompact(t)) continue;
        double strongest = 0, own = std::sqrt(kmG * t.mass / std::pow(t.radius, 3));
        int host = -1;
        for (size_t j = 0; j < s.things.size(); ++j) {
            auto &h = s.things[j];
            double limit = rocheLimit(t, h.mass);
            if (j == i || h.mass < t.mass || limit < h.radius + t.radius) continue;
            double x = std::pow(limit / glm::distance(t.r, h.r), 3);
            if (x > strongest) {
                strongest = x;
                host = int(j);
            }
        }
        // A body that is held together better breaks nearer to the host, where the passage is faster. The
        // factor makes the rule of Sridhar & Tremaine correct for all bodies. (rocheLimit() has the
        // same 2.456.)
        double faster = std::pow(2.456 * t.radius * std::cbrt(1 / t.mass) / rocheLimit(t, 1), 1.5);
        if (strongest > 1)
            t.strain += (strongest - 1) * own * H * faster;
        else
            t.strain *= std::exp(-H * own / 20); // the body becomes round again
        if (t.strain > 5.25 && host >= 0 && opt.maxPieces - int(s.pieces.size()) > 100) {
            breakApart(int(i), host);
            --i;
        }
    }
}

// Changes a thing into many pieces. They start at their places inside of the body and with its velocity and
// rotation. The gravity of the host then pulls them apart into a stream.
void Sandbox::breakApart(int i, int host) {
    Thing t = s.things[i];
    const Thing &h = s.things[host];
    bool star = isStar(t);
    int count = std::min(star ? 900 : t.minor ? 24 : 600, opt.maxPieces - int(s.pieces.size()));
    dvec3 turn = t.spin / (.4 * t.mass * t.radius * t.radius), V(0), X(0), L(0); // 0.4: constant density
    size_t first = s.pieces.size();
    double all = t.mix.iron + t.mix.rock + t.mix.water + t.mix.gas;
    for (int q = 0; q < count; ++q) {
        Piece p;
        double depth = random(); // part of the volume that is nearer to the centre
        dvec3 x = t.radius * std::cbrt(depth) * randomDirection();
        // Iron in the centre, then rock, then ice, then gas.
        double m = depth * all;
        p.stuff = star || m > all - t.mix.gas   ? Piece::Gas
                  : m < t.mix.iron              ? Piece::Iron
                  : m < t.mix.iron + t.mix.rock ? Piece::Rock
                                                : Piece::Ice;
        p.r = x;
        p.v = glm::cross(turn, x);
        p.mass = t.mass / count;
        p.radius = std::min(pieceRadius(p.mass, p.stuff), float(t.radius / std::cbrt(double(count))));
        p.heat = star ? float(t.temperature * 1.5) : float(std::max(t.heat, 0.));
        p.born = s.t;
        p.id = s.next++;
        X += x;
        V += p.v;
        s.pieces.push_back(p);
    }
    for (size_t q = first; q < s.pieces.size(); ++q) { // the centre of mass must not change
        auto &p = s.pieces[q];
        p.r -= X / double(count);
        p.v -= V / double(count);
        L += p.mass * glm::cross(p.r, p.v);
        p.r += t.r;
        p.v += t.v;
    }
    s.pieceSpin += t.spin - L;
    quiet = t.minor;
    tell(Event::Tides, h.id, t.r - h.r, 0, t.radius,
         "%s breaks apart %.4g km from %s. The tides are stronger than its own gravity", t.name.c_str(),
         glm::distance(t.r, h.r), h.name.c_str());
    quiet = 0;
    s.things.erase(s.things.begin() + i);
    std::erase_if(s.touches, [&](const Touch &c) { return c.a == t.id || c.b == t.id; });
}

// ------------------------------------------------------------------ Debris

// Pieces of a disc hit each other. Outside of the Roche limit they can stay together, and a moon grows.
// Inside of it, the tides pull them apart again, and they only bounce. Condition: Canup & Esposito (1995).
void Sandbox::discCollisions(double H) {
    struct Hit {
        double when;
        int i, j;
    };

    for (auto &D : discs) {
        // Sort along the x axis. Only neighbours in this list can touch each other ("sweep and prune").
        struct Range {
            float lo, hi, lowY, highY;
            int i;
        };

        size_t n = D.pieces.size();
        std::vector<Range> list(n);
        dvec3 centre = before.things[D.host].r;
        for (size_t q = 0; q < n; ++q) {
            int i = D.pieces[q];
            dvec3 a = before.pieces[i].r - centre, b = s.pieces[i].r - centre;
            double R = s.pieces[i].radius;
            list[q] = {float(std::min(a.x, b.x) - R), float(std::max(a.x, b.x) + R),
                       float(std::min(a.y, b.y) - R), float(std::max(a.y, b.y) + R), i};
        }
        std::sort(list.begin(), list.end(),
                  [](const Range &a, const Range &b) { return a.lo != b.lo ? a.lo < b.lo : a.i < b.i; });
        int groups = int(n + 31) / 32;
        std::vector<std::vector<Hit>> found(groups);
        parallelFor(
            groups,
            [&](int gb, int ge) {
                for (int g = gb; g < ge; ++g)
                    for (size_t q = g * size_t(32); q < std::min(n, (g + 1) * size_t(32)); ++q)
                        for (size_t w = q + 1; w < n && list[w].lo <= list[q].hi; ++w) {
                            if (list[w].lowY > list[q].highY || list[w].highY < list[q].lowY) continue;
                            int i = list[q].i, j = list[w].i;
                            // The path of i relative to j is almost a straight line in one short step.
                            dvec3 a = before.pieces[i].r - before.pieces[j].r,
                                  way = s.pieces[i].r - s.pieces[j].r - a;
                            // The distance is R at the time x. This is a quadratic equation, and the first
                            // solution is the contact.
                            double R = double(s.pieces[i].radius) + s.pieces[j].radius,
                                   L = glm::dot(way, way);
                            double p = glm::dot(a, way), c = glm::dot(a, a) - R * R, root = p * p - L * c;
                            double x = 0;
                            if (c > 0) { // they do not overlap at the start
                                if (p >= 0 || root < 0) continue;
                                x = (-p - std::sqrt(root)) / L;
                                if (x > 1) continue;
                            }
                            found[g].push_back({x, std::min(i, j), std::max(i, j)});
                        }
            },
            8);
        std::vector<Hit> hits;
        for (auto &f : found) hits.insert(hits.end(), f.begin(), f.end());
        std::sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) {
            return a.when != b.when ? a.when < b.when : a.i != b.i ? a.i < b.i : a.j < b.j;
        });
        std::vector<char> used(s.pieces.size(), 0); // each piece has only one collision in one step
        const Thing &host = s.things[D.host];
        for (auto &c : hits) {
            Piece &a = s.pieces[c.i], &b = s.pieces[c.j];
            if (used[c.i] || used[c.j] || hitBy[c.i] >= 0 || hitBy[c.j] >= 0) continue;
            double m = a.mass + b.mass, mu = a.mass * b.mass / m, R = double(a.radius) + b.radius;
            dvec3 x = a.r - b.r, u = a.v - b.v;
            dvec3 path0 = before.pieces[c.i].r - before.pieces[c.j].r, at = path0 + c.when * (x - path0);
            dvec3 normal = glm::length(at) > 0 ? glm::normalize(at) : dvec3(1, 0, 0);
            double head = glm::dot(u, normal); // negative: they come nearer
            if (head >= 0) continue;
            // The Hill radius: inside of it, the gravity of the pair is stronger than the tides of the
            // planet.
            double d = glm::distance((a.r * a.mass + b.r * b.mass) / m, host.r);
            double hill = d * std::cbrt(m / (3 * host.mass)), q = R / hill;
            double turn = std::sqrt(kmG * opt.gravity * host.mass / (d * d * d)); // speed of the orbit, rad/s
            constexpr double bounce = .1; // part of the speed that remains in the direction of the hit
            double rest = glm::dot(u, u) - head * head * (1 - bounce * bounce);
            used[c.i] = used[c.j] = 1;
            if (.5 * rest < (3 / q - 4.5 + q * q / 3) * std::pow(hill * turn, 2)) { // they stay together
                s.pieceSpin += mu * glm::cross(x, u);
                s.heat += .5 * mu * glm::dot(u, u);
                Piece &big = a.mass >= b.mass ? a : b, &small = a.mass >= b.mass ? b : a;
                double warmer = .5 * mu * glm::dot(u, u) * 1e6 / (m * 1200);
                big.heat = float(std::min(3000., std::max(a.heat, b.heat) * .98 + warmer));
                big.r = (a.mass * a.r + b.mass * b.r) / m;
                big.v = (a.mass * a.v + b.mass * b.v) / m;
                big.radius = float(std::cbrt(std::pow(a.radius, 3.) + std::pow(b.radius, 3.)));
                big.mass = m;
                small.mass = -1; // sweep() removes it
            } else {
                dvec3 push = -(1 + bounce) * mu * head * normal;
                a.v += push / a.mass;
                b.v -= push / b.mass;
                s.pieceSpin -= glm::cross(x, push); // the place of the hit is not exactly on the line now
                s.heat += .5 * mu * head * head * (1 - bounce * bounce);
            }
        }
    }
}

// Pieces that fell onto a thing become a part of it.
void Sandbox::swallowPieces() {
    for (size_t i = 0; i < hitBy.size() && i < s.pieces.size(); ++i) {
        if (hitBy[i] < 0 || s.pieces[i].mass < 0) continue;
        Piece p = s.pieces[i];
        Thing &t = s.things[hitBy[i]];
        s.pieces[i].mass = -1;
        if (p.mass == 0) continue;
        double sum = t.mass + p.mass, mu = t.mass * p.mass / sum;
        dvec3 x = p.r - t.r, u = p.v - t.v;
        double E = .5 * mu * glm::dot(u, u);
        // A large and fast piece can break a small moon. Then it becomes a thing, and beginTouch() decides.
        if (t.kind == Kind::Planet && !t.minor && p.mass > 1e-3 * t.mass && s.things.size() < 40) {
            Impact hit{t.mass, t.radius * 1000, p.mass, p.radius * 1000., glm::length(u) * 1000, .5};
            if (hit.m < hit.M && crash(hit).largest < .97 && crash(hit).type != Crash::HitAndRun) {
                s.pieces[i].mass = p.mass;
                promote(i, "Fragment");
                continue;
            }
        }
        if (t.kind == Kind::Planet && p.radius > .012 * t.radius)
            mark(t, x / glm::length(x), std::min(.5, 3. * p.radius / t.radius), s.t);
        Layers l{p.stuff == Piece::Iron ? 1. : 0., p.stuff == Piece::Rock ? 1. : 0.,
                 p.stuff == Piece::Ice ? 1. : 0., p.stuff == Piece::Gas ? 1. : 0.};
        t.mix = together(t.mix, t.mass, l, p.mass);
        t.r = (t.mass * t.r + p.mass * p.r) / sum;
        t.v = (t.mass * t.v + p.mass * p.v) / sum;
        t.spin += mu * glm::cross(x, u);
        t.mass = sum;
        s.heat += E;
        if (t.kind == Kind::Planet) t.heat = std::min(7000., t.heat + .3 * E * 1e6 / (t.mass * 1200));
        measure(t);
    }
    for (size_t i = 0; i < s.things.size(); ++i)
        if (s.things[i].kind == Kind::WhiteDwarf && s.things[i].mass > chandrasekharMass * k::Msun) {
            collapse(s.things[i].id);
            --i;
        }
}

// Changes a large piece into a thing with its own gravity.
void Sandbox::promote(size_t i, const char *name) {
    Piece &p = s.pieces[i];
    int number = 1;
    for (auto &t : s.things) number += t.name.rfind(name, 0) == 0;
    Layers l{p.stuff == Piece::Iron ? .9 : .05,
             p.stuff == Piece::Iron   ? .1
             : p.stuff == Piece::Rock ? .95
                                      : .3,
             p.stuff == Piece::Ice ? .65 : 0., 0};
    Thing t = makeThing(Kind::Planet, p.mass, l, std::string(name) + " " + std::to_string(number));
    s.pieceSpin -= t.spin;
    t.id = s.next++;
    t.r = p.r;
    t.v = p.v;
    t.heat = p.heat;
    t.minor = true;
    s.things.push_back(t);
    p.mass = -1;
}

// A moonlet that is much heavier than all other small bodies of its planet together is a new moon.
void Sandbox::nameMoons() {
    for (auto &t : s.things) {
        if (!t.minor || t.kind != Kind::Planet || t.name.rfind("Moonlet", 0) != 0) continue;
        int host = parent(&t - s.things.data());
        if (host < 0) continue;
        const Thing &planet = s.things[host];
        double others = 0;
        for (auto &o : s.things)
            if (o.minor && o.id != t.id && glm::distance(o.r, planet.r) < 30 * planet.radius)
                others += o.mass;
        for (auto &p : s.pieces)
            if (glm::distance(p.r, planet.r) < 30 * planet.radius) others += p.mass;
        if (t.mass < 3 * others) continue;
        t.minor = false;
        t.name = "New moon of " + planet.name;
        tell(Event::Moon, t.id, dvec3(0), 0, t.radius,
             "A moon grew from the debris around %s. It has %.2f times the mass of our Moon",
             planet.name.c_str(), t.mass / 7.342e22);
    }
}

// Removes what is not necessary any more, and finds new moons.
void Sandbox::sweep() {
    // A piece of a disc that is heavy enough becomes a moonlet: a thing that the accurate integrator moves.
    for (auto &D : discs)
        for (int i : D.pieces) {
            if (s.things.size() >= 40 || D.host >= int(before.things.size())) break;
            double m = s.pieces[i].mass, host = before.things[D.host].mass;
            if (m > 2e-3 * host || (m > 1e-6 * host && m > .5 * D.mass)) promote(i, "Moonlet");
        }
    nameMoons();
    // Size of the system: the largest distance between a thing and the centre of mass.
    dvec3 centre(0), speed(0);
    double mass = 0, size = 0;
    for (auto &t : s.things) {
        centre += t.mass * t.r;
        speed += t.mass * t.v;
        mass += t.mass;
    }
    if (mass > 0) {
        centre /= mass;
        speed /= mass;
    }
    for (auto &t : s.things) size = std::max({size, glm::distance(t.r, centre), 100 * t.radius});
    for (auto &p : s.pieces) {
        if (p.mass < 0 || size == 0) continue;
        dvec3 x = p.r - centre;
        double d = glm::length(x), away = glm::dot(x, p.v - speed);
        // Debris that leaves the system for ever. Gas that only shows an explosion goes earlier.
        if (away > 0 && d > (p.mass == 0 ? 12 : 60) * size) {
            s.lostMass += p.mass;
            s.lostMomentum += p.mass * p.v;
            s.pieceSpin += p.mass * glm::cross(p.r, p.v);
            p.mass = -1;
        }
    }
    std::erase_if(s.pieces, [](const Piece &p) { return p.mass < 0; });
    std::erase_if(s.blasts, [&](const Blast &b) {
        if (size == 0 || b.radius(s.t) < 40 * size) return false;
        s.lostMass += b.mass;
        s.lostMomentum += b.mass * b.v;
        return true;
    });
}
} // namespace qc
