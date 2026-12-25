// The embryo of the worm Caenorhabditis elegans, from one cell to the young animal.
//
// Until minute 379, every cell follows its measured track (see physics/embryo.h). After that, no measurement
// exists here, and a simple model continues: the body becomes longer, it coils in the egg, and the young worm
// hatches and crawls. The space marks this part as a model.
#pragma once
#include "../core/steady.h"
#include "../physics/embryo.h"
#include "../physics/lifecycle.h"
#include "../render/cells.h"
#include "../world/space.h"

namespace qc {
class WormSpace : public Space {
public:
    explicit WormSpace(Engine &e) : Space(e) {}

    Embryo embryo;
    int preset = 0;
    int colours = 0;     // 0 kinds of tissue, 1 the 8 families, 2 divisions, 3 one cell and its children
    double clock = 0;    // minutes after the first division
    double cut = 1;      // 1 = closed, 0 = open to the middle
    bool shell = true;   // show the egg
    bool tracks = false; // show the path of each cell
    Steady still;        // the mean place of each cell, for the "Steady shape" setting
    int selected = -1;   // number of the cell, or -1
    bool follow = false;

    struct Preset {
        const char *name, *info;
        double start;
    };

    static const std::vector<Preset> &presets();

    // ---- The times of the development, in minutes after the first division
    static constexpr double measured = 379;         // the last minute with a measurement
    static constexpr double hatch = WormLife::hatch; // the worm leaves the egg, 14 hours
    // The slider holds the whole life: the egg, four larvae, the adult that lays eggs, and old age.
    // A worm of this kind lives about 19 days after it hatches.
    static constexpr double end_ = WormLife::death;

    // How many cells the worm has now. In the egg it is the measured list; after that it is the body,
    // which grows from 558 cells at hatching to about 2000 in the adult, gonad included.
    int living() const { return clock >= measured ? bodyNow(clock) : int(live.size()); }

    int dead() const;
    int bodyNow(double minute) const; // how many cells of `body` exist at this minute
    std::string stage() const;

    // ---- The stages of the story, for the "Stages" setting of Space::motion. These are the eight
    // moments that a book on this worm names: the egg, the body built, hatching, the four moults, and
    // the adult that lays its eggs.
    int stageCount() const override { return 8; }
    const char *stageName(int i) const override;
    bool stageDone(int i) const override;
    static double stageTime(int i);

    // ---- The rebuild: the worm comes apart and its cells build a person
    void startRebuild();
    void endRebuild(); // back to the worm, with the camera as it was

    bool rebuilding() const { return rebuildT >= 0; }

    Rebuild rebuild;
    double rebuildT = -1; // seconds since the button, or -1 when the rebuild does not run
    // How many units of the scene make one metre. The worm is a millimetre long and a person is 1.75
    // metres tall, thus the person must be drawn smaller than life or nothing else would fit. The
    // number is small enough that a park thirty kilometres across still fits in a float.
    static constexpr float kHuman = 150;
    void select(int cell);
    int find(const std::string &tree) const;

    // ---- Space
    const char *name() const override { return "Worm"; }

    const char *scale() const override { return "10\u207b\u2074 m"; }

    const char *info() const override { return presets()[preset].info; }

    double metre() const override { return 1e-6; }

    double second() const override { return 60; }

    double reach() const override { return 90; }

    void choose(int i) override;
    void start() override;
    void update(double dt) override;

    double now() const override { return clock; }

    double tMax() const override { return end_; }

    void seek(double t) override { clock = std::clamp(t, 0., end_); }

    std::string timeText(double t) const override;
    std::string rateText() const override;

    double rateMin() const override { return .2; }

    // Three thousand minutes a second: the whole life of the worm runs in about ten seconds. The
    // slowest rate still shows single divisions, thus one scene covers both ends.
    double rateMax() const override { return 3000; }

    // Space is almost black. The park has a sky, thus the background changes with the rebuild.
    vec3 background() const override {
        const float d = parkFade();
        return glm::mix(vec3(.008f, .013f, .024f), vec3(.21f, .35f, .55f), d);
    }

    float nearPlane() const override { return float(std::clamp(cam.dist * .02, .05, 2.)); }

    void draw(const View &v) override;
    void click(const View &v, vec2 m) override;
    bool cancel() override;
    void describe(Properties &p) override;

private:
    // The body of the young worm. A cell keeps its place as parts of the body, not as lengths: the
    // worm becomes five times longer in its life, and the parts then grow with it.
    struct Body {
        float along = 0; // 0 at the nose, 1 at the tail
        float ring = 0;  // 0 at the middle line, 1 at the skin
        float angle = 0; // around the body, radians. 0 is the back, pi is the belly
        int kind = 0;    // Embryo::Kind, the work that the cell does
        double born = 0; // the minute when the cell appears. Cells of the egg carry 0
        float size = 1;  // its radius, as a part of the usual radius of a cell
    };

    void makeBody();                  // reads the measured end state
    void growBody();                  // adds the cells that are born after hatching
    vec3 late(int i, double minute) const; // the place after the measurement
    double bodyLength(double minute) const;
    float bodyRadius(double minute) const;
    // Volume of the egg, cubic micrometres: an ellipsoid of 52 x 30 x 30 micrometres
    static constexpr double eggVolume = 24500;
    dvec3 axis(double along, double minute, vec3 *forward = nullptr) const; // the middle line of the worm

    std::vector<int> live;
    std::vector<Body> body;
    std::vector<int> bodyOf; // for each cell of `body`, its number in embryo.cell
    void drawFigure(const View &v); // the cells on their way, and the person at the end
    void drawPark(const View &v);   // the ground, the trees and the ship in the distance
    void drawPanel(const View &v);  // the square in the corner with the cutaway
    void wallsFor(int n);           // which cells touch, with a row of boxes along the body
    float parkFade() const;         // 0 in space, 1 in the park

    std::vector<Rebuild::Speck> specks;
    std::unique_ptr<Cells> painter;
    std::vector<CellBody> bodies;
    std::vector<vec4> walls;
    std::vector<uint8_t> kinds; // the group of each cell, for Cells::melt
    // A row of boxes along the body, so that the search for touching cells stays cheap. `order` holds
    // the cells sorted by their place along the worm, `start` the first cell of each box.
    std::vector<int> order, boxStart;
    double shown = -1;    // the minute of the list `live`
    double autoDist = -1; // the camera distance that the scene set itself, or -1
};
} // namespace qc
