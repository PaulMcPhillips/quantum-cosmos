// Plate tectonics.
//   Past:    the published model of Mueller et al. (2022) moves the real plate shapes for 1000 million years.
//   Present: the plates, poles and borders of Bird (2003), "PB2002".
//   Future and other planets: PlateWorld calculates the forces on each plate and moves it.
// All positions are unit vectors: x = longitude 0 on the equator, z = north pole. Times are in millions of
// years (Ma). Speeds are in km per million years, which is the same number as mm per year.
#pragma once
#include "../core/util.h"
#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <glm/gtc/quaternion.hpp>

namespace qc {
using glm::dquat;
using glm::dvec2;
using glm::vec2;

dvec3 onGlobe(double lon, double lat); // degrees -> unit vector
dvec2 lonLat(dvec3 p);                 // unit vector -> degrees

// The types of plate borders.
enum BorderType { BorderOther, BorderRidge, BorderTrench, BorderCollision, BorderTransform };

struct PlateBorder {
    int type = BorderOther;
    int side = 0;           // for a trench, the plate on top is at the 1 = left, 2 = right side of the line
    std::vector<vec3> line; // unit vectors
};

// A piece of the crust of today. It moves together with one plate.
struct PlateShape {
    int plate = 0;          // index in PlateHistory::ids
    bool land = false;      // continent (also below the sea) or ocean floor
    float from = 0;         // the crust exists since this time (Ma before today)
    std::vector<vec3> ring; // the outline
    vec3 centre;            // for a fast test: all points are inside a cone around this direction
    float reach = -1;       // cosine of the half angle of the cone
};

// Is the point inside the outline? The function adds the angles of all sides, seen from the point.
bool insideRing(const std::vector<vec3> &ring, vec3 p);

// Cuts an outline into triangles ("ear clipping"). The result is a list of point numbers, three for each
// triangle.
std::vector<uint32_t> triangulate(const std::vector<vec3> &ring);

// The published motion of the last 1000 million years.
class PlateHistory {
public:
    bool load(const std::string &folder);
    // Rotation of a plate from its place of today to its place `age` million years ago.
    dquat rotation(int plate, double age) const;
    // The piece of crust that covers a place at this age, or -1 for ocean floor that no longer exists.
    int shapeAt(dvec3 p, double age) const;
    const std::vector<PlateBorder> &borders(double age) const; // for the nearest 5 million years
    int index(int id) const;                                   // plate number of the model -> index

    std::vector<int> ids;
    std::vector<PlateShape> shapes;
    double oldest = 1000;

private:
    struct Row { // "At this age, the plate is rotated by q relative to the plate `fixed`."
        double age;
        dquat q;
        int fixed;
    };

    dquat relative(int plate, double age, int &fixed) const;
    std::vector<std::vector<Row>> rows; // for each plate, in the order of time
    std::vector<std::vector<PlateBorder>> lines;
};

// The plates of today with their measured motion.
struct Plate {
    std::string code, name;
    dvec3 spin{0};   // rotation vector in radians per million years, relative to the mean of all plates
    double area = 0; // part of the surface of the Earth
};

struct PlateStep { // one short part of a plate border
    vec3 a, b;
    std::string plates, type; // for example "AF-AN" and "OSR"
    float speed, azimuth, height, age;
    int kind; // BorderType
};

class PlatesNow {
public:
    bool load(const std::string &folder);
    int plateAt(dvec3 p) const;               // -1 when no outline contains the point
    dvec3 velocity(int plate, dvec3 p) const; // km per million years
    std::vector<Plate> plates;
    std::vector<PlateShape> shapes; // `plate` is the index in `plates`
    std::vector<PlateStep> steps;
};

// Six square grids on the faces of a cube, projected to the sphere. The cells have almost the same size.
// The order of the faces is the same as in an OpenGL cube map, thus the GPU can read the data directly.
struct CubeGrid {
    explicit CubeGrid(int n);
    int n, cells;
    std::vector<vec3> centre;
    std::vector<float> area;                            // steradian
    std::vector<std::array<int, 4>> next;               // the four neighbours
    int at(vec3 p) const;                               // the cell that contains a direction
    vec3 direction(int face, double u, double v) const; // u, v = -1 to 1 on the face
};

// Heights that follow from the weight balance of the crust on the mantle ("isostasy").
double oceanDepth(double age); // m below sea level for sea floor of this age (GDH1, Stein and Stein 1992)
double landHeight(double thickness); // m above sea level for continental crust of this thickness in km
double landThickness(double height); // the inverse function

// Can the plates of a planet move? The pull of a sinking plate must be larger than the friction at its
// border.
struct PlateBudget {
    double plateThickness; // km: conductivity x temperature difference / heat flow
    double friction;       // water makes minerals weak: 0.6 for dry rock, 0.06 for wet rock
    double pull, resist;   // N for each metre of the border
    double ratio;          // more than 1: plate tectonics is possible
};

PlateBudget plateBudget(double heatFlow, double surfaceK, double mantleK, double mantleDepthKm,
                        double gravity,
                        double water); // heat flow in W/m2, water 0 = dry, 1 = as much as the Earth

// One moment of the force model. It is small, thus the program can keep the complete film in memory.
struct PlateFrame {
    float time = 0;
    // One value for each cell of the grid:
    std::vector<uint8_t> id;      // number in `parts`
    std::vector<int16_t> height;  // mean height in m
    std::vector<int16_t> change;  // change of the height since the start in m. New crust: 0
    std::vector<uint8_t> age;     // age of the sea floor in Ma, 255 = continent
    std::vector<uint8_t> volcano; // 0 = quiet, 255 = very active

    struct Part {       // crust that moved together since the start
        glm::quat back; // position now -> position at the start (or on the plate, for new crust)
        uint8_t plate;
        bool fresh; // new crust from a ridge
    };

    std::vector<Part> parts;

    struct Mover {  // one plate
        int serial; // each plate has its own number in the complete film
        glm::quat turn;
        vec3 spin; // radians per million years
        float cover;
    };

    std::vector<Mover> plates;

    struct Mark { // a short part of a border
        vec3 mid, across;
        float length, opening; // km, km per million years
        uint8_t type, side; // BorderType. side: 1 = the plate on the side of -across is on top, 2 = the other
    };

    std::vector<Mark> marks;
    float speed = 0, created = 0, dry = 0,
          highest = 0; // mean speed, new sea floor in km2 per year, land part, m
};

// Moves plates with forces. Forsyth and Uyeda (1975) describe the forces, Turcotte and Schubert the formulas.
// Units: 1 TN/m = 10^12 newton for each metre of a plate border. This is the usual size of these forces.
class PlateWorld {
public:
    // The strength of each force. The values fit the measured motion of the plates of today (see the tests).
    struct Forces {
        double slab = 27;     // TN/m: the weight of a full slab of 80 Ma old sea floor
        double slabDrag = .2; // TN/m for each km/Ma: the mantle slows the sinking slab
        double ridge = 3.4;   // TN/m: new sea floor is high and slides down to the old sea floor
        double suction = 3.2; // TN/m: the sinking slab also pulls the upper plate to the trench
        double drag = 8.7e-6; // TN/m for each km of plate and each km/Ma: friction on the soft mantle layer
        double landDrag = 3.2e-5; // the same below continents. Their deep roots reach into harder rock
        double friction = 6.8;    // TN/m at faults and trenches
        double collision = .63;   // TN/m for each km/Ma when two continents meet
        double mountain = .2;     // TN/m for each km of thick crust: high mountains push back
    };

    struct Settings {
        double radius = 6371;  // km
        double gravity = 9.81; // m/s2
        double pull = 1;       // factor for the weight of the slabs (1 = Earth)
        double drag = 1;       // factor for the viscosity of the mantle (1 = Earth)
        bool changes = true;   // continents can break, plates can weld together and new trenches can start
        bool earth = false;    // use the names of the continents of the Earth in the events
        Forces f;
    };

    // Start conditions for one cell of the surface.
    struct Cell {
        int plate = 0;
        float land = 0; // thickness of the continental crust in km. 0 = ocean floor
        float age = 0;  // age of the ocean floor in Ma
    };

    // `slabs`: pairs of plates {sinks, stays on top} that already have a full slab at the start.
    PlateWorld(std::shared_ptr<const CubeGrid> grid, Settings s, const std::vector<Cell> &start,
               std::vector<dvec3> spins, uint64_t seed = 1,
               const std::vector<std::pair<int, int>> &slabs = {});

    void step(double dt); // dt in million years. Use steps of 0.5 or less
    void solveSpins();    // finds the rotation of all plates from the balance of the forces

    struct Crust {       // one piece of crust. It keeps its place on its plate
        int plate, cell; // the cell is in the axes of the plate, not in the axes of the planet
        float land;      // thickness of continental crust in km. 0 = ocean floor
        float born;      // time when the crust came from a ridge. Negative: before the start
        float first;     // land thickness at the start, to know how much a mountain has grown
        float volcano;   // recent volcanic activity, 0 to 1
        uint8_t origin;  // number in `origins`, or 255 for crust that did not exist at the start
    };

    struct Edge { // a part of a plate border: the line between two cells
        int a, b; // plates
        int cellA, cellB;
        vec3 mid;      // position
        vec3 across;   // direction from plate a to plate b
        float length;  // km
        int type;      // BorderType
        int under;     // the plate that sinks, or -1
        float opening; // km per million years. Negative = the plates come together
    };

    struct Event {
        double time;
        vec3 place; // on the planet
        std::string text;
    };

    static constexpr int most = 63; // the largest number of plates
    double time = 0;
    Settings set;
    std::shared_ptr<const CubeGrid> grid;
    std::vector<Crust> crust;
    std::vector<dquat> turn; // axes of each plate -> axes of the planet
    std::vector<dvec3> spin; // radians per million years
    std::vector<int> top;    // for each cell of the planet: the crust that is visible
    std::vector<dquat>
        origins; // axes of the plate -> place at the start. More than one after plates weld together
    std::vector<Edge> edges;
    std::vector<Event> events;
    double created = 0, consumed = 0; // km2 of ocean floor per year, new at ridges and lost at trenches
    double fromMantle = 0;            // km3 of continental crust that is new in total

    double landVolume() const;     // km3 of continental crust
    int plates() const;            // number of plates that exist
    double speed(int plate) const; // mean speed in km per million years
    double cover(int plate) const; // part of the surface

    double slabLength(int under, int over) const { return slab[under * most + over]; }

    bool isLand(const Crust &c) const { return c.land > 15; }

    double heightOf(const Crust &c) const; // metres above the sea of the start
    PlateFrame frame() const;
    dvec3 startOf(const Crust &c) const; // place on the planet at the start (only for crust with an origin)

private:
    void locate();              // which crust is visible in each cell of the planet
    void findEdges();           // plate borders, their direction and their type
    void sink(double dt);       // removes sea floor in trenches and folds continents
    double fillGaps();          // new sea floor at ridges. The result is its area in steradian
    void spread();              // very thick crust flows to the sides
    void mountains(double dt);  // volcanoes and erosion
    void reorganise(double dt); // new plates and welded plates
    void weld(int from, int to);
    int split(int plate, const std::vector<char> &side); // moves the marked crust to a new plate
    bool rift(int plate);
    bool newTrench(int plate);
    int freePlate() const;
    std::string nameNear(int plate, dvec3 place) const; // name of the land of a plate near a place
    bool heavier(const Crust &a, const Crust &b) const; // does crust a sink below crust b?
    int addCrust(int cell, int plate, float land, float born, uint8_t origin);
    void removeCrust(std::vector<char> &dead);
    std::vector<std::vector<int>>
        slot;                    // for each plate and cell of the plate: the number of the crust, or -1
    std::vector<int> place;      // for each crust: the cell of the planet below its centre
    std::vector<double> area;    // for each plate: steradian
    std::vector<double> slab;    // for each pair of plates: length of the sinking slab in km
    std::vector<double> contact; // for each pair of plates: duration of a slow collision in Ma
    std::vector<double> quiet;   // for each plate: time since the last large change
    std::vector<int> serial;     // for each plate: its own number, also after the place is used again
    int lastSerial = 0;
    Rng rng;
};

// Name of the continent or region at a place of today, for example "South America".
std::string regionName(dvec3 today);

// The conditions on the Earth in the past. The values are approximate, because the measurements from old rock
// have large errors. They are sufficient for a picture.
struct Climate {
    double sea;                // sea level in m above the level of today
    double iceNorth, iceSouth; // latitude in degrees where the ice starts. 91 = no ice, 0 = ice everywhere
    double plants;             // 0 = bare rock, 1 = plants cover the land
};

Climate pastClimate(double age);     // age in Ma before today
const char *periodName(double time); // name of the geological period. Negative times are in the past.

// Heights of the Earth in metres, one value for each 0.5 degree (NOAA ETOPO1).
class EarthHeights {
public:
    bool load(const std::string &folder);
    double at(dvec3 p) const;

private:
    std::vector<uint16_t> v; // metres + 32768
};

// The Earth of today as the start of the force model: measured plates, ages, heights and trenches.
struct EarthStart {
    std::vector<PlateWorld::Cell> cells;
    std::vector<dvec3> spins;
    std::vector<std::pair<int, int>> slabs; // {plate that sinks, plate on top}
};

// When `quit` becomes true, the function returns early. Its result is then not complete.
EarthStart earthToday(const CubeGrid &g, const PlatesNow &now, const PlateHistory &past,
                      const EarthHeights &h, const std::atomic<bool> *quit = nullptr);

// Calculates the future in a background thread, and keeps one frame for each 2 million years.
class PlateFilm {
public:
    ~PlateFilm() { stop(); }

    // `make` prepares the planet in the second thread. It can stop early when its argument becomes true.
    void start(std::function<std::unique_ptr<PlateWorld>(const std::atomic<bool> &quit)> make, double end);
    void stop();

    bool running() const { return worker.joinable(); }

    double ready() const { return done; } // the frames up to this time exist

    // The two frames around a time. `first` is empty when there is no frame yet.
    std::pair<std::shared_ptr<const PlateFrame>, std::shared_ptr<const PlateFrame>> around(double time) const;
    std::vector<PlateWorld::Event> events() const;

private:
    std::thread worker;
    std::atomic<bool> quit{false};
    std::atomic<double> done{0};
    mutable std::mutex lock;
    std::vector<std::shared_ptr<const PlateFrame>> frames;
    std::vector<PlateWorld::Event> story;
};

// Start conditions for a planet without known plates: `count` plates with random shapes.
std::vector<PlateWorld::Cell> randomPlates(const CubeGrid &g, int count, uint64_t seed);
// The same planet, ready to move: each plate gets a first push of 40 mm per year in a random direction.
// Without the push, no border opens or closes. Then no plate sinks, and no force can start.
std::unique_ptr<PlateWorld> randomWorld(std::shared_ptr<const CubeGrid> g, PlateWorld::Settings s, int count,
                                        uint64_t seed);
} // namespace qc
