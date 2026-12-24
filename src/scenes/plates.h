// Plate tectonics in the solar system scene: the maps of the crust for the planet shader, the geological
// clock, the overlay with borders and arrows, and the menu. The physics is in core/tectonics.h.
#pragma once
#include "../core/tectonics.h"
#include "planet.h"
#include "scene.h"
#include <future>

namespace qc {
// Keeps the crust of one moment in two cube maps on the GPU: the number of each crust piece, and its height
// and age. A cube map is a texture with six square pictures. The shader reads it with a direction, thus there
// are no problems at the poles. A table has the rotation of each piece. The planet shader uses the rotation
// to find the place of today for each pixel, and reads the colour maps of today there.
class PlateMaps {
public:
    struct Corner { // one corner of a triangle
        vec3 place; // on the globe of today
        float plate, from, land;
    };

    struct Turn {
        vec4 back;   // rotation from the place now to the place of today, as x, y, z, w
        vec4 drift;  // rotation from the place now to the place in the map
        vec4 colour; // colour of the plate. a = 1: this crust did not exist at the start
    };

    ~PlateMaps();
    // Draws the published plate shapes for a time in the past. `turns` has one entry for each plate.
    void past(Renderer &r, const std::vector<Corner> &corners, std::vector<Turn> &turns,
              const PlateHistory &h, double age);
    // Draws the plates of today. The sea floor data come from the published model for the age 0.
    void today(Renderer &r, const std::vector<Corner> &crust, const std::vector<Corner> &plates,
               const std::vector<Turn> &turns);
    // Uses one frame of the force model. `turns` has one entry for each crust part.
    void film(std::shared_ptr<const PlateFrame> f, int gridSize, const std::vector<Turn> &turns);
    void apply(PlanetLook &p) const; // gives the maps to the planet painter

private:
    struct Pair { // two cube maps with the same size, and the table of the rotations
        GLuint id = 0, data = 0, table = 0;
        int n = 0;
    };

    void make(Pair &p, int n);
    void send(Pair &p, const std::vector<Turn> &t);
    void upload(std::unique_ptr<Mesh> &m, const std::vector<Corner> &corners);
    void outputs(bool numbers, bool values) const;
    void drawFaces(Renderer &r, const std::function<void(int)> &face);
    void arcs(const PlateHistory &h, double age);
    Pair drawn, filmed; // for the published shapes, for the force model
    bool useFilm = false;
    double drawnAge = -2; // the time in `drawn`. -1 = the plates of today, -2 = empty
    GLuint fbo = 0;
    std::shared_ptr<const PlateFrame> uploaded; // the frame that is on the GPU now
    std::unique_ptr<Shader> shapeS, arcS;
    std::unique_ptr<Mesh> crustM, plateM, arcM;
};

struct World; // values of a rocky planet, see plates.cpp

// The plates of one planet: data, clock, picture and menu.
class Tectonics {
public:
    explicit Tectonics(App &a);
    ~Tectonics();
    bool ready(bool wait = false); // the data are in memory. The first call starts to read them

    // ---- The geological clock. Times are in millions of years. Negative times are in the past.
    bool on = false;
    double time = 0, rate = 5;
    std::string body = "Earth"; // the planet with moving plates

    bool earth() const { return body == "Earth"; }

    double tMin() const { return earth() ? -1000 : 0; }

    double tMax() const { return 250; }

    void open(const std::string &planet, const mat3 &rotation); // starts the clock

    void close() { on = false; }

    void update(double dt, bool &playing);
    bool late() const; // the force model did not reach the selected time yet

    bool reading() const { // a thread still reads the data files
        return loading.valid() && loading.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
    }

    std::string timeText(double t) const;
    void moment(int number); // goes to a key moment, for example to Pangaea
    static int moments();

    // ---- The picture
    bool still = false;         // the globe does not turn, although the calendar runs
    bool sideLight = true;      // the light comes from the side of the camera
    mat3 axes{1};               // orientation of the globe while it does not turn
    std::optional<vec3> lookAt; // the camera must turn to this place (axes of the planet)

    bool holds(const std::string &planet) const { return (on || still) && planet == body; }

    void prepare(bool overlay);                              // updates the maps before the scene is drawn
    void look(const std::string &name, PlanetLook &p) const; // adds the plates to a planet
    void overlay(const View &v, dvec3 centre, const mat3 &rot, double radius, double jd,
                 double daysPerSecond);

    // ---- The menu
    bool hasPanel(const std::string &name) const;
    // `rotation` is the present orientation. The result is true when the user starts or stops the clock.
    bool panel(const std::string &name, const mat3 &rotation);
    std::optional<double> wantDate, wantRate; // the user asked for a date or a speed of the calendar

    struct Data; // the files, in the form that the program needs

private:
    struct Line { // a part of a plate border
        vec3 a, b;
        int type;
        float weight;
    };

    struct Arrow {
        vec3 at, move; // place, km per million years
    };

    struct Name {
        vec3 at;
        std::string text;
        float size;
    };

    double shown() const; // the time in the picture
    // Where was, or will be, a place of today? The result is false when its crust does not exist at this
    // time.
    bool placeAt(int spot, double t, vec3 &out) const;
    void startFilm();
    void buildOverlay(double t);
    void addTeeth(vec3 a, vec3 b, int side, float weight, double &rest);
    void panelEarth(bool mine, const mat3 &rotation, bool &changed);
    void panelOther(const World &w, bool mine, const mat3 &rotation, bool &changed);

    App &app;
    PlateMaps maps;
    std::shared_ptr<Data> data;
    std::future<std::shared_ptr<Data>> loading;
    PlateFilm film;
    std::string filmBody;      // planet of the film
    uint64_t seed = 1;         // selects one of many possible futures
    double pull = 1, drag = 1; // factors for the forces in the menu
    bool changes = true;
    std::string menuBody;        // the values below are for this planet
    double heat = 1, water = -1; // heat from the inside (1 = real), water in the rock (-1 = real)
    int follow = 0;              // number of the city in the menu
    std::vector<Line> lines;     // the overlay for the time `built`
    std::vector<Arrow> arrows;
    std::vector<Name> labels;
    std::vector<vec3> trail; // way of the city through the time
    double built = 1e300;
    int builtMode = 0;
    double trailEnd = -1; // the trail includes the future up to this time
    int trailSpot = -1;
    std::vector<PlateMaps::Turn> turns;
    int mode = 0; // see uPlates in planet.frag. 0 = no maps in this frame
};
} // namespace qc
