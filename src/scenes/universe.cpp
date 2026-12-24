// The universe scene: planets, moons, asteroids, comets, 109 000 real stars and the Milky Way.
// All positions are double precision, in kilometres, relative to the centre of mass of the solar system.
#include "draw.h"
#include "planet.h"
#include "plates.h"
#include <algorithm>

namespace qc {
// One continuous scene from the surface of a moon to the full galaxy. Near the Sun, the clock is a
// calendar. Farther away than 120 pc, the clock counts millions of years. The third clock is for the plate
// tectonics of one planet. While it runs, the calendar stands still.
class UniverseScene : public Scene {
    // What the camera looks at: the type of object and its number in the list of this type.
    enum Kind { KBody, KMoon, KComet, KAsteroid, KStar, KGalaxy };

    struct Focus {
        Kind kind = KBody;
        int index = 3;
    };

public:
    PlanetPainter planet;
    Shader sun{"planet.vert", "sun.frag"}, astS{"asteroids.vert", "stars.frag"},
        galS{"galaxy.vert", "stars.frag"};
    StarField sky; // the real stars and the glow of the Milky Way
    // Buffers on the GPU: asteroids and the sample stars of the galaxy model.
    Mesh astM{48, {{4, 0}, {4, 16}, {4, 32}}, 0}, galM{48, {{4, 0}, {4, 16}, {4, 32}}, 0};
    GLuint vao = 0;
    // The first `known` bodies come from the JPL file. The objects of the user are after them.
    std::vector<Body> bodies;
    int known = 0;
    std::vector<CustomBody> custom;
    std::vector<Moon> moons;
    std::vector<SmallBody> asteroids, comets;
    std::vector<StarName> names;
    Ephemeris eph;
    // The state at the present date: places, speeds, collisions and masses. locate() fills these lists.
    std::vector<dvec3> R, V, moonPos;
    std::vector<int> host;         // -1, or the number of the body that swallowed this body
    std::vector<double> gms;       // G x mass with all swallowed bodies, km^3/s^2. 0: the body is gone
    std::vector<std::string> past; // the collisions from before the last start of the calculation, as text
    GravityOptions grav;
    double sunMass = 1;
    // What the player wants to change. update() does it when the state at the present date is ready.
    bool newLaws = false;
    int toRemove = -1; // number in the list `custom`
    // The values that the running calculation uses
    double usedSunMass = 1, usedScale = 1;
    double usedGm = k::gmSun_km; // G x mass of the Sun for the comets and the asteroids
    GalaxyModel gal;
    // jd = Julian date. gyr = time in the galaxy, in thousands of millions of years.
    // lo and hi limit the calendar to the years 1800 to 2200.
    // The calendar starts at 14 h Universal Time, because the Sun is then above the Atlantic Ocean. Thus the
    // first view shows Africa, Europe and the city lights of Asia.
    static constexpr double firstDate = k::epoch + 14 / 24.;
    double jd = firstDate, gyr = 0, lo = 2378496.5, hi = 2524593.5;

    // The three clocks: calendar (days per second), plates and galaxy (million years per second)
    enum Clock { Calendar, Geology, Galaxy };

    int clock = Calendar;
    double rates[3] = {.02, 5, 5};
    Tectonics tect{app};
    bool deep = false, showAst = true, showComets = true, showGalaxy = true, starNames = false,
         ready_ = false, late = false;
    Focus focus;
    // The difference between the old and the new target. It becomes smaller, thus the camera glides.
    dvec3 shift{0};
    double glide = 5; // how fast it becomes smaller, 1/s
    double starBright = 1, galBright = 1, arms = 1, sizeBoost = 1, fillLight = 0;
    bool showClouds = true;
    LightMeter eye;
    char search[64] = "";
    char dateText[32] = "2027-08-02";
    const char *dateNote = ""; // the reason why the last typed date was not used
    dvec3 sunG{-8.178, 0, .0208};
    using Scene::Scene;

    const char *name() const override { return "Universe"; }

    const char *scale() const override { return "10\u2076 - 10\u00b2\u00b9 m"; }

    const char *info() const override {
        if (clock == Geology)
            return tect.earth()
                       ? "Plate tectonics. Past: the published model of M\u00fcller and others (2022). "
                         "Future: a calculation of the forces on each plate."
                       : "Plate tectonics on a different planet: a calculation of the forces on each "
                         "plate.";
        return deep ? "The Milky Way: a model with the measured rotation, bar, spiral arms and dust. Each "
                      "star moves on its own orbit in the gravity field."
                    : "The solar system. Start positions are from NASA JPL. An N-body calculation with "
                      "general relativity gives the motion for 400 years.";
    }

    int zoomIn() const override { return SceneLife; }

    // Loads all data, starts the N-body threads and makes the GPU buffers.
    void start() override {
        sky.load();
        names = loadStarNames(findPath("data"));
        std::erase_if(names, [&](const StarName &n) { // the file of the stars can be missing
            return n.index < 0 || n.index >= int(sky.stars.size());
        });
        realSystem();
        glCreateVertexArrays(1, &vao);
        buildGalaxy();
        rate = rates[Calendar];
        cam.maxDist = 45000 * k::pc_km;
        cam.pitch = .22;
        moonPos.resize(moons.size());
        tect.ready(); // starts to read the plate data in the background
        setFocus({KBody, 3}, true);
        cam.setDist(26000);
        if (!app.focus.empty()) focusByName(app.focus, true);
    }

    // The button "Restart" of the time bar. The geological clock goes back to its own start.
    void restart() override {
        if (clock == Geology) {
            if (tect.earth())
                tect.moment(5);
            else
                tect.time = 0;
            return;
        }
        backToReality();
    }

    // Goes back to the real solar system on 1 January 2025.
    void backToReality() {
        tect.close();
        tect.still = false;
        jd = firstDate;
        gyr = 0;
        realSystem();
        setFocus({KBody, 3}, true);
    }

    // ---- The N-body calculation. The player can change the solar system at each date: new objects, other
    // masses, other laws. The calculation then starts again from the state at this date.

    // Reads the real solar system and starts the calculation.
    void realSystem() {
        const std::string d = findPath("data");
        bodies = loadPlanets(d, true);
        if (bodies.size() < 10) {
            printf("The data folder is not complete. Run: python tools/fetch_data.py\n");
            bodies = {{"Sun", k::gmSun_km, {0, 0, 0}, {0, 0, 0}, 695700},
                      {"Mercury", 22031.9, {5.8e7, 0, 0}, {0, 47, 0}, 2440},
                      {"Venus", 324858, {1.08e8, 0, 0}, {0, 35, 0}, 6052},
                      {"Earth", 398600, {1.496e8, 0, 0}, {0, 29.8, 0}, 6378}};
        }
        known = int(bodies.size());
        moons = loadMoons(d, bodies);
        std::erase_if(moons, [&](const Moon &m) {
            return std::none_of(bodies.begin(), bodies.end(),
                                [&](const Body &b) { return b.name == m.parent; });
        });
        comets = loadComets(d);
        asteroids = loadAsteroids(d);
        showAsteroids();
        custom.clear();
        host.clear();
        past.clear();
        grav = {};
        newLaws = false;
        toRemove = -1;
        sunMass = usedSunMass = usedScale = 1;
        usedGm = bodies[0].gm;
        launch(0); // the data are valid for the epoch, 1 January 2025 at 0 h
        // The first hours are ready after some milliseconds. Wait for them, thus the first picture is
        // correct.
        for (int i = 0; late && i < 500; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            locate();
        }
    }

    // The present date in seconds, as the N-body calculation counts them.
    double time() const { return (jd - k::epoch) * k::day; }

    // Starts the N-body threads from the states in `bodies` and from the collisions in `host`.
    void launch(double t) {
        eph.start(bodies, t, (lo - k::epoch) * k::day, (hi - k::epoch) * k::day, grav, host);
        locate();
    }

    // Reads the state at the present date.
    void locate() {
        const double t = time();
        late = !eph.sample(t, R, V);
        host.resize(R.size());
        gms.resize(R.size());
        for (int i = 0; i < int(R.size()); ++i) {
            host[i] = eph.mergedInto(i, t);
            gms[i] = eph.gm(i, t);
        }
    }

    // The dates that the clock can show. If two objects are very near to each other, the calculation needs
    // very short steps. It then ends before the year 2200, because the memory is not unlimited.
    double dateMin() const { return std::max(lo, k::epoch + eph.firstTime() / k::day); }

    double dateMax() const { return std::min(hi, k::epoch + eph.lastTime() / k::day); }

    // The body with the mass of the Sun: the Sun, or an object that swallowed it.
    int centre() const { return host[0] < 0 ? 0 : host[0]; }

    // Carries out what the player wants to change. The state at the present date is ready.
    void changeSystem() {
        locate();
        for (auto &c : eph.collisions(time())) past.push_back(story(c));
        for (size_t i = 0; i < bodies.size(); ++i) {
            bodies[i].r = R[i];
            bodies[i].v = V[i];
            bodies[i].gm = gms[i];
        }
        if (toRemove >= 0 && toRemove < int(custom.size())) {
            int i = known + toRemove;
            if (host[0] == i) { // this object swallowed the Sun. Without it, there is no solar system
                backToReality();
                return;
            }
            if (focus.kind == KBody && focus.index == i) setFocus({KBody, centre()});
            erase(i, host[i] < 0 ? centre() : host[i]);
        }
        toRemove = -1;
        // An own object that is gone does not come back. Take it out of all lists.
        for (int i = int(bodies.size()) - 1; i >= known; --i)
            if (host[i] >= 0) erase(i, host[i]);

        bodies[centre()].gm *= sunMass / usedSunMass;
        usedSunMass = sunMass;
        const bool isNew = app.toUniverse.has_value();
        if (isNew) addCustom(*app.toUniverse);
        app.toUniverse.reset();
        newLaws = false;

        // The comets, the asteroids and the moons are not in the N-body calculation. They move on two-body
        // orbits, which now also change. The mass of one planet more or less in the Sun is not important.
        const double gm = bodies[centre()].gm * grav.gScale, ratio = gm / usedGm;
        if (std::abs(ratio - 1) > 1e-4) {
            const double mu = realSunMu * gm / k::gmSun_km;
            for (auto &c : comets) c.changeGravity(jd, mu);
            parallelFor(int(asteroids.size()), [&](int a, int b) {
                for (int i = a; i < b; ++i) asteroids[i].changeGravity(jd, mu);
            });
            showAsteroids();
            usedGm = gm;
        }
        if (grav.gScale != usedScale)
            for (auto &m : moons) m.changeGravity(jd, grav.gScale / usedScale);
        usedScale = grav.gScale;

        launch(time());
        if (isNew) setFocus({KBody, int(bodies.size()) - 1});
    }

    // Takes an own object out of all lists. The bodies that it swallowed before then belong to `heir`.
    void erase(int i, int heir) {
        for (int &h : host)
            if (h == i) h = heir;
        bodies.erase(bodies.begin() + i);
        host.erase(host.begin() + i);
        R.erase(R.begin() + i);
        V.erase(V.begin() + i);
        gms.erase(gms.begin() + i);
        custom.erase(custom.begin() + (i - known));
        for (int &h : host) // the numbers after i become smaller by one
            if (h > i) --h;
        if (focus.kind == KBody && focus.index > i) --focus.index;
    }

    // Puts an object from the Forge on a circular orbit around the Sun. The speed is v = sqrt(GM / r).
    void addCustom(const CustomBody &c) {
        Body b;
        b.name = c.name;
        b.gm = c.massKg * k::G * 1e-9;
        b.radius = c.radiusKm;
        const int sun = centre();
        const double r = c.au * k::au_km;
        // Look for a free place on this orbit. The golden angle (2.4 radians) never gives the same place
        // again.
        double a = 1.1;
        for (int n = 0; n < 50; ++n, a += 2.39996) {
            b.r = bodies[sun].r + dvec3(cos(a), sin(a), .02) * r;
            bool free = true;
            for (int i = 0; i < int(bodies.size()); ++i)
                if (host[i] < 0 && i != sun)
                    free &= glm::distance(b.r, bodies[i].r) > .15 * r + b.radius + bodies[i].radius;
            if (free) break;
        }
        b.v =
            bodies[sun].v + dvec3(-sin(a), cos(a), 0) * std::sqrt(grav.gScale * (bodies[sun].gm + b.gm) / r);
        bodies.push_back(b);
        host.push_back(-1);
        custom.push_back(c);
    }

    // "the Sun", but "Mars"
    static std::string the(const std::string &n) {
        return n == "Sun" || n == "Earth" || n == "Moon" ? "the " + n : n;
    }

    // One collision as text for the menu.
    std::string story(const Ephemeris::Collision &c) const {
        int y, m, d, h, mi, s;
        calendarDate(k::epoch + c.t / k::day, y, m, d, h, mi, s);
        std::string who = the(bodies[c.body].name);
        who[0] = char(toupper(who[0]));
        char date[32];
        snprintf(date, sizeof date, "%04d-%02d-%02d: ", y, m, d);
        return date + who + " fell into " + the(bodies[c.into].name) + ".";
    }

    // Sends the orbits of the asteroids to the graphics card. The shader then calculates all places.
    void showAsteroids() {
        std::vector<vec4> a;
        a.reserve(asteroids.size() * 3);
        for (auto &s : asteroids) {
            double n = std::sqrt(s.mu / std::pow(std::abs(s.a), 3)), M = n * (k::epoch - s.tp);
            if (s.a > 0) M = std::remainder(M, 2 * k::pi); // only an ellipse has a period
            int c = s.cls == "MBA" || s.cls == "IMB" || s.cls == "OMB" ? 0
                    : s.cls == "TJN"                                   ? 2
                    : s.a > 5.5                                        ? 3
                    : s.q < 1.7                                        ? 1
                                                                       : 0;
            a.push_back(vec4(vec3(s.axisP), s.a));
            a.push_back(vec4(vec3(s.axisQ), s.e));
            a.push_back({float(M), float(n), float(s.H), float(c)});
        }
        astM.upload(a.data(), a.size() / 3, false);
    }

    // ---- The objects of the player and the real bodies
    // The name for the tables with the data of the real bodies: maps, text, plates. An own object can have
    // the name "Mars", but it must not get the maps and the moons of Mars.
    std::string key(int body) const { return body < known ? bodies[body].name : "own: " + bodies[body].name; }

    std::string key(Focus f) const { return f.kind == KBody ? key(f.index) : focusName(f); }

    // The own object with this body number, or null.
    const CustomBody *own(int body) const { return body >= known ? &custom[body - known] : nullptr; }

    // A moon is gone if its planet is gone, or if it left its planet. Far outside of the Hill sphere, the
    // gravity of the Sun is stronger than the gravity of the planet. The two-body orbit is then not correct.
    bool moonExists(int m) const {
        const int p = bodyIndex(moons[m].parent);
        if (host[p] >= 0) return false;
        if (!moons[m].escapes()) return true;
        const double hill = glm::distance(R[p], R[centre()]) * std::cbrt(gms[p] / (3 * gms[centre()]));
        return glm::length(moons[m].position(jd)) < 3 * hill;
    }

    // A star in the sky of a body
    struct Lamp {
        dvec3 to{1, 0, 0};                          // from the body to the star, km
        double radius = 695700, temperature = 5772; // km, K
        double light = 0;                           // 1 = as the Earth gets from the Sun
    };

    // The two brightest stars in the sky of this place, and the light of all stars. Usually the Sun is the
    // only star, but the player can add stars with the Forge.
    struct Sky {
        Lamp first, second;
        double light = 0;
    };

    Sky skyAt(dvec3 p) const {
        Sky s;
        auto add = [&](dvec3 star, double radius, double temperature, double suns) {
            dvec3 to = star - p;
            double d = glm::length(to);
            if (d < radius * 1.01) return; // the star does not light itself
            Lamp l{to, radius, temperature, suns * std::pow(k::au_km / d, 2)};
            s.light += l.light;
            if (l.light > s.first.light) std::swap(l, s.first);
            if (l.light > s.second.light) s.second = l;
        };
        if (host[0] < 0) add(R[0], 695700, 5772, 1);
        for (int i = known; i < int(bodies.size()); ++i)
            if (const CustomBody &c = *own(i); c.shines() && host[i] < 0)
                add(R[i], c.radiusKm, c.temperature, c.luminosity / k::Lsun);
        return s;
    }

    void buildGalaxy() { // 420 000 sample stars. Tables give the orbit rates for each radius.
        const int T = 1024;
        std::vector<dvec3> rates(T);
        parallelFor(
            T,
            [&](int a, int b) {
                for (int i = a; i < b; ++i) {
                    double r = .05 + i * 18. / T;
                    rates[i] = {gal.omega(r), gal.kappa(r), gal.nu(r)};
                }
            },
            32);
        Rng g{99};
        std::vector<vec4> d;
        const int N = 420000;
        d.reserve(N * 3);
        for (int i = 0; i < N; ++i) {
            double u = g.uniform(),
                   type = u < .62    ? 0
                          : u < .80  ? 1
                          : u < .815 ? 2
                                     : 3,
                   r, amp, z, T_, L; // 0 old disc, 1 young stars, 2 hydrogen clouds, 3 bar and bulge
            if (type < 2.5) {
                double Rd = type < .5 ? 2.6 : 3.4;
                do r = -Rd * std::log((1 - g.uniform()) * (1 - g.uniform()));
                while (r > 16 || r < .3 || (type > .5 && r < 2.6));
                double sr = type < .5 ? 35 * std::exp(-(r - 8.178) / 7) : 10;
                dvec3 q = rates[std::clamp(int((r - .05) / 18 * T), 0, T - 1)];
                amp = std::min(.3 * r, sr * 1.02271 / q.y * std::sqrt(-2 * std::log(1 - g.uniform())));
                z = type < .5 ? (g.uniform() < .12 ? .9 : .3) * -std::log(1 - g.uniform())
                              : .06 * std::abs(g.normal());
                T_ = type < .5 ? 3400 + 2600 * g.uniform() : 8000 + 22000 * std::pow(g.uniform(), 2);
                L = std::pow(1 - g.uniform() * .985, -.8) * (type < .5 ? .5 : 1.3);
            } else {
                r = .05 + 2.6 * std::pow(g.uniform(), 1.6);
                amp = .15 * r * g.uniform();
                z = .45 * std::exp(-r / 3) * std::abs(g.normal());
                T_ = 3300 + 1700 * g.uniform();
                L = std::pow(1 - g.uniform() * .985, -.8) * .5;
            }
            dvec3 q = rates[std::clamp(int((r - .05) / 18 * T), 0, T - 1)];
            d.push_back(vec4(r, amp, g.range(0, 2 * k::pi), g.range(0, 2 * k::pi)));
            d.push_back(vec4(q, z));
            d.push_back(vec4(g.range(0, 2 * k::pi), L, T_, type));
        }
        galM.upload(d.data(), d.size() / 3, false);
    }

    // ---- time
    double now() const override { return deep ? gyr * 1000 : clock == Geology ? tect.time : jd; }

    double tMin() const override { return deep ? -1000 : clock == Geology ? tect.tMin() : dateMin(); }

    double tMax() const override { return deep ? 1000 : clock == Geology ? tect.tMax() : dateMax(); }

    // Selects the clock that fits the view. Each clock keeps its own speed.
    void selectClock() {
        int c = deep ? Galaxy : tect.on ? Geology : Calendar;
        if (c == clock) return;
        rates[clock] = rate;
        rate = rates[c];
        clock = c;
    }

    // For the command line: 0 to 14 = a key moment in the history of the Earth. Other numbers start the
    // plates of the planet in the focus.
    void choose(int number) override {
        bool history = number < tect.moments();
        if (history) setFocus({KBody, 3}, true);
        std::string nm = key(focus);
        if (focus.kind != KBody || !tect.hasPanel(nm)) return;
        tect.open(nm, rotationOf(infoFor(nm), -1));
        if (history) tect.moment(number);
        selectClock();
        turnCamera();
    }

    // Turns the camera to the place that the plate tectonics part wants to show.
    void turnCamera() {
        if (!tect.lookAt) return;
        vec3 d = tect.axes * *tect.lookAt;
        cam.yaw = std::atan2(d.y, d.x);
        cam.pitch = std::asin(std::clamp(d.z, -1.f, 1.f)) * .85;
        tect.lookAt.reset();
    }

    // Goes to a time. The N-body threads already have the positions, thus this is immediate.
    void seek(double t) override {
        if (deep)
            gyr = t / 1000;
        else if (clock == Geology)
            tect.time = std::clamp(t, tect.tMin(), tect.tMax());
        else
            jd = std::clamp(t, dateMin(), dateMax());
    }

    // The clock at the bottom left.
    std::string timeText(double t) const override {
        char b[64];
        if (deep) {
            snprintf(b, 64, "%+.2f million years", t);
            return b;
        }
        if (clock == Geology) return tect.timeText(t);
        int y, m, d, h, mi, s;
        calendarDate(t, y, m, d, h, mi, s);
        snprintf(b, 64, "%04d-%02d-%02d  %02d:%02d:%02d", y, m, d, h, mi, s);
        return b;
    }

    // The speed of time in units that are easy to read.
    std::string rateText() const override {
        if (clock != Calendar) return number(rate) + " million years per second";
        double s = rate * 86400;
        char b[64];
        if (s < 100)
            snprintf(b, 64, "%.1f seconds per second", s);
        else if (s < 7200)
            snprintf(b, 64, "%.1f minutes per second", s / 60);
        else if (s < 172800)
            snprintf(b, 64, "%.1f hours per second", s / 3600);
        else if (rate < 700)
            snprintf(b, 64, "%.1f days per second", rate);
        else
            snprintf(b, 64, "%.1f years per second", rate / 365.25);
        return b;
    }

    double rateMin() const override { return clock == Calendar ? 1 / 86400. : .1; }

    double rateMax() const override { return clock == Calendar ? 3652.5 : clock == Geology ? 100 : 500; }

    bool busy() const override {
        return late || newLaws || toRemove >= 0 || app.toUniverse || tect.reading() ||
               (clock == Geology && tect.late());
    }

    bool hasPlates() const override { return true; }

    // ---- focus
    // Position of a body. The JPL file gives the common centre of mass of Pluto and Charon.
    // Charon is heavy, thus Pluto itself is on the other side of this point.
    dvec3 bodyPos(int i) const {
        if (i < int(R.size())) {
            dvec3 p = R[i];
            if (bodies[i].name == "Pluto")
                for (auto &m : moons)
                    if (m.name == "Charon") p -= m.position(jd) * (106.1 / 975.5);
            return p;
        }
        return dvec3(0);
    }

    // Finds a real body by its name. Unknown names give the Sun.
    int bodyIndex(const std::string &n) const {
        for (int i = 0; i < known; ++i)
            if (bodies[i].name == n) return i;
        return 0;
    }

    // Position of any object in km.
    dvec3 position(Focus f) const {
        switch (f.kind) {
        case KBody:
            return bodyPos(f.index);
        case KMoon:
            return bodyPos(bodyIndex(moons[f.index].parent)) + moons[f.index].position(jd);
        case KComet:
            return R[0] + smallBodyPosition(comets[f.index], jd) * k::au_km;
        case KAsteroid:
            return R[0] + smallBodyPosition(asteroids[f.index], jd) * k::au_km;
        case KStar:
            return dvec3(sky.stars[f.index].pos) * k::pc_km +
                   dvec3(sky.stars[f.index].vel) * k::pc_km * ((jd - k::J2000) / 365.25);
        default:
            return dvec3(sky.toWorld * vec3(-sunG)) * 1000. * k::pc_km;
        }
    }

    // Radius of any object in km. For an asteroid, the size comes from its magnitude H and an assumed
    // reflectivity of 0.12.
    double radius(Focus f) const {
        switch (f.kind) {
        case KBody:
            return bodies[f.index].radius;
        case KMoon:
            return moons[f.index].radius;
        case KComet:
            return 5;
        case KAsteroid:
            return 664.5 * std::pow(10, -.2 * asteroids[f.index].H) / std::sqrt(.12);
        case KStar:
            return 7e5;
        default:
            return 5e15;
        }
    }

    // The name for the menu.
    std::string focusName(Focus f) const {
        switch (f.kind) {
        case KBody:
            return bodies[f.index].name;
        case KMoon:
            return moons[f.index].name;
        case KComet:
            return comets[f.index].name;
        case KAsteroid:
            return asteroids[f.index].name;
        case KStar:
            for (auto &n : names)
                if (n.index == f.index) return n.name;
            return "Star";
        default:
            return "Centre of the Milky Way";
        }
    }

    // Moves the camera to an object. With `jump` it goes there immediately.
    void setFocus(Focus f, bool jump = false) {
        locate();
        // An object that does not exist at this date: go to its planet, or to the body that swallowed it.
        if (f.kind == KMoon && !moonExists(f.index)) f = {KBody, bodyIndex(moons[f.index].parent)};
        if (f.kind == KBody && host[f.index] >= 0) f.index = host[f.index];
        dvec3 old = position(focus) + shift;
        focus = f;
        if (f.kind != KBody || key(f) != tect.body) { // the plates of the old planet stop
            tect.close();
            tect.still = false;
        }
        shift = jump ? dvec3(0) : old - position(f);
        double r = radius(f);
        cam.minDist = f.kind == KStar ? 3e6 : r * 1.03;
        cam.wantDist = f.kind == KGalaxy  ? 3e4 * k::pc_km
                       : f.kind == KComet ? 3e7
                       : f.kind == KStar  ? .5 * k::pc_km
                                          : r * 4.2;
        if (jump) cam.setDist(cam.wantDist);
        cam.dist = std::max(cam.dist, cam.minDist); // not inside of the new object
        // Each flight needs about two seconds, to the Moon and also back from a different star.
        glide = std::clamp(std::log(glm::length(shift) / (.01 * cam.wantDist) + 1) / 2, 5., 25.);
        if (f.kind == KMoon || f.kind == KAsteroid || (f.kind == KBody && f.index)) {
            dvec3 s = R[0] - position(f);
            cam.yaw = std::atan2(s.y, s.x) + 1.05; // shows the day side and a part of the night side
        }
        if (f.kind == KGalaxy) {
            cam.yaw = 2.75;
            cam.pitch = .95;
        }
    } // look at the lit side, and look at the galaxy from above its plane

    // The search box. It first looks for the exact name and then for a part of the name.
    bool focusByName(std::string q, bool jump = false) {
        auto low = [](std::string s) {
            for (auto &c : s) c = char(tolower(c));
            return s;
        };
        q = low(q);
        if (q.empty()) return false;
        auto test = [&](const std::string &n, bool all) {
            auto l = low(n);
            return all ? l == q : l.find(q) != std::string::npos;
        };
        if (q == "galaxy" || q == "milky way") {
            setFocus({KGalaxy, 0}, jump);
            return true;
        }
        for (bool all : {true, false}) {
            for (size_t i = 0; i < bodies.size(); ++i)
                if (test(bodies[i].name, all)) {
                    setFocus({KBody, int(i)}, jump);
                    return true;
                }
            for (size_t i = 0; i < moons.size(); ++i)
                if (test(moons[i].name, all)) {
                    setFocus({KMoon, int(i)}, jump);
                    return true;
                }
            for (size_t i = 0; i < comets.size(); ++i)
                if (test(comets[i].name, all)) {
                    setFocus({KComet, int(i)}, jump);
                    return true;
                }
            for (auto &n : names)
                if (test(n.name, all)) {
                    setFocus({KStar, n.index}, jump);
                    return true;
                }
            for (size_t i = 0; i < asteroids.size(); ++i)
                if (test(asteroids[i].name, all)) {
                    setFocus({KAsteroid, int(i)}, jump);
                    return true;
                }
        }
        return false;
    }

    // The near plane must be in front of the surface of the object that you look at.
    float nearPlane() const override { return float(std::clamp((cam.dist - radius(focus)) * .1, .05, 1e8)); }

    vec3 background() const override { return {0, 0, 0}; }

    // Moves the clock, reads the positions and selects the calendar or the galaxy clock.
    void update(double dt) override {
        if (app.toUniverse || newLaws || toRemove >= 0) {
            locate();
            if (!late) changeSystem();
        }
        deep = cam.dist > 120 * k::pc_km;
        if (deep) tect.close();
        selectClock();
        if (clock == Geology) {
            tect.rate = rate;
            tect.update(dt, playing);
        } else if (playing) {
            if (deep)
                gyr = std::clamp(gyr + rate * dt / 1000, -1., 1.);
            else if (!late) // else the clock waits for the calculation
                jd += rate * dt;
        }
        jd = std::clamp(jd, dateMin(), dateMax());
        turnCamera();
        locate();
        // The camera stays with the matter: if a planet falls into the Sun, look at the Sun.
        if (focus.kind == KBody ? host[focus.index] >= 0 : focus.kind == KMoon && !moonExists(focus.index))
            setFocus(focus);
        shift *= std::exp(-dt * glide);
        if (glm::length(shift) < cam.dist * 1e-5) shift = dvec3(0);
        cam.target = position(focus) + shift;
        moonPos.resize(moons.size());
        parallelFor(
            int(moons.size()),
            [&](int a, int b) {
                for (int i = a; i < b; ++i) moonPos[i] = moons[i].position(jd);
            },
            64);
    }

    // ---- draw
    // Orientation of a body. A moon is tidally locked: its x axis always points to its planet.
    mat3 rotationOf(const BodyInfo *b, int moon) const {
        if (moon < 0 && b && tect.holds(b->name)) return tect.axes; // the globe stands still
        if (moon >= 0 || (b && std::string(b->name) == "Moon")) {
            dvec3 x, z;
            if (moon >= 0) {
                x = -glm::normalize(moonPos[moon]);
                z = moons[moon].h;
            } else if (host[3] >= 0) { // the Earth is gone: the Moon has no body to look at
                return mat3(bodyRotation(*b, jd));
            } else {
                x = glm::normalize(R[3] - R[4]);
                z = glm::normalize(glm::cross(R[4] - R[3], V[4] - V[3]));
            }
            x = glm::normalize(x - z * glm::dot(x, z));
            return mat3(vec3(x), vec3(glm::cross(z, x)), vec3(z));
        }
        if (b) return mat3(bodyRotation(*b, jd));
        return mat3(1);
    } // moons always show the same side to the planet

    // Draws a planet or moon. It collects all bodies that can put a shadow on it, then starts the shader.
    void drawBody(const View &v, const std::string &nm, dvec3 pos, double rad, const BodyInfo *b, int moon,
                  const CustomBody *cb) {
        double dist = glm::distance(pos, v.eye);
        auto &r = app.r;
        PlanetLook p;
        // The light comes from the brightest star. The camera adapts to its strength and to its colour.
        const Sky sky = skyAt(pos);
        const dvec3 toSun = sky.first.to;
        p.centre = vec3((pos - v.eye) / rad);
        p.sun = vec3(glm::normalize(toSun));
        p.sunAngle = float(std::min(.5, sky.first.radius / glm::length(toSun)));
        if (sky.first.temperature != 5772) {
            vec3 c = blackbodyColour(sky.first.temperature) / blackbodyColour(5772);
            c = glm::mix(vec3(1), c, .55f);
            p.sunColour = c / glm::dot(c, vec3(.2126f, .7152f, .0722f));
        }
        p.rot = rotationOf(b, moon);
        p.flat = b ? float(b->flattening) : 0.f;
        p.unit = float(rad);
        p.seed = seedOf(nm);
        p.fill = float(fillLight);
        // Bodies between this body and the Sun make eclipses. Keep a maximum of six.
        auto add = [&](dvec3 q, double radius) {
            dvec3 d = q - pos;
            if (p.shadows < 6 && glm::dot(d, toSun) > 0 &&
                glm::length(glm::cross(glm::normalize(toSun), d)) <
                    rad * 2 + radius * 2 + glm::length(d) * p.sunAngle)
                p.shadow[p.shadows++] = vec4(glm::transpose(p.rot) * vec3(d / rad), radius / rad);
        };
        std::string parent = moon >= 0 ? moons[moon].parent : nm;
        dvec3 pp = moon >= 0 ? pos - moonPos[moon] : pos;
        for (int i = 0; i < int(moons.size()); ++i)
            if (i != moon && moons[i].parent == parent && moonExists(i))
                add(pp + moonPos[i], moons[i].radius);
        if (moon >= 0) add(pp, bodies[bodyIndex(parent)].radius);
        if (nm == "Earth" && known > 4 && host[4] < 0) add(R[4], 1737.4);
        // The Earth can put its shadow on the Moon and on Apophis, and it reflects light to them.
        if ((nm == "Moon" || (nm == "Apophis" && glm::distance(pos, R[3]) < 2e6)) && host[3] < 0) {
            add(R[3], 6420);
            pp = R[3];
            parent = "Earth";
        }
        // A large planet reflects light to its moons. The night side of Io is not black: Jupiter covers a
        // large part of its sky. Light = albedo x phase x (radius / distance)^2, for a ball with a matt
        // surface (Lambert).
        if (parent != nm) {
            dvec3 d = pp - pos;
            double far_ = glm::length(d), rp = bodies[bodyIndex(parent)].radius,
                   a = std::acos(std::clamp(glm::dot(-d / far_, glm::normalize(toSun)), -1., 1.)),
                   phase = (std::sin(a) + (k::pi - a) * std::cos(a)) / k::pi;
            auto *pm = surfaceMap(parent);
            auto *pi = infoFor(parent);
            p.shineDir = vec3(d / far_);
            if (pm && pi)
                p.shine = pi->colour / std::max(pi->colour.x, pi->colour.z) *
                          float(pm->albedo * phase * rp * rp / (far_ * far_));
        }
        // A second star, when it is brighter than the light from the planet
        if (float s = float(sky.second.light / std::max(sky.first.light, 1e-30)); s > p.shine.y) {
            p.shineDir = vec3(glm::normalize(sky.second.to));
            p.shine = glm::mix(vec3(1), blackbodyColour(sky.second.temperature), .5f) * s;
        }
        // The maps. A body with a size of a few pixels does not need them.
        bool near_ = v.pixels(rad, dist) > 4;
        // The plates are below the clouds, thus the clouds of Venus must go.
        realLook(p, r.textures, nm,
                 b           ? b->radius
                 : moon >= 0 ? moons[moon].radius
                             : rad,
                 near_, showClouds && !(tect.on && tect.body == nm));
        if (nm == "Earth") {
            p.clouds = showClouds ? 1.f : 0.f;
            p.cloudShift = float(std::fmod((jd - k::epoch) * .02 / (2 * k::pi), 1.));
        }
        if (cb) forgedLook(p, *cb, sky.light); // an object that the player made
        if (tect.holds(nm) && (tect.still || tect.sideLight)) {
            // The globe does not turn, thus one side would always be dark. Put the light beside the camera.
            p.sun = glm::normalize(v.fwd * -.64f + v.right * .67f + v.up * .38f);
            p.shadows = 0;
        }
        if (near_) tect.look(nm, p);
        planet.draw(r, p);
    }

    // Shows all large bodies to the light meter of the camera.
    void meter(const View &v) {
        eye.begin();
        auto look = [&](const std::string &nm, dvec3 p, double rad) {
            if (!LightMeter::sees(v, p, rad)) return;
            double day =
                .5 + .5 * glm::dot(glm::normalize(v.eye - p), glm::normalize(skyAt(p).first.to)); // lit part
            if (tect.holds(nm) && (tect.still || tect.sideLight)) day = .82; // see drawBody
            auto *m = surfaceMap(nm);
            eye.body(v, p, rad, day, m ? m->albedo : .3);
        };
        // A swallowed body has the place of the Sun. It gets an unlimited amount of light there.
        for (int i = 0; i < int(bodies.size()); ++i) {
            if (host[i] >= 0) continue;
            if (i == 0 || (own(i) && own(i)->shines()))
                eye.sun(v, bodyPos(i), bodies[i].radius);
            else
                look(key(i), bodyPos(i), bodies[i].radius);
        }
        for (int i = 0; i < int(moons.size()); ++i)
            if (moonExists(i))
                look(moons[i].name, bodyPos(bodyIndex(moons[i].parent)) + moonPos[i], moons[i].radius);
        eye.end(app.wall);
    }

    // A name at a 3D position. A name does not appear when the planet in the focus hides the object.
    void tag(const View &v, dvec3 p, const std::string &text, ImU32 colour, float dy = 0) const {
        if (focus.kind == KBody || focus.kind == KMoon) {
            dvec3 ray = p - v.eye, c = position(focus) - v.eye;
            double l = glm::length(ray),
                   along = glm::dot(ray, c) / l; // nearest point of the ray to the centre
            if (along > 0 && along < l * .9999 && l > glm::length(c) &&
                glm::length(c - ray * (along / l)) < radius(focus) * .995)
                return;
        }
        app.label(v, p, text, colour, dy);
    }

    // Draws from far to near: galaxy glow, stars, asteroids, paths, overlays, planets.
    void draw(const View &v) override {
        auto &r = app.r;
        r.ao = 0;
        tect.prepare(app.ov.plates);
        meter(v);
        r.exposure = float(1.12 * eye.exposure);
        r.bloom = float(glm::mix(.06, .012, eye.dark)); // little glow: space has no air that scatters light
        r.vignette = .2f;
        r.contrast = float(glm::mix(1.06, 1.2, eye.dark));
        dvec3 eyePc = (v.eye - R[0]) / k::pc_km;
        double fromSun = glm::length(eyePc);
        dvec3 eyeG = sunG + dvec3(glm::transpose(sky.toWorld) * vec3(eyePc / 1000.));
        float zoom = float(std::clamp(std::log10(std::max(fromSun, 1e-9) / 300) / 1.3, 0.,
                                      1.)); // 0 near the Sun, 1 outside of the star catalogue
        glDisable(GL_DEPTH_TEST);
        if (showGalaxy) { // the glow of the galaxy
            MilkyWay::Look look;
            look.eye = vec3(eyeG);
            look.toWorld = sky.toWorld;
            look.gyr = float(gyr);
            look.pattern = float(gal.patternSpeed * kmskpc_to_radGyr);
            look.arms = float(arms);
            sky.milky.draw(r, look,
                           float(galBright * glm::mix(.035 * (1 - .95 * eye.dark), .3, double(zoom))),
                           zoom <= 0 && clock != Galaxy);
        }
        r.blend(2);
        glDepthMask(0);
        if (zoom < 1) {
            sky.drawStars(vec3(eyePc), (jd - k::J2000) / 365.25,
                          float(16 * starBright * (1 - .6 * eye.dark) / eye.exposure), 1 - zoom);
        }
        if (zoom > 0 && showGalaxy) {
            galS.use();
            galS.set("uEye", vec3(eyeG));
            galS.set("uToWorld", sky.toWorld);
            galS.set("uGyr", float(gyr));
            galS.set("uPattern", float(gal.patternSpeed * kmskpc_to_radGyr));
            galS.set("uArm", float(arms));
            galS.set("uBright", float(75 * zoom * galBright));
            galM.draw(GL_POINTS);
        }
        glEnable(GL_DEPTH_TEST);
        double dAu = cam.dist / k::au_km;
        if (fromSun < 2) { // the solar system
            if (showAst && dAu > .02 && fromSun < .05) {
                astS.use();
                astS.set("uSunRel", vec3((R[0] - v.eye) / k::au_km));
                astS.set("uDays", float(jd - k::epoch));
                astS.set("uSize", 1.f);
                astS.set("uBright", float(.5 * std::clamp(8 / std::max(dAu, 1.), .12, 1.)));
                View a = v;
                a.near_ = v.near_ / float(k::au_km);
                a.viewProj[3][2] = 0;
                mat4 vp = v.viewProj;
                for (int i = 0; i < 4; ++i) vp[i][2] = 0;
                vp[3][2] = a.near_;
                a.viewProj = vp;
                r.uploadFrame(a);
                astM.draw(GL_POINTS);
                r.uploadFrame(v);
            }
            glDepthMask(1);
            r.blend(0);
            if (clock != Geology) paths(v); // nobody knows the positions of the planets at that time
            overlays(v);
            if (int i = bodyIndex(tect.body); app.ov.plates && !deep && host[i] < 0) {
                tect.overlay(v, bodyPos(i), rotationOf(infoFor(tect.body), -1), bodies[i].radius * sizeBoost,
                             jd, rate);
            }
            bodiesDraw(v);
        } else {
            glDepthMask(1);
            r.blend(0);
            if (app.ov.labels && !deep) tag(v, R[0], bodies[centre()].name, IM_COL32(255, 225, 150, 255));
        }
        if (app.ov.labels && focus.kind == KStar)
            app.label(v, position(focus), focusName(focus), IM_COL32(220, 230, 245, 240));
        if (app.ov.labels && (starNames || (fromSun > .3 && zoom < .4))) {
            int c = 0;
            for (auto &n : names) {
                if (focus.kind == KStar && n.index == focus.index) continue; // it has a name already
                auto &s = sky.stars[n.index];
                double d = glm::distance(dvec3(s.pos), eyePc),
                       m = s.absMag + 5 * std::log10(std::max(d, 1e-6)) - 5;
                if (m > 3.2 || ++c > 90) continue;
                app.label(v, dvec3(s.pos) * k::pc_km + R[0], n.name, IM_COL32(170, 195, 235, 190));
            }
        }
        if (deep && app.ov.labels) {
            app.label(v, position({KGalaxy, 0}), "Sagittarius A* (black hole)", IM_COL32(255, 205, 150, 230));
        }
        if (deep) deepOverlays(v, eyeG);
        r.flush();
    }

    // Draws the Sun, planets, moons and comets from far to near, with their labels.
    void bodiesDraw(const View &v) {
        auto &r = app.r;
        if (app.ov.labels && clock != Geology) {
            if (host[0] < 0)
                tag(v, R[0], "Sun", IM_COL32(255, 225, 150, 240),
                    -std::max(0.f, v.pixels(695700, glm::distance(R[0], v.eye)) - 6));
            if (focus.kind == KBody && focus.index)
                tag(v, bodyPos(focus.index), bodies[focus.index].name, IM_COL32(220, 230, 245, 240),
                    std::min(-v.pixels(bodies[focus.index].radius * sizeBoost,
                                       glm::distance(bodyPos(focus.index), v.eye)) -
                                 6,
                             0.f));
        }

        struct D {
            double d;
            int kind, i;
        };

        std::vector<D> order;
        for (int i = 0; i < int(bodies.size()); ++i)
            if (host[i] < 0) order.push_back({glm::distance(bodyPos(i), v.eye), 0, i});
        for (int i = 0; i < int(moons.size()); ++i)
            if (moonExists(i))
                order.push_back(
                    {glm::distance(bodyPos(bodyIndex(moons[i].parent)) + moonPos[i], v.eye), 1, i});
        std::sort(order.begin(), order.end(), [](auto &a, auto &b) { return a.d > b.d; });
        for (auto &o : order) {
            bool m = o.kind;
            const std::string nm = m ? moons[o.i].name : key(o.i);
            dvec3 p = m ? bodyPos(bodyIndex(moons[o.i].parent)) + moonPos[o.i] : bodyPos(o.i);
            double rad = (m ? moons[o.i].radius : bodies[o.i].radius);
            if (o.i == 0 && !m) rad = 695700;
            rad *= sizeBoost;
            const BodyInfo *b = infoFor(nm);
            float px = v.pixels(rad, o.d);
            const CustomBody *cb = m ? nullptr : own(o.i);
            bool star = nm == "Sun" || (cb && cb->shines()), hole = cb && cb->hole();
            if (star) {
                double T = cb ? cb->temperature : 5772;
                if (o.d < rad * 9000) {
                    float pw = float(glm::mix(.4, 24., std::clamp(std::log10(o.d / rad / 8) / 1.5, 0., 1.)));
                    drawStar(app, sun, v, p, rad, T, pw, cb ? mat3(1) : mat3(bodyRotation(*b, jd)),
                             cb ? 0 : r.textures.get("8k_sun.jpg"));
                }
                float s = float(std::clamp(60. / std::max(1., std::log10(o.d / rad)), 8., 26.));
                if (px < 40) r.points.push_back({v.rel(p), s, vec4(blackbodyColour(T), 5)});
            } else if (hole) {
                r.spheres.push_back({v.rel(p), float(rad), {0, 0, 0, 1}});
                vec3 last;
                for (int q = 0; q <= 48; ++q) {
                    double a = q * k::pi / 24;
                    vec3 x = v.rel(p) + (v.right * float(cos(a)) + v.up * float(sin(a))) *
                                            float(std::max(rad * 2.6, o.d * v.tanHalf * .012));
                    if (q) r.line(last, x, {1, .6f, .25f, 1}, {1, .6f, .25f, 1}, 2.5f);
                    last = x;
                }
            } else {
                if (px > .4f) drawBody(v, nm, p, rad, b, m ? o.i : -1, cb);
                if (px < 1.6f && (!m || o.d < 6e7)) {
                    vec3 c = b ? b->colour : vec3(.8f);
                    c /= std::max(c.x, std::max(c.y, c.z));
                    r.points.push_back({v.rel(p), m ? 4.f : 7.f, vec4(c, m ? .7f : 1.6f)});
                }
            }
            if (clock == Geology) continue;
            bool show = !m ? true : v.pixels(glm::length(moonPos[o.i]), o.d) > 40;
            if (nm == "Moon") show = v.pixels(384400, o.d) > 30;
            if (!m && o.i >= 11 && o.i < known) show = cam.dist < 8 * k::au_km;
            if (!m && o.i > 0 && o.i < 5 && cam.dist > 60 * k::au_km) show = false;
            if (show && px < 260 && (m || (o.i && o.i != (focus.kind == KBody ? focus.index : 0))))
                tag(v, p, m ? nm : bodies[o.i].name,
                    m    ? IM_COL32(165, 180, 200, 210)
                    : cb ? IM_COL32(255, 200, 120, 255)
                         : IM_COL32(220, 230, 245, 240),
                    px > 6 ? -px - 6 : 0);
        }
        if (showComets && clock != Geology)
            for (size_t i = 0; i < comets.size(); ++i) comet(v, int(i));
        if (focus.kind == KAsteroid) {
            dvec3 p = position(focus);
            r.spheres.push_back({v.rel(p), float(radius(focus)), {.4f, .37f, .34f, 1}});
            tag(v, p, focusName(focus), IM_COL32(230, 215, 190, 255));
        }
        if (key(focus) == "Moon" && jd >= landingDate && cam.dist < 15000)
            tag(v, R[4] + landingPlace() * radius(focus), "Apollo 11", IM_COL32(255, 225, 150, 255));
    }

    // The lunar module of Apollo 11 landed on 20 July 1969 at 20:17 Universal Time, at the latitude 0.674 and
    // the longitude 23.473 degrees. The result is the direction from the centre of the Moon.
    static inline const double landingDate = julianDate(1969, 7, 20.845);

    dvec3 landingPlace() const {
        const double la = .674 * k::pi / 180, lo_ = 23.473 * k::pi / 180;
        return bodyRotation(*infoFor("Moon"), jd) *
               dvec3(std::cos(la) * std::cos(lo_), std::cos(la) * std::sin(lo_), std::sin(la));
    }

    // A comet: the nucleus, its name and its tails.
    void comet(const View &v, int id) {
        auto &c = comets[id];
        dvec3 vel, h = smallBodyPosition(c, jd, &vel);
        double r = glm::length(h);
        bool foc = focus.kind == KComet && focus.index == id;
        if (r > 14 && !foc) return;
        dvec3 p = R[0] + h * k::au_km;
        auto &rd = app.r;
        if (foc || r < 12) tag(v, p, c.name, IM_COL32(150, 235, 225, 230));
        rd.points.push_back({v.rel(p), 6, {.5f, 1, .9f, 1.2f}});
        if (foc) rd.spheres.push_back({v.rel(p), 5.5f, {.09f, .08f, .075f, 1}});
        cometTail(app, v, R[0], h, vel, c.mu, 1, std::clamp(std::pow(3.2 / r, 2.5), 0., 30.), id);
    }

    // The orbits of planets, moons and comets.
    void paths(const View &v) {
        if (!app.ov.paths) return;
        float near_ = float(std::clamp(cam.dist / 3e7, .12,
                                       1.) *
                            (1 - .8 * eye.dark)); // near a bright planet, the paths of the others are weaker
        const int sun = centre();
        for (int i = 0; i < int(bodies.size()); ++i) {
            if (i == sun || host[i] >= 0) continue;
            const std::string nm = key(i);
            if (nm == "Moon" && host[3] < 0) {
                if (glm::distance(R[4], v.eye) < 4e7)
                    orbitLine(app, v, R[3], (gms[3] + gms[4]) * grav.gScale, R[4] - R[3], V[4] - V[3],
                              {.55f, .6f, .7f, .6f}, 1.4f);
                continue;
            }
            auto *b = infoFor(nm);
            vec3 c = b ? glm::normalize(b->colour + .15f) * 1.1f : vec3(1, .7f, .3f);
            float a = i >= 11 && i < known ? .28f : .75f;
            if (nm == "Apophis" && host[3] < 0 && glm::distance(R[i], R[3]) < 3e6 && cam.dist < 1e7) {
                flyby(v, i, vec4(c, .9f));
                continue;
            }
            double sz = glm::length(R[i] - R[0]);
            if (v.pixels(sz, glm::distance(R[0], v.eye)) < 6) continue;
            double own = glm::distance(R[i], v.eye);
            if (own < bodies[i].radius * 30) a *= float(own / bodies[i].radius / 30) * .5f;
            orbitLine(app, v, R[0], (gms[sun] + gms[i]) * grav.gScale, R[i] - R[0], V[i] - V[0],
                      vec4(c, a * near_), 1.6f, true);
        }
        for (int i = 0; i < int(moons.size()); ++i) {
            if (!moonExists(i)) continue;
            int p = bodyIndex(moons[i].parent);
            dvec3 z = moonPos[i];
            const bool open = moons[i].escapes();
            double d = glm::distance(bodyPos(p), v.eye), size = open ? glm::length(z) : moons[i].a;
            if (v.pixels(size, d) < 12 || cam.dist > 1e9) continue;
            vec3 last;
            // The line shows one turn. An open orbit has none: use the time for a circle at this distance.
            const double days =
                2 * k::pi / (open ? std::sqrt(moons[i].mu / (size * size * size)) : moons[i].n) / 86400;
            for (int s = 0; s <= 96; ++s) {
                dvec3 q = s == 0 || (s == 96 && !open) ? z : moons[i].position(jd - s / 96. * days);
                vec3 x = v.rel(bodyPos(p) + q);
                if (s) {
                    vec4 c(.5f, .58f, .7f, float(.32 * (1 - .55 * eye.dark)) * (1 - s / 110.f));
                    app.r.line(last, x, c, c, 1.3f);
                }
                last = x;
            }
        }
        // The path of a comet or an asteroid. Their data use au and days.
        auto small = [&](const SmallBody &b, vec4 colour, float width, double limit) {
            dvec3 w, h = smallBodyPosition(b, jd, &w);
            if (glm::length(h) < limit)
                orbitLine(app, v, R[0], b.mu * std::pow(k::au_km, 3) / (k::day * k::day), h * k::au_km,
                          w * (k::au_km / k::day), colour, width, true);
        };
        if (showComets && cam.dist > 1e7)
            for (int i = 0; i < int(comets.size()); ++i) {
                bool f = focus.kind == KComet && focus.index == i;
                small(comets[i], {.3f, .8f, .75f, (f ? .8f : .3f) * near_}, 1.3f, f ? 1e9 : 8);
            }
        if (focus.kind == KAsteroid) small(asteroids[focus.index], {.9f, .75f, .5f, .8f}, 1.5f, 1e9);
    }

    // The path of a body that passes the Earth. The gravity of the Earth bends it, thus an ellipse around the
    // Sun is not correct here. The line shows the calculated places in the 12 hours before and after the
    // present time, as an observer on the Earth sees them.
    void flyby(const View &v, int body, vec4 colour) {
        std::vector<dvec3> r, w;
        vec3 last;
        const int half = 144;
        for (int s = -half; s <= half; ++s) {
            // One place for each 5 minutes. The calculation can still be on its way to this date.
            if (!eph.sample((jd - k::epoch + s / 288.) * k::day, r, w)) return;
            const vec3 x = v.rel(R[3] + r[body] - r[3]);
            vec4 c = colour;
            c.a *= (s > 0 ? .4f : 1.f) * (1 - std::abs(s) / float(half)); // the future is weaker
            if (s > -half) app.r.line(last, x, c, c, 1.8f);
            last = x;
        }
    }

    // The number of the planet that the camera looks at. For a moon, this is its planet.
    int focusPlanet() const {
        if (focus.kind == KBody) return focus.index;
        if (focus.kind == KMoon) return bodyIndex(moons[focus.index].parent);
        return 0;
    }

    // The overlay buttons in the solar system.
    void overlays(const View &v) {
        auto &r = app.r;
        int fp = focusPlanet();
        dvec3 fpos = bodyPos(fp);
        auto *b = infoFor(key(fp));
        double rad = bodies[fp].radius;
        bool wide = cam.dist > .1 * k::au_km;
        if (app.ov.gravity) {
            dvec3 c = wide && focus.kind == KBody && fp != 0 && cam.dist > 3 * k::au_km ? R[0] : cam.target;
            std::vector<Weight> all;
            for (size_t n = 0; n < bodies.size(); ++n)
                if (host[n] < 0) all.push_back({R[n], gms[n], bodies[n].radius});
            for (int n = 0; n < int(moons.size()); ++n)
                if (moons[n].gm > 50 && moonExists(n))
                    all.push_back({bodyPos(bodyIndex(moons[n].parent)) + moonPos[n], moons[n].gm, 0});
            gravityNet(app, v, c, cam.dist * 1.25, all);
            if (fp != centre()) {
                dvec3 d = R[fp] - R[0];
                double D = glm::length(d), hill = D * std::cbrt(gms[fp] / (3 * gms[centre()]));
                dvec3 u = d / D, w = glm::normalize(glm::cross(glm::cross(d, V[fp] - V[0]), d));
                if (v.pixels(hill, glm::distance(fpos, v.eye)) > 8)
                    circleLine(app, v, fpos, hill, {.9f, .8f, .3f, .5f});

                struct {
                    const char *n;
                    dvec3 p;
                } L[] = {{"L1", R[0] + u * (D - hill)},
                         {"L2", R[0] + u * (D + hill)},
                         {"L3", R[0] - u * D},
                         {"L4", R[0] + (u * .5 + w * .866025) * D},
                         {"L5", R[0] + (u * .5 - w * .866025) * D}};

                for (auto &l : L) {
                    r.points.push_back({v.rel(l.p), 7, {1, .85f, .3f, 1.5f}});
                    tag(v, l.p, l.n, IM_COL32(255, 220, 110, 230));
                }
            }
        }
        if (app.ov.magnetic && (fp == 0 || wide))
            for (int q = 0; q < 12; ++q) {
                vec3 l;
                double om = 2.865e-6;
                for (int i = 0; i <= 160; ++i) {
                    double rr = 695700 * 3 + std::pow(i / 160., 2) * 42 * k::au_km,
                           a = q * k::pi / 6 - om * (rr / 420.) +
                               std::fmod(om * (jd - k::epoch) * 86400, 2 * k::pi);
                    vec3 x = v.rel(R[0] + dvec3(cos(a), sin(a), .06 * sin(q * 1.7) + .05 * sin(a - 1)) * rr);
                    vec4 c = q % 2 ? vec4(1, .45f, .35f, .55f) : vec4(.35f, .6f, 1, .55f);
                    if (i) r.line(l, x, c, c, 1.6f);
                    l = x;
                }
            } // Parker spiral
        if (app.ov.magnetic && !wide && b && b->fieldT > 0 && fp > 0) {
            dvec3 s = glm::normalize(R[0] - fpos);
            double au = glm::length(R[0] - fpos) / k::au_km, P = k::mp * 5e6 / (au * au) * 2.0e11,
                   mp = std::pow(4 * b->fieldT * b->fieldT / (2 * 1.25663706e-6 * P), 1 / 6.);
            dmat3 M = bodyRotation(*b, jd);
            double tl = b->fieldTilt * k::pi / 180;
            dvec3 ax = M * dvec3(sin(tl), 0, cos(tl)), e1 = M * dvec3(cos(tl), 0, -sin(tl)),
                  e2 = glm::cross(ax, e1); // dipole r = L sin^2(theta), then the solar wind pushes the day
                                           // side and stretches the night side
            auto bend = [&](dvec3 p) {
                double q = glm::dot(p, s);
                dvec3 side = p - s * q;
                return q > 0 ? side + s * (q / std::pow(1 + std::pow(q / mp, 4), .25))
                             : side / (1 + .02 * -q / mp) + s * (q * (1 + .35 * -q / mp));
            };
            for (int q = 0; q < 16; ++q)
                for (double L : {1.6, 2.4, 3.8, 6., 9.5}) {
                    if (L > mp * 1.2) continue;
                    double t0 = std::asin(std::sqrt(1 / L)), a = q * k::pi / 8;
                    vec3 l;
                    for (int i = 0; i <= 56; ++i) {
                        double th = t0 + (k::pi - 2 * t0) * i / 56, R_ = L * sin(th) * sin(th);
                        vec3 x = v.rel(
                            fpos +
                            bend((e1 * cos(a) + e2 * sin(a)) * (R_ * sin(th)) + ax * (R_ * cos(th))) * rad);
                        vec3 n(.3f, .55f, 1), o(1, .4f, .35f);
                        vec4 c(glm::mix(n, o, i / 56.f), .55f);
                        if (i) r.line(l, x, c, c, 1.6f);
                        l = x;
                    }
                }
            r.line(v.rel(fpos - ax * rad * 1.9), v.rel(fpos + ax * rad * 1.9), {1, .4f, .3f, .9f},
                   {.3f, .5f, 1, .9f}, 2.5f);
            tag(v, fpos + ax * rad * 1.95, "magnetic pole (north side)", IM_COL32(140, 175, 255, 255));
            tag(v, fpos - ax * rad * 1.95, "magnetic pole (south side)", IM_COL32(255, 150, 130, 255));
            dvec3 pole = M * dvec3(0, 0, 1);
            r.line(v.rel(fpos - pole * rad * 1.5), v.rel(fpos + pole * rad * 1.5), {1, 1, 1, .5f},
                   {1, 1, 1, .5f}, 1.4f);
            tag(v, fpos + pole * rad * 1.5, "rotation axis", IM_COL32(210, 210, 210, 200));
            dvec3 t1 = glm::normalize(glm::cross(s, dvec3(0, 0, 1))), t2 = glm::cross(s, t1);
            for (int q = 0; q < 10; ++q) {
                double f = q * k::pi / 5;
                vec3 l;
                for (int i = 0; i <= 40; ++i) {
                    double th = i / 40. * 2.35, R_ = mp * std::pow(2 / (1 + cos(th)), .58);
                    vec3 x = v.rel(fpos + (s * cos(th) + (t1 * cos(f) + t2 * sin(f)) * sin(th)) * (R_ * rad));
                    if (i) r.line(l, x, {.4f, 1, .8f, .3f}, {.4f, 1, .8f, .3f}, 1.2f);
                    l = x;
                }
            }
        } // magnetopause, Shue et al. 1997
        if (app.ov.radiation) {
            double t = app.wall;
            if (wide) {
                circleLine(app, v, R[0], .95 * k::au_km, {.3f, 1, .4f, .8f});
                circleLine(app, v, R[0], 1.67 * k::au_km, {.3f, 1, .4f, .8f});
                circleLine(app, v, R[0], 2.7 * k::au_km, {.45f, .7f, 1, .7f});
                tag(v, R[0] + dvec3(0, 1.3 * k::au_km, 0), "habitable zone", IM_COL32(110, 255, 130, 230));
                tag(v, R[0] + dvec3(0, 2.7 * k::au_km, 0), "snow line", IM_COL32(140, 185, 255, 230));
            }
            double S = wide ? std::max(cam.dist * 1.2, k::au_km) : 0;
            if (wide)
                for (int i = 0; i < 900; ++i) {
                    Rng g{uint64_t(i) * 7 + 3};
                    dvec3 d = g.direction();
                    d.z *= .5;
                    double f = std::fmod(g.uniform() + t * .06, 1.);
                    vec4 c(1, .8f, .35f, float(.7 * (1 - f)));
                    r.line(v.rel(R[0] + d * (f * S)), v.rel(R[0] + d * (f * S + S * .025)), vec4(vec3(c), 0),
                           c, 1.4f);
                }
            else if (fp > 0) {
                dvec3 s = glm::normalize(R[0] - fpos), a = glm::normalize(glm::cross(s, dvec3(0, 0, 1))),
                      e = glm::cross(s, a);
                double au = glm::length(R[0] - fpos) / k::au_km,
                       mp = b && b->fieldT > 0 ? std::max(1.05, std::pow(4 * b->fieldT * b->fieldT /
                                                                             (2 * 1.25663706e-6 * k::mp *
                                                                              5e6 / (au * au) * 2.0e11),
                                                                         1 / 6.))
                                               : 1.02,
                       W = std::max(mp * 2.4, cam.dist / rad * .9);
                for (int i = 0; i < 700; ++i) {
                    Rng g{uint64_t(i) * 11 + 3};
                    double y = g.range(-1, 1) * W, z = g.range(-1, 1) * W,
                           f = std::fmod(g.uniform() + t * .12, 1.);
                    auto flow = [&](double f_) {
                        double x = (1 - 2 * f_) * W * 1.4, rho = std::hypot(y, z),
                               lim = x > mp ? 0 : mp * std::sqrt(2 * std::max(0., 1 - x / mp)) * .95,
                               k_ = std::sqrt(rho * rho + lim * lim) / std::max(rho, 1e-6);
                        return fpos + (s * x + a * (y * k_) + e * (z * k_)) * rad;
                    };
                    r.line(v.rel(flow(f)), v.rel(flow(f + .02)), {1, .75f, .3f, 0}, {1, .8f, .4f, .75f},
                           1.5f);
                } // the solar wind flows around the magnetic field
                if (b && b->fieldT > 1e-5) {
                    dmat3 M = bodyRotation(*b, jd);
                    double tl = b->fieldTilt * k::pi / 180;
                    dvec3 ax = M * dvec3(sin(tl), 0, cos(tl)), e1 = M * dvec3(cos(tl), 0, -sin(tl)),
                          e2 = glm::cross(ax, e1);
                    for (int i = 0; i < 1600; ++i) {
                        Rng g{uint64_t(i) * 13 + 1};
                        bool in = i % 2;
                        double L = in ? 1.6 + .25 * g.normal() : 4.6 + .7 * g.normal(),
                               an = g.uniform() * 2 * k::pi + t * (in ? .5 : -.35),
                               th = k::pi / 2 + g.normal() * .32, q = L * sin(th) * sin(th);
                        if (q < 1.05) continue;
                        dvec3 p =
                            fpos + ((e1 * cos(an) + e2 * sin(an)) * (q * sin(th)) + ax * (q * cos(th))) * rad;
                        r.points.push_back(
                            {v.rel(p), 5, in ? vec4(1, .35f, .25f, .5f) : vec4(.6f, .4f, 1, .4f)});
                    }
                }
            }
        }
    } // Van Allen belts: protons inside, electrons outside

    // The overlay buttons for the galaxy: orbit of the Sun, potential, field along the arms.
    void deepOverlays(const View &v, dvec3) {
        dvec3 c = position({KGalaxy, 0});
        double kpc = 1000 * k::pc_km;
        auto at = [&](double x, double y, double z) { return c + dvec3(sky.toWorld * vec3(x, y, z)) * kpc; };
        auto &r = app.r;
        if (app.ov.paths) {
            vec3 l;
            for (int i = 0; i <= 200; ++i) {
                double a = i * k::pi / 100;
                vec3 x = v.rel(at(8.178 * cos(a), 8.178 * sin(a), 0));
                if (i) r.line(l, x, {1, .85f, .4f, .45f}, {1, .85f, .4f, .45f}, 1.4f);
                l = x;
            }
            double a = k::pi - gal.omega(8.178) * gyr;
            tag(v, at(8.178 * cos(a), 8.178 * sin(a), 0), "Sun", IM_COL32(255, 225, 120, 255));
            r.points.push_back({v.rel(at(8.178 * cos(a), 8.178 * sin(a), 0)), 9, {2, 1.7f, .8f, 1}});
        }
        if (app.ov.gravity) {
            const int N = 60;
            auto h = [&](double x, double y) { return -7 + (gal.potential(std::hypot(x, y), 0)) / 28000.; };
            vec4 k_(.3f, .55f, 1, .3f);
            for (int j = 0; j <= N; ++j)
                for (int i = 0; i <= N; ++i) {
                    double x = (i * 2. / N - 1) * 18, y = (j * 2. / N - 1) * 18, s = 36. / N;
                    vec3 p = v.rel(at(x, y, h(x, y)));
                    if (i < N) r.line(p, v.rel(at(x + s, y, h(x + s, y))), k_, k_, 1);
                    if (j < N) r.line(p, v.rel(at(x, y + s, h(x, y + s))), k_, k_, 1);
                }
        }
        if (app.ov.magnetic)
            for (int q = 0; q < 4; ++q)
                for (int o = -1; o < 2; ++o) {
                    vec3 l;
                    for (int i = 0; i <= 120; ++i) {
                        double R_ = 3 + i * 12. / 120, a = std::log(R_ / 8.178) / std::tan(.2094) +
                                                           q * k::pi / 2 - .3 + o * .12 -
                                                           gal.patternSpeed * kmskpc_to_radGyr * gyr;
                        vec3 x = v.rel(at(R_ * cos(a), R_ * sin(a), .15));
                        if (i) r.line(l, x, {.45f, .7f, 1, .6f}, {.45f, .7f, 1, .6f}, 1.5f);
                        l = x;
                    }
                }
    }

    // Selects the object that is nearest to the mouse pointer.
    void click(const View &v, vec2 m) override {
        if (deep) return;
        float best = 16 / 1.f;
        Focus f = focus;
        auto test = [&](Focus g) {
            vec2 s;
            dvec3 p = position(g);
            if (!v.project(p, s)) return;
            float d = glm::distance(s, m) - std::min(v.pixels(radius(g), glm::distance(p, v.eye)), 200.f);
            if (d < best) {
                best = d;
                f = g;
            }
        };
        for (int i = 0; i < int(moons.size()); ++i)
            if (moonExists(i) &&
                v.pixels(glm::length(moonPos[i]), glm::distance(position({KMoon, i}), v.eye)) > 30)
                test({KMoon, i});
        for (int i = 0; i < int(bodies.size()); ++i)
            if (host[i] < 0) test({KBody, i});
        for (int i = 0; i < int(comets.size()); ++i) test({KComet, i});
        if (f.kind != focus.kind || f.index != focus.index) setFocus(f);
    }

    // The menu on the right side.
    void panel() override {
        const float u = ui::unit();
        ui::title(app, focusName(focus).c_str());
        const std::string name = key(focus);
        auto *b = infoFor(name);
        if (b) {
            ui::note(b->fact);
            ui::row("Type", "%s", b->type);
            ui::row("Radius", "%s km", number(b->radius).c_str());
            ui::row("Temperature", "%.0f K", b->tempK);
            if (b->fieldT > 0) ui::row("Magnetic field", "%.3g \u00b5T", b->fieldT * 1e6);
            if (b->wRate) ui::row("Day (rotation)", "%.2f hours", 8640 / std::abs(b->wRate));
        }
        if (focus.kind == KBody && own(focus.index)) { // an object from the Forge
            const CustomBody &c = *own(focus.index);
            bool planet = !c.shines() && !c.hole();
            ui::row("Type", "%s", c.kind.c_str());
            ui::row("Radius", "%s km", number(c.radiusKm).c_str());
            if (!c.hole())
                ui::row("Temperature", "%.0f K",
                        planet ? groundTemperature(skyAt(position(focus)).light) : c.temperature);
        }
        if (focus.kind == KBody) ui::row("Mass", "%s kg", number(gms[focus.index] * 1e9 / k::G).c_str());
        if (focus.kind == KMoon) {
            const Moon &m = moons[focus.index];
            if (m.escapes())
                ui::row("Orbit", "leaves %s", m.parent.c_str());
            else
                ui::row("Orbit", "%.4f days", 2 * k::pi / m.n / 86400);
        }
        if (focus.kind < KStar && !(focus.kind == KBody && focus.index == centre())) {
            double d = glm::distance(position(focus), R[0]);
            ui::row(("From " + the(bodies[centre()].name)).c_str(), "%.4f au", d / k::au_km);
            // The Sun gives 1361 W/m2 at the distance of the Earth
            ui::row("Sunlight", "%s W/m\u00b2", number(1361 * skyAt(position(focus)).light).c_str());
            double e = glm::distance(position(focus), R[3]);
            if (host[3] < 0 && e > 1000) {
                double light = e / k::c_km; // seconds
                ui::row("From the Earth", "%s km", number(e).c_str());
                if (light < 60)
                    ui::row("Light time", "%.2f s", light);
                else
                    ui::row("Light time", "%.1f min", light / 60);
            }
            if (focus.kind == KBody) ui::row("Orbit speed", "%.2f km/s", glm::length(V[focus.index] - V[0]));
        }
        if (focus.kind == KStar) {
            auto &s = sky.stars[focus.index];
            ui::row("Distance", "%.2f light years", glm::length(s.pos) * 3.26156);
            ui::row("Temperature", "%.0f K", colourTemperature(s.bv));
            ui::row("Luminosity", "%s Suns", number(std::pow(10, (4.83 - s.absMag) / 2.5)).c_str());
        }
        if (deep) {
            ui::row("Speed of the Sun", "%.0f km/s", gal.circularVelocity(8.178));
            ui::row("Galactic year", "%.0f million years", 2 * k::pi / gal.omega(8.178) * 1000);
        }
        // What fell into what. The robot reads the last line.
        std::vector<std::string> stories = past;
        for (auto &c : eph.collisions(time())) stories.push_back(story(c));
        ui::remember("Collisions", std::to_string(stories.size()));
        if (!stories.empty() && !deep) {
            ui::title(app, "Collisions");
            for (auto &t : stories) ui::note(t.c_str());
            ui::remember("Last collision", stories.back());
        }
        if (focus.kind == KBody && !deep && tect.hasPanel(name)) {
            if (tect.panel(name, rotationOf(b, -1))) playing = true;
            if (tect.wantDate) seek(*tect.wantDate), playing = true;
            if (tect.wantRate) rate = *tect.wantRate;
            tect.wantDate.reset();
            tect.wantRate.reset();
        }
        double cd = cam.dist;
        ui::row("Camera distance", "%s",
                cd < 1e7          ? (number(cd, 4) + " km").c_str()
                : cd < 3e13 / 100 ? (number(cd / k::au_km, 4) + " au").c_str()
                                  : (number(cd / k::pc_km * 3.26156, 4) + " light years").c_str());
        ui::title(app, "Go to");
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputTextWithHint("##Find", "Find: planet, moon, star, asteroid...", search, 64,
                                     ImGuiInputTextFlags_EnterReturnsTrue))
            focusByName(search);
        int c = 0;
        for (const char *n : {"Sun", "Mercury", "Venus", "Earth", "Moon", "Mars", "Jupiter", "Saturn",
                              "Uranus", "Neptune", "Pluto", "Ceres"}) {
            if (c++ % 4) ImGui::SameLine();
            if (ImGui::Button(n, {68 * u, 0})) focusByName(n);
        }
        if (ImGui::BeginCombo("##Moons", "Moons")) {
            for (size_t i = 0; i < moons.size(); ++i)
                if (ImGui::Selectable((moons[i].name + " (" + moons[i].parent + ")").c_str()))
                    setFocus({KMoon, int(i)});
            ImGui::EndCombo();
        }
        if (ImGui::BeginCombo("##Comets", "Comets")) {
            for (size_t i = 0; i < comets.size(); ++i)
                if (ImGui::Selectable(comets[i].name.c_str())) setFocus({KComet, int(i)});
            ImGui::EndCombo();
        }
        if (ImGui::Button("Inner planets", {140 * u, 0})) {
            setFocus({KBody, 0});
            cam.wantDist = 4.2 * k::au_km;
            cam.pitch = .7;
        }
        ImGui::SameLine();
        if (ImGui::Button("Full solar system", {140 * u, 0})) {
            setFocus({KBody, 0});
            cam.wantDist = 75 * k::au_km;
            cam.pitch = .6;
        }
        if (ImGui::Button("Near stars", {140 * u, 0})) {
            setFocus({KBody, 0});
            cam.wantDist = 12 * k::pc_km;
        }
        ImGui::SameLine();
        if (ImGui::Button("Milky Way", {140 * u, 0})) {
            setFocus({KGalaxy, 0});
            cam.pitch = .95;
        }
        if (clock == Calendar) {
            ui::title(app, "Date");
            ImGui::SetNextItemWidth(130 * u);
            bool go = ImGui::InputText("##Date", dateText, 32, ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SetItemTooltip("Year, month and day. You can add a time: 2027-08-02 10:07");
            ImGui::SameLine();
            go |= ImGui::Button("Go to date");
            if (double t; go) {
                dateNote = "";
                if (!readDate(dateText, t))
                    dateNote = "This date does not exist. Write it in this form: 2027-08-02";
                else if (t < lo || t > hi)
                    dateNote = "The calculation covers the years 1800 to 2200.";
                else if (t < dateMin() || t > dateMax())
                    dateNote = "The calculation does not go to this date. See the text below.";
                else
                    seek(t);
            }
            if (*dateNote) ui::note(dateNote);
            if (dateMin() > lo + 1 || dateMax() < hi - 1)
                ui::note("Two objects are very near to each other. The calculation then needs very short "
                         "steps, thus the time slider has a smaller range.");
            if (ImGui::BeginCombo("##Special events", "Special events")) {
                // The name, the date in Universal Time, the object in the centre and its distance in km. Some
                // events start with a running clock.
                struct {
                    const char *n;
                    int y, m;
                    double d;
                    const char *f;
                    double dist;
                    bool run = false;
                } ev[] = {{"Solar eclipse, 2 August 2027", 2027, 8, 2.4215, "Earth", 26000},
                          {"Solar eclipse, 12 August 2026", 2026, 8, 12.74, "Earth", 26000},
                          {"Halley's comet, 1986", 1986, 2, 20, "1P/Halley", 6e7},
                          {"Halley's comet, 2061", 2061, 8, 5, "1P/Halley", 6e7},
                          {"Comet Hale-Bopp, 1997", 1997, 4, 1, "C/1995 O1", 1e8},
                          {"Planets on one side, 10 March 1982", 1982, 3, 10, "Sun", 1.2e10},
                          {"Apollo 11 on the Moon, 1969", 1969, 7, 20.845, "Moon", 9000},
                          {"Apophis near miss, 13 April 2029", 2029, 4, 13.78, "Earth", 150000, true}};

                for (auto &e : ev)
                    if (ImGui::Selectable(e.n)) {
                        jd = julianDate(e.y, e.m, e.d);
                        playing = e.run;
                        if (e.run) rate = .015;
                        focusByName(e.f);
                        cam.wantDist = e.dist;
                        dvec3 s = R[0] - position(focus);
                        if (focus.index || focus.kind)
                            cam.yaw = std::atan2(s.y, s.x) + (focus.kind == KComet ? 1.4 : .3);
                        if (jd == landingDate) {
                            // The Sun is low above the landing place. The camera is a little to its light
                            // side.
                            dvec3 d = landingPlace();
                            cam.yaw = std::atan2(d.y, d.x) + .35;
                            cam.pitch = std::asin(d.z);
                        }
                        snprintf(dateText, sizeof dateText, "%04d-%02d-%02d", e.y, e.m, int(e.d));
                    }
                ImGui::EndCombo();
            }
        }
        ui::title(app, "Laws and masses");
        newLaws |= ui::slide("Strength of gravity (1 = real)", &grav.gScale, .1, 3, "%.2f");
        ImGui::BeginDisabled(host[0] >= 0); // a different object swallowed the Sun
        newLaws |= ui::slide("Mass of the Sun (1 = real)", &sunMass, .1, 5, "%.2f");
        ImGui::EndDisabled();
        newLaws |= ImGui::Checkbox("General relativity", &grav.relativity);
        for (int i = 0; i < int(custom.size()); ++i) {
            ImGui::PushID(i);
            if (ImGui::Button(custom[i].name.c_str())) setFocus({KBody, known + i});
            ImGui::SameLine();
            if (ImGui::Button("Remove")) toRemove = i;
            ImGui::PopID();
        }
        if (ImGui::Button("Real solar system again", {-1, 0})) backToReality();
        ui::note("Make your own object in the Forge and put it in orbit here.");
        ui::title(app, "View");
        ImGui::Checkbox("Asteroids", &showAst);
        ImGui::SameLine();
        ImGui::Checkbox("Comets", &showComets);
        ImGui::SameLine();
        ImGui::Checkbox("Star names", &starNames);
        ui::slide("Star brightness", &starBright, .05, 10, "%.2f", true);
        ui::slide("Size of planets (1 = real)", &sizeBoost, 1, 1500, "%.0f", true);
        ui::slide("Light on the night side", &fillLight, 0, .3, "%.2f");
        ImGui::Checkbox("Clouds and haze", &showClouds);
        ImGui::SetItemTooltip("Switch it off to see the ground of Venus and Titan (radar and infrared maps)");
        ImGui::Checkbox("Glow of the Milky Way", &showGalaxy);
        ui::slide("Milky Way brightness", &galBright, .1, 5, "%.2f", true);
        ui::slide("Spiral arms", &arms, 0, 1, "%.2f");
        if (deep) {
            bool q = ui::slide("Mass of the dark halo (1 = real)", &gal.halo, 0, 3, "%.2f");
            q |= ui::slide("Mass of the disc (1 = real)", &gal.disc, 0, 3, "%.2f");
            if (q) buildGalaxy();
            static std::vector<float> f;
            f.clear();
            for (int i = 1; i <= 90; ++i) f.push_back(float(gal.circularVelocity(i * .2)));
            ImGui::PlotLines("##rc", f.data(), int(f.size()), 0, "orbit speed (km/s), 0 to 18 kpc", 0, 400,
                             {-1, 80});
            ui::note("Without the dark halo, the outer stars move more slowly. The measured curve is flat. "
                     "This is evidence for dark matter.");
        }
    }

    // Reads a date, and a time if there is one: 2027-08-02 10:07:30. Without a time, the clock goes to 10 h
    // Universal Time. false: this is not a date of the calendar.
    static bool readDate(const char *text, double &t) {
        int y, m, d, h = 10, min = 0, s = 0, used = 0;
        char a, b, more;
        if (sscanf(text, " %d%c%d%c%d %n", &y, &a, &m, &b, &d, &used) != 5 || a != b || !strchr("-/.", a))
            return false;
        if (text[used]) {
            int n = sscanf(text + used, "%d:%d:%d %c", &h, &min, &s, &more);
            if (n < 2 || n > 3 || h < 0 || h > 23 || min < 0 || min > 59 || s < 0 || s > 59) return false;
        }
        if (y < 1 || y > 9999 || m < 1 || m > 12 || d < 1 || d > 31) return false;
        t = julianDate(y, m, d + (h + min / 60. + s / 3600.) / 24);
        // Change the result back into a date. 30 February comes back as 2 March, thus it does not exist.
        int y2, m2, d2, h2, min2, s2;
        calendarDate(t, y2, m2, d2, h2, min2, s2);
        return y2 == y && m2 == m && d2 == d;
    }

    // Text that explains the overlays that are on.
    void overlayNote() override {
        if (app.ov.gravity)
            ui::note(
                deep ? "Gravity: the net is the potential of the galaxy."
                     : "Gravity: a deeper net shows a stronger gravitational potential. L1 to L5 are the "
                       "Lagrange points. The yellow circle is the Hill sphere: moons can stay inside it.");
        if (app.ov.magnetic)
            ui::note(deep ? "Magnetic: the field of the galaxy follows the spiral arms."
                          : "Magnetic: dipole field lines of the planet, which the solar wind bends. In a "
                            "wide view: the spiral field of the Sun.");
        if (app.ov.radiation)
            ui::note("Radiation: the solar wind and, near planets with a strong field, the radiation belts. "
                     "In a wide view: the habitable zone and the snow line.");
        if (app.ov.plates && !deep) {
            ui::note(
                "Plates: yellow = a ridge, where new sea floor grows. Red = a trench, where one plate sinks. "
                "The teeth point to the plate on top. Violet = two continents collide. Light blue = the "
                "plates slide past each other. Arrows: speed.");
            if (clock == Calendar)
                ui::note(
                    "Orange triangles = volcanoes. Dots = earthquakes since 1900: red = near the surface, "
                    "yellow = 70 to 300 km deep, blue = deeper.");
        }
    }
};

// Makes the scene "Universe".
ScenePtr makeUniverse(App &a) { return std::make_unique<UniverseScene>(a); }
} // namespace qc
