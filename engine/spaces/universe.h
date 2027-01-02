// The real solar system, 109 000 real stars and the Milky Way.
// All positions are double precision, in kilometres, relative to the centre of mass of the solar system.
#pragma once
#include "../render/draw.h"
#include "../render/flatdisc.h"
#include "../render/planet.h"
#include "../render/plates.h"
#include "../render/seasonmap.h"
#include "../render/weathermap.h"

namespace qc {
// One continuous scene from the surface of a moon to the full galaxy. Near the Sun, the clock is a
// calendar. Farther away than 120 pc, the clock counts millions of years. The third clock is for the plate
// tectonics of one planet. While it runs, the calendar stands still. The fourth clock counts the hours of the
// fall of the flat Earth.

class UniverseSpace : public Space {
public:
    // true: the scene holds only the Earth, the Moon and the Sun, for a picture of the Earth alone. It has no
    // other planets, moons, asteroids, comets and no galaxy. Set it before start(). The planets still pull on
    // the Earth in the calculation of the orbits: this costs almost nothing, and it keeps the dates of the
    // eclipses right.
    bool alone = false;

    // false: the scene does not show this body. Apophis stays, because it flies past the Earth in 2029.
    bool shows(int body) const {
        return !alone || body == 0 || body == 3 || body == 4 || body >= known ||
               bodies[body].name == "Apophis";
    }

    // The clocks: calendar (days per second), plates and galaxy (million years per second), and the fall of
    // the flat Earth (hours per second)
    enum Clock { Calendar, Geology, Galaxy, Fall };

    // What the camera looks at: the type of object and its number in the list of this type.
    enum Kind { KBody, KMoon, KComet, KAsteroid, KStar, KGalaxy };

    struct Focus {
        Kind kind = KBody;
        int index = 3;
    };

    PlanetPainter planet;
    WeatherMaps weather;  // the model of the air of the bodies that are near, see render/weathermap.h
    double weatherJd = 0; // the date at the last frame: the difference drives the weather
    SeasonMap season;     // the snow and the ice of the Earth, see render/seasonmap.h

    // The year view: one year of the Earth in 45 seconds.
    //
    // At this speed the real Earth turns eight times in a second, and the eye sees only flicker. Here it
    // turns only once in the whole year. Thus the same side always looks at the Sun, as in a film with one
    // picture for each day at noon. The camera goes round the Sun with the Earth. The axis always points to
    // the same stars, thus in this view it leans to the Sun in June and away from it in December. This is the
    // cause of the seasons.
    struct YearView {
        bool on = false;
        double from = 0;    // the date at its start
        double startAt = 0; // the direction of the star at its start, see sunWay()
        double sunAt = 0;   // the direction of the star in the last picture
        // The clock before the view. It comes back at the end.
        bool playing = true, followZoom = true;
        double rate = .02;
    } year;

    static constexpr double kYearRate = 8; // days in one second

    // The flat Earth: a disc of rock with the mass of the Earth and a wall of ice at its edge. First
    // something unknown holds it in shape, and the calendar runs. Then the player lets it go, and the laws of
    // physics say what happens. See physics/flatearth.h.
    struct Flat {
        bool on = false, falling = false;
        double time = 0;   // hours after the release
        double since = 0;  // the date of the release
        double before = 0; // the date before the button, when the button moved the calendar. Else 0
        bool turns = true; // the disc turns once in a day, as the Earth does
        // The camera looks at this place, in the axes of the disc, km. It glides there.
        dvec3 aim{0}, aimNow{0};
        int view = 0;     // 0 the whole disc, 1 the wall of ice, 2 from the side
        double angle = 0; // the turn of the disc in the last picture, for the camera at the wall
        std::unique_ptr<LiveFall> fall;
        std::unique_ptr<FlatDisc> picture;
    } flat;

    void flatten();          // the button "Flat Earth"
    void release();          // nothing holds the disc any more
    void holdAgain();        // back to the disc before its fall
    void roundAgain();       // the real Earth comes back
    void flatView(int view); // see Flat::view
    dmat3 flatAxes() const;  // from the axes of the disc to the axes of the scene

    bool flatHere() const { return flat.on && !deep && host[3] < 0; }

    double flatRadius() const; // km, half of its largest size now
    void drawFlat(const View &v, dvec3 pos);

    // Starts the year view. `middle` is the longitude in the middle of the picture in degrees, and `pitch`
    // the angle of the camera above the plane of the orbit, radians.
    void watchYear(double middle, double pitch);
    // Ends it and gives the old speed of the clock back. Everything that chooses a new object, a new date or
    // a new clock calls it first. `button` = the user ended the view itself, and a clock that stood still
    // before then stands still again.
    void endYear(bool button = false);
    bool cancel() override; // the key Esc ends the year view and the flat Earth
    // The direction from the Earth to its star, an angle in the plane of the orbit, radians. This is the Sun,
    // but the player can put other stars beside it. Then it is the mean direction, see Sky::way.
    double sunWay() const;
    // The longitude on the globe of the Earth at which this star stands highest now, radians
    double noonAt() const;
    // Moves the clock by less than one day, thus the globe shows another side
    void turnGlobe(double days);
    // The date that gives the globe of the Earth its turn on the screen. It is the date of the calendar, but
    // not in the year view: there the globe turns with the direction of its star.
    double turnDate() const;
    // Goes to the date `t`, and the camera goes round the star with the Earth. Thus the same side of the
    // Earth stays in the light and in the picture. For this, the clock can go some more minutes to or fro.
    void seekSameSide(double t);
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
    int made = 0; // objects that the player has made so far. The next one gets the next number
    std::optional<CustomBody> toAdd; // update() adds this object when the calculation is ready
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
    double rebasedAt = -1e300; // date of the last new start of the calculation
    int clock = Calendar;
    double rates[4] = {.02, 5, 5, .07};
    Tectonics tect{engine};
    bool deep = false, showAst = true, showComets = true, showGalaxy = true, starNames = false,
         ready_ = false, late = false;
    Focus focus;
    // The difference between the old and the new target. It becomes smaller, thus the camera glides.
    dvec3 shift{0};
    double glide = 5; // how fast it becomes smaller, 1/s
    double starBright = 1, galBright = 1, arms = 1, sizeBoost = 1, fillLight = 0;
    bool showClouds = true;
    LightMeter eye;
    dvec3 sunG{-8.178, 0, .0208};
    using Space::Space;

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
        // The mean direction to all stars. Each star counts with its light. Beside two similar stars the
        // brightest one changes some times in a month, but this direction never jumps.
        dvec3 way{0};
    };

    // The lunar module of Apollo 11 landed on 20 July 1969 at 20:17 Universal Time, at the latitude 0.674 and
    // the longitude 23.473 degrees. The result is the direction from the centre of the Moon.
    static inline const double landingDate = julianDate(1969, 7, 20.845);

    const char *name() const override { return "Universe"; }

    const char *scale() const override { return "10\u2076 - 10\u00b2\u00b9 m"; }

    // Units: km. The clock counts days, or million years.
    double metre() const override { return 1000; }

    double second() const override {
        return deep ? 1e6 * k::year : clock == Calendar ? k::day : clock == Fall ? 3600 : 1e6 * k::year;
    }

    const char *info() const override;
    void start() override;
    void restart() override;
    void backToReality();
    void realSystem();

    // The present date in seconds, as the N-body calculation counts them.
    double time() const { return (jd - k::epoch) * k::day; }

    void launch(double t);
    void rebase();
    void locate();

    // The dates that the clock can show. If two objects are very near to each other, the calculation needs
    // very short steps. It then ends before the year 2200, because the memory is not unlimited.
    double dateMin() const { return std::max(lo, k::epoch + eph.firstTime() / k::day); }

    double dateMax() const { return std::min(hi, k::epoch + eph.lastTime() / k::day); }

    // The body with the mass of the Sun: the Sun, or an object that swallowed it.
    int centre() const { return host[0] < 0 ? 0 : host[0]; }

    void changeSystem();
    void erase(int i, int heir);
    void addCustom(const CustomBody &c);
    void answerPlates();
    static std::string the(const std::string &n);
    std::string story(const Ephemeris::Collision &c) const;
    void showAsteroids();

    // ---- The objects of the player and the real bodies
    // The name for the tables with the data of the real bodies: maps, text, plates. An own object can have
    // the name "Mars", but it must not get the maps and the moons of Mars.
    std::string key(int body) const { return body < known ? bodies[body].name : "own: " + bodies[body].name; }

    std::string key(Focus f) const { return f.kind == KBody ? key(f.index) : focusName(f); }

    // The own object with this body number, or null.
    const CustomBody *own(int body) const { return body >= known ? &custom[body - known] : nullptr; }

    bool moonExists(int m) const;
    Sky skyAt(dvec3 p) const;
    std::vector<Mass> masses() const; // all bodies that still exist, for yearOf()
    void buildGalaxy();

    // ---- time
    double now() const override {
        return deep ? gyr * 1000 : clock == Geology ? tect.time : clock == Fall ? flat.time : jd;
    }

    double tMin() const override {
        return deep ? -1000 : clock == Geology ? tect.tMin() : clock == Fall ? 0 : dateMin();
    }

    double tMax() const override {
        return deep               ? 1000
               : clock == Geology ? tect.tMax()
               : clock == Fall    ? LiveFall::kEnd / 3600
                                  : dateMax();
    }

    void selectClock();
    void choose(int number) override;
    void turnCamera();
    void seek(double t) override;
    std::string timeText(double t) const override;
    std::string rateText() const override;

    double rateMin() const override {
        return clock == Calendar ? 1 / 86400. : clock == Fall ? 1 / 3600. : .1;
    }

    double rateMax() const override {
        return clock == Calendar ? 3652.5 : clock == Geology ? 100 : clock == Fall ? 1 : 500;
    }

    double viewPeriod() const override;

    bool busy() const override;
    bool growing() const override;
    dvec3 bodyPos(int i) const;
    int bodyIndex(const std::string &n) const;
    dvec3 position(Focus f) const;
    double radius(Focus f) const;
    std::string focusName(Focus f) const;
    void setFocus(Focus f, bool jump = false);
    bool focusByName(std::string q, bool jump = false);

    // The near plane must be in front of the surface of the object that you look at.
    float nearPlane() const override {
        // The disc is much wider than the ball. Thus the camera can be far from its middle and near to its
        // edge.
        const double free = flatHere() ? cam.dist * .05 : cam.dist - radius(focus);
        return float(std::clamp(free * .1, .05, 1e8));
    }

    vec3 background() const override { return {0, 0, 0}; }

    void update(double dt) override;
    mat3 rotationOf(const BodyInfo *b, int moon) const;
    dmat3 axesOf(const BodyInfo &b) const;
    // The real tilt of the axis against the orbit, degrees. 0 when nobody knows it
    double tiltOf(int body) const;
    void drawBody(const View &v, const std::string &nm, dvec3 pos, double rad, const BodyInfo *b, int moon,
                  const CustomBody *cb);
    void meter(const View &v);
    void tag(const View &v, dvec3 p, const std::string &text, Ink colour, float dy = 0) const;
    void draw(const View &v) override;
    void bodiesDraw(const View &v);
    dvec3 landingPlace() const;
    void comet(const View &v, int id);
    void paths(const View &v);
    void flyby(const View &v, int body, vec4 colour);
    int focusPlanet() const;
    void overlays(const View &v);
    void deepOverlays(const View &v, dvec3);
    void click(const View &v, vec2 m) override;
    static bool readDate(const char *text, double &t);
};
} // namespace qc
