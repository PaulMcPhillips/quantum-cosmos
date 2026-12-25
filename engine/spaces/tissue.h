// Cells build a tissue and an embryo (see physics/tissue.h).
#pragma once
#include "../physics/tissue.h"
#include "../render/cells.h"
#include "../world/stepped.h"

namespace qc {
class TissueSpace : public Stepped<Tissue::State> {
public:
    using Stepped::Stepped;
    Tissue tissue;
    int preset = 0;
    int colours = 0;       // 0 kinds, 1 families, 2 outer sides, 3 divisions
    double cut = 1;        // 1 = closed, 0 = open to its middle, -1 = all cells are away
    double clear = 0;      // 1 = only the nuclei are visible
    bool arrows = false;   // show the outer side of each cell
    double heat = .0025;   // random motion of the cells
    uint32_t selected = 0; // Tissue::Cell::id, 0 = none

    struct Preset {
        const char *name, *info;
    };

    static const std::vector<Preset> &presets();
    const char *stage() const; // the step of the development, as a text

    // ---- The tools
    void kill(uint32_t id);   // a laser destroys one cell
    void divide(uint32_t id); // this cell divides now
    void mutate(uint32_t id); // this cell forgets the rules: a tumour
    int count(int kind) const;

    // One unit of length is the radius of a cell, 5 micrometres.
    const char *name() const override { return "Tissue"; }

    const char *scale() const override { return "10\u207b\u2074 m"; }

    const char *info() const override { return presets()[preset].info; }

    double metre() const override { return 5e-6; }

    double second() const override { return 60; }

    double reach() const override { return 22; }

    Tissue::State &state() override { return tissue.s; }

    // One time unit of the model is 0.1 minutes. With it, the embryo folds in about 6 hours, as a sea urchin does.
    static constexpr double unitMinutes = .1;

    double stateTime() const override { return tissue.s.time * unitMinutes; }

    double stepSize() const override { return Tissue::dt * unitMinutes; }

    void advance(int n) override;
    void restored() override;
    void choose(int i) override;
    void start() override;
    std::string timeText(double t) const override;
    std::string rateText() const override;

    double rateMin() const override { return .1; }

    // Enough to watch a tissue grow, fold and heal from end to end in one run.
    double rateMax() const override { return 3000; }

    vec3 background() const override { return {.010f, .017f, .030f}; }

    float nearPlane() const override { return float(std::clamp(cam.dist * .02, .02, 1.)); }

    void draw(const View &v) override;
    void click(const View &v, vec2 m) override;
    bool cancel() override;
    void describe(Properties &p) override;

private:
    std::unique_ptr<Cells> painter;
    std::vector<CellBody> bodies;
    std::vector<vec4> walls;
    std::vector<uint8_t> kinds; // the group of each cell, for Cells::melt
    uint64_t seed = 1;
    bool opened = false; // the picture has opened the embryo already
};
} // namespace qc
