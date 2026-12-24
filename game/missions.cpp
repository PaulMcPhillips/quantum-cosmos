// Each mission looks only at the present state of the sandbox. Thus it does not matter how the player solves
// it.
#include "missions.h"
#include "engine/core/constants.h"
#include <cstdarg>

namespace qc {
namespace {
constexpr double turn = 2 * k::pi;

// Writes a text like printf.
std::string print(const char *f, ...) {
    char b[256];
    va_list a;
    va_start(a, f);
    vsnprintf(b, sizeof b, f, a);
    va_end(a);
    return b;
}

// The orbit of a thing around its centre. false: it does not orbit anything.
bool orbitOf(const Sandbox &w, size_t i, Elements &e, Home *centre = nullptr) {
    Home h = w.home(i);
    if (h.index < 0) return false;
    auto &t = w.s.things[i];
    e = elementsFromState(kmG * w.opt.gravity * (h.mass + t.mass), t.r - h.r, t.v - h.v);
    if (centre) *centre = h;
    return true;
}

// Mission 1: an object of the player completes one turn around the star.
bool firstOrbit(const Sandbox &w, std::string &text) {
    const Thing *best = nullptr;
    for (auto &t : w.s.things) {
        const Thing *h = w.find(t.host);
        if (t.player && h && h->kind == Kind::Star && (!best || t.turned > best->turned)) best = &t;
    }
    text = best ? print("%s: %.2f of 1 turn", best->name.c_str(), std::min(1., best->turned / turn))
                : "No object of yours orbits the star.";
    return best && best->turned >= turn;
}

// Mission 2: a rocky planet completes one turn, and its nearest and farthest points are in the habitable
// zone.
bool homeForLife(const Sandbox &w, std::string &text) {
    text = "Launch a planet with 0.5 to 5 Earths.";
    for (size_t i = 0; i < w.s.things.size(); ++i) {
        auto &t = w.s.things[i];
        double m = t.mass / k::Mearth, inner, outer;
        Elements e;
        Home h;
        if (!t.player || t.kind != Kind::Planet || m < .5 || m > 5 || t.mix.gas > .02) continue;
        if (!orbitOf(w, i, e, &h) || !zoneAround(w, h, inner, outer)) continue;
        double lo = e.a * (1 - e.e), hi = e.a * (1 + e.e);
        bool inside = lo > inner && hi < outer;
        text = print("%s: orbit %.2f to %.2f au, zone %.2f to %.2f au, %.2f of 1 turn", t.name.c_str(),
                     lo / k::au_km, hi / k::au_km, inner / k::au_km, outer / k::au_km,
                     inside ? std::min(1., t.turned / turn) : 0);
        if (inside && t.turned >= turn) return true;
    }
    return false;
}

// Mission 3: an object of the player completes three turns around the giant planet, not around the star and
// not around a planet that the player launched.
bool moonOfGiant(const Sandbox &w, std::string &text) {
    text = "No object of yours orbits the giant.";
    for (auto &t : w.s.things) {
        const Thing *h = w.find(t.host);
        if (!t.player || !h || h->kind != Kind::Planet || h->player) continue;
        text = print("%s: %.1f of 3 turns around %s", t.name.c_str(), std::min(3., t.turned / turn),
                     h->name.c_str());
        if (t.turned >= 3 * turn) return true;
    }
    return false;
}

// Mission 4: two stars of the player complete five turns around each other.
bool twoSuns(const Sandbox &w, std::string &text) {
    int stars = 0;
    double most = 0;
    for (auto &t : w.s.things) {
        if (!t.player || t.kind != Kind::Star || t.mass < .3 * k::Msun) continue;
        ++stars;
        const Thing *h = w.find(t.host);
        if (h && h->player && h->kind == Kind::Star) most = std::max(most, t.turned / turn);
    }
    text = stars < 2 ? print("%d of 2 stars", stars) : print("%.1f of 5 turns", std::min(5., most));
    return most >= 5;
}

// Mission 5: a planet completes five turns around the common centre of mass of two stars. For such an orbit,
// "home" gives a centre with two members.
bool planetWithTwoSuns(const Sandbox &w, std::string &text) {
    text = "No planet of yours orbits both stars.";
    for (size_t i = 0; i < w.s.things.size(); ++i) {
        auto &t = w.s.things[i];
        if (!t.player || t.kind != Kind::Planet || t.mass < .01 * k::Mearth) continue;
        Home h = w.home(i);
        if (h.members < 2 || w.s.things[h.index].kind != Kind::Star) continue;
        text = print("%s: %.1f of 5 turns", t.name.c_str(), std::min(5., t.turned / turn));
        if (t.turned >= 5 * turn) return true;
    }
    return false;
}

// Mission 6: an object hits the Moon. "gap" is the distance between the launch place and the nearest object,
// thus a launch directly next to the Moon does not count. A heavy object can destroy the Moon. Thus the rule
// uses the list of the hits, and the Moon can be gone.
bool bullseye(const Sandbox &w, std::string &text) {
    double best = 0;
    bool there = false; // the Moon still exists
    for (auto &q : w.s.strikes)
        if (q.target == "Moon") best = q.gap;
    for (auto &t : w.s.things) there |= t.name == "Moon" && !t.player;
    text = best > 0 ? print("Hit from %.0f km", best)
           : there  ? "No hit"
                    : "The Moon broke before the hit. Use Undo or Restart.";
    return best >= 2e5;
}

// Mission 7: no object hits the planet for 20 days, also not a large piece of the broken asteroid.
bool defence(const Sandbox &w, std::string &text) {
    const Thing *home = nullptr, *intruder = nullptr;
    for (auto &t : w.s.things) {
        if (t.name == "Home planet" && !t.player) home = &t;
        if (t.name == "Intruder" && !t.player) intruder = &t;
    }
    double days = w.s.t / k::day;
    if (!home || home->hits > 0) {
        text = "An object hit the planet. Use Undo or Restart.";
        return false;
    }
    text = print("Day %.1f of 20. The planet has no impact.%s", std::min(days, 20.),
                 intruder ? "" : " The asteroid is broken.");
    return days >= 20;
}

// Mission 8: an object starts with a negative energy (it is bound to the star) and has a positive energy
// later. Only the gravity of the moving planet can give it this energy.
bool slingshot(const Sandbox &w, std::string &text) {
    text = "Launch a small object that is slower than the escape speed of the system.";
    for (auto &t : w.s.things) {
        if (!t.player || t.bornEnergy >= 0 || t.mass > 1e-3 * k::Mjup) continue;
        // Speed (km/s) that is missing until the escape, or that remains far away
        double e = w.bond(t.r, t.v, t.id), v = std::sqrt(2 * std::abs(e));
        bool free = true; // it is not near to a planet any more
        for (auto &o : w.s.things)
            if (o.id != t.id && o.kind == Kind::Planet) free &= glm::distance(o.r, t.r) > 200 * o.radius;
        if (e > 0 && free) {
            text = print("%s leaves the system for ever with %.1f km/s", t.name.c_str(), v);
            return true;
        }
        text = print("%s is still bound to the star", t.name.c_str());
    }
    return false;
}

// Mission 9: count the pieces with a closed orbit that does not touch the planet and stays near to it.
bool rings(const Sandbox &w, std::string &text) {
    const Thing *p = nullptr;
    for (auto &t : w.s.things)
        if (t.name == "Giant planet" && !t.player) p = &t;
    int n = 0;
    for (auto &q : w.s.pieces) {
        if (!p || q.mass <= 0) break;
        Elements e;
        dvec3 r = q.r - p->r, v = q.v - p->v;
        if (.5 * glm::dot(v, v) >= kmG * w.opt.gravity * p->mass / glm::length(r)) continue;
        e = elementsFromState(kmG * w.opt.gravity * p->mass, r, v);
        n += e.a * (1 - e.e) > p->radius && e.a * (1 + e.e) < 6 * p->radius;
    }
    text = print("%d of 300 pieces in the ring", std::min(n, 300));
    return n >= 300;
}

// Mission 10: a new moon grew from debris. Until then, the text shows the mass of the debris.
bool birthOfMoon(const Sandbox &w, std::string &text) {
    double debris = 0;
    for (auto &t : w.s.things) {
        if (!t.player && t.name.rfind("New moon", 0) == 0) {
            text = print("A new moon with %.2f times the mass of our Moon", t.mass / 7.342e22);
            return true;
        }
        if (t.minor) debris += t.mass;
    }
    for (auto &p : w.s.pieces) debris += p.mass;
    text = debris > 0 ? print("Debris: %.2f times the mass of our Moon", debris / 7.342e22)
                      : "The planet has no debris around it.";
    return false;
}

// Mission 11: the brown dwarf is now a star. The change of the type is a rule of the sandbox (78.6 Jupiters).
// The new star keeps the name of the heavier object. This can also be a brown dwarf of the player. But a star
// that the player launched does not count: its first type is "star".
bool lightAStar(const Sandbox &w, std::string &text) {
    double heaviest = 0, born = 0;
    bool waits = false; // the brown dwarf from the start is still there
    for (auto &t : w.s.things) {
        if (t.kind == Kind::Star && t.origin != Kind::Star) born = std::max(born, t.mass / k::Mjup);
        if (t.kind != Kind::BrownDwarf) continue;
        heaviest = std::max(heaviest, t.mass / k::Mjup);
        waits |= !t.player;
    }
    bool done = born > 0 && !waits;
    text = done           ? print("A star with %.1f Jupiters", born)
           : heaviest > 0 ? print("%.1f of 78.6 Jupiters", heaviest)
                          : "The brown dwarf is gone. Use Undo or Restart.";
    return done;
}

// Mission 12: a white dwarf became too heavy and exploded. Only such an explosion has more than 1.5e44 J in
// the log, see Sandbox::collapse(). The explosion of a normal star does not count.
bool supernova(const Sandbox &w, std::string &text) {
    double heaviest = 0;
    bool waits = false; // the white dwarf from the start is still there
    for (auto &t : w.s.things) {
        if (t.kind != Kind::WhiteDwarf) continue;
        heaviest = std::max(heaviest, t.mass / k::Msun);
        waits |= !t.player;
    }
    for (auto &e : w.s.events)
        if (e.type == Event::Nova && e.energy > 1.5e44 && !waits) {
            text = "The white dwarf exploded.";
            return true;
        }
    text = heaviest > 0 ? print("%.2f of 1.44 Suns", heaviest) : "There is no white dwarf. Use Undo.";
    return false;
}

// Mission 13: five planets orbit a star at the same time, and each one completed three turns.
bool family(const Sandbox &w, std::string &text) {
    int n = 0, all = 0;
    for (auto &t : w.s.things) {
        const Thing *h = w.find(t.host);
        if (!t.player || t.kind != Kind::Planet || t.mass < .05 * k::Mearth || !h || h->kind != Kind::Star)
            continue;
        ++all;
        n += t.turned >= 3 * turn;
    }
    text = print("%d planets, %d of 5 with 3 complete turns", all, std::min(n, 5));
    return n >= 5;
}

// ------------------------------------------------------------------ The start systems of the missions
constexpr Layers rocky{.325, .6745, .0005, 0};

// A planet like Saturn, but without rings.
void lonelyGiant(Sandbox &w) {
    w.add(makeThing(Kind::Planet, 5.683e26, {.04, .08, .08, .8}, "Giant planet"));
}

// The Earth before the collision that made the Moon. It has 89 % of its present mass.
void youngEarth(Sandbox &w) { w.add(makeThing(Kind::Planet, .887 * k::Mearth, rocky, "Young Earth")); }

// A planet and an asteroid that will hit it.
void asteroidComes(Sandbox &w) {
    w.add(makeThing(Kind::Planet, k::Mearth, rocky, "Home planet"));
    // An asteroid with a diameter of 800 km. It hits the planet after 12 days.
    Thing a = makeThing(Kind::Planet, 4 * k::pi / 3 * std::pow(400., 3) * 3e12, {.1, .9, 0, 0}, "Intruder");
    double d = 1.2e7, M = w.s.things[0].mass + a.mass, far = 11.5, v = std::sqrt(far * far + 2 * kmG * M / d);
    const double length = std::sqrt(.82 * .82 + .57 * .57 + .05 * .05);
    const Thing earth = w.s.things[0];
    a.r = earth.r + dvec3(-.82, .57, .05) * (d / length);
    a.v = earth.v + (dvec3(.82, -.57, -.05) * (v / length) + dvec3(.003, .003, 0));
    w.add(a);
}

// A brown dwarf that is a little too light to be a star.
void brownDwarf(Sandbox &w) { w.add(makeThing(Kind::BrownDwarf, 66 * k::Mjup, {0, 0, 0, 1}, "Brown dwarf")); }

// A white dwarf that is only a little lighter than the Chandrasekhar limit.
void heavyWhiteDwarf(Sandbox &w) {
    w.add(makeThing(Kind::WhiteDwarf, 1.1 * k::Msun, {0, .3, .7, 0}, "White dwarf"));
}
} // namespace

// The list of all missions: name, task, hint, start system, launches for three stars, and the rule.
const std::vector<Mission> &missions() {
    static const std::vector<Mission> list{
        {"First orbit", "Launch an object that goes around the star one time.",
         "Click without a pull of the mouse: the program then uses the speed of a circular orbit.",
         "One star", 1, firstOrbit},
        {"A home for life",
         "Launch a planet with 0.5 to 5 Earths. Its complete orbit must be in the habitable "
         "zone. There, water is liquid.",
         "Switch on \"Radiation\". The green ring shows the habitable zone.", "One star", 1, homeForLife},
        {"A moon for the giant", "Launch an object that goes around the giant planet 3 times.",
         "Click the giant two times: the camera follows it, and the launch plane goes through it. Then zoom "
         "in "
         "and launch inside of the yellow Hill circle (button \"Gravity\").",
         "A star and a giant", 1, moonOfGiant},
        {"Two suns", "Launch two stars with at least 0.3 Suns. They must go around each other 5 times.",
         "Launch the first star without speed. Launch the second one with a click beside it.", "Empty space",
         2, twoSuns},
        {"Planet with two suns", "Launch a planet that goes around both stars 5 times.",
         "The orbit must be at least 3 times larger than the orbit of the stars. Otherwise it is not stable.",
         "Two stars", 1, planetWithTwoSuns},
        {"Bullseye",
         "Hit the Moon. The object must start at least 200 000 km away from the Moon and the "
         "Earth.",
         "The blue line is the forecast. The text at its end tells what the object will hit.",
         "Earth and Moon", 1, bullseye},
        {"Planet defence",
         "An asteroid will hit the planet in 12 days. Prevent this. The planet must have no "
         "impact for 20 days.",
         "Hit the asteroid from the side, or launch something heavy that pulls it to a different path.",
         "An asteroid comes", 1, defence},
        {"Slingshot",
         "Launch an object that is slower than the escape speed. A passage of the giant planet "
         "must throw it out of the system.",
         "Put the object into the way of the planet, almost without speed. It must pass near, but not hit.",
         "A star and a giant", 1, slingshot},
        {"Lord of the rings", "Give the giant planet a ring with 300 pieces.",
         "Tides break a moon that is nearer than the Roche limit. Switch on \"Gravity\" to see this limit as "
         "a "
         "red circle. Or launch a \"Ring of debris\".",
         "A giant without rings", 1, rings},
        {"Birth of a moon", "Hit the young Earth with a planet so that a moon grows from the debris.",
         "A planet with the mass of Mars (0.13 Earths), slow, at an angle of 45 degrees. Then wait some "
         "weeks.",
         "The young Earth", 1, birthOfMoon},
        {"Light a star", "Make the brown dwarf so heavy that fusion starts. You must not launch a star.",
         "The limit is 78.6 Jupiters. A gas giant or a second brown dwarf must hit it.", "A brown dwarf", 1,
         lightAStar},
        {"Supernova", "Make the white dwarf heavier than 1.44 Suns.",
         "Two white dwarfs become one if they collide.", "A heavy white dwarf", 1, supernova},
        {"A family of planets",
         "Give the star 5 planets. All of them must complete 3 turns at the same time.",
         "Leave enough space between the orbits. Heavy planets disturb each other.", "One star", 5, family}};
    return list;
}

void addMissionSystems() {
    constexpr double day = k::day;
    addSetups(
        {{Setup::Hidden, "A giant without rings", "It has the mass of Saturn.", 7200, 6e5, "Giant planet",
          lonelyGiant},
         {Setup::Hidden, "The young Earth", "It has no moon.", .7 * day, 1.6e5, "Young Earth", youngEarth},
         {Setup::Hidden, "An asteroid comes", "It has a diameter of 800 km.", .8 * day, 4.6e7, "Home planet",
          asteroidComes},
         {Setup::Hidden, "A brown dwarf", "It has the mass of 66 Jupiters.", 7200, 6e6, "Brown dwarf",
          brownDwarf},
         {Setup::Hidden, "A heavy white dwarf", "It has the mass of 1.1 Suns.", 30, 4e5, "White dwarf",
          heavyWhiteDwarf}});
}

int starsFor(const Mission &m, int launches) {
    return launches <= m.par ? 3 : launches <= 2 * m.par + 1 ? 2 : 1;
}
} // namespace qc
