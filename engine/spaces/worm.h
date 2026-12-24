// The embryo of the worm Caenorhabditis elegans, from one cell to the young animal.
//
// Until minute 379, every cell follows its measured track (see physics/embryo.h). After that, no measurement
// exists here, and a simple model continues: the body becomes longer, it coils in the egg, and the young worm
// hatches and crawls. The space marks this part as a model.
#pragma once
#include "../physics/embryo.h"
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
    int selected = -1;   // number of the cell, or -1
    bool follow = false;

    struct Preset {
        const char *name, *info;
        double start;
    };

    static const std::vector<Preset> &presets();

    // ---- The times of the development, in minutes after the first division
    static constexpr double measured = 379; // the last minute with a measurement
    static constexpr double hatch = 740;    // the worm leaves the egg (14 hours after the egg is laid)
    double end_ = 900; // end of the slider. It grows while the worm crawls, thus the clock has no end

    int living() const { return int(live.size()); }

    int dead() const;
    std::string stage() const;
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

    double rateMax() const override { return 60; }

    vec3 background() const override { return {.008f, .013f, .024f}; }

    float nearPlane() const override { return float(std::clamp(cam.dist * .02, .05, 2.)); }

    void draw(const View &v) override;
    void click(const View &v, vec2 m) override;
    bool cancel() override;
    void describe(Properties &p) override;

private:
    // The body of the young worm: each cell keeps its place along the body and across it.
    struct Body {
        float along = 0; // 0 at the nose, 1 at the tail
        vec3 across{0};  // its place in the cross-section, micrometres
    };

    void makeBody();                       // reads the measured end state
    vec3 late(int i, double minute) const; // the place after the measurement
    double bodyLength(double minute) const;
    float bodyRadius(double minute) const;
    // Volume of the egg, cubic micrometres: an ellipsoid of 52 x 30 x 30 micrometres
    static constexpr double eggVolume = 24500;
    dvec3 axis(double along, double minute, vec3 *forward = nullptr) const; // the middle line of the worm

    std::vector<int> live;
    std::vector<Body> body;
    std::vector<int> bodyOf; // for each cell of `body`, its number in embryo.cell
    std::unique_ptr<Cells> painter;
    std::vector<CellBody> bodies;
    std::vector<vec4> walls;
    double shown = -1;    // the minute of the list `live`
    double autoDist = -1; // the camera distance that the scene set itself, or -1
};
} // namespace qc
