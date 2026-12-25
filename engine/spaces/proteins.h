// Chains of amino acids fold into proteins, and proteins build machines (see physics/folding.h).
#pragma once
#include "../core/steady.h"
#include "../physics/folding.h"
#include "../render/crowd.h"
#include "../render/ribbon.h"
#include "../world/stepped.h"

namespace qc {
struct ProteinState {
    Folding::State chain;
    Assembly::State kit;
};

class ProteinSpace : public Stepped<ProteinState> {
public:
    using Stepped::Stepped;
    Folding fold;  // one chain
    Assembly kit;  // or a machine with many parts
    int preset = 0;
    Steady still; // the mean shape, for the "Steady shape" setting
    double celsius = 37;
    double glue = 1;        // strength of the bonds between the parts of a machine
    int style = 0;          // 0 ribbon, 1 ribbon and atoms, 2 all atoms, 3 one ball for each amino acid
    bool contacts = false;  // show the pairs that touch
    bool open = true;       // cut the ribosome open

    struct Preset {
        const char *name, *info;
        int protein, kit; // number in foldProteins() or kits(), or -1
        bool grows;       // the ribosome makes the chain
    };

    static const std::vector<Preset> &presets();

    bool folding() const { return presets()[preset].protein >= 0; }

    double progress() const { return built; } // 0 to 1

    double deviation() const { return rmsd; } // from the measured structure, nm

    int joined() const { return group; } // number of parts in the largest group

    std::string sequence() const; // the letters of the chain

    void unfold();   // heat shock: a new random chain
    void complete(); // the measured structure
    void scatter();  // all parts of the machine go apart

    const char *name() const override { return "Proteins"; }

    const char *scale() const override { return "10\u207b\u2078 m"; }

    const char *info() const override { return presets()[preset].info; }

    double metre() const override { return 1e-9; }

    double second() const override { return 1e-9; }

    double reach() const override { return folding() ? 5 : 16; }

    ProteinState &state() override;
    void restored() override;
    double stateTime() const override;
    double stepSize() const override;
    void advance(int n) override;
    void choose(int i) override;
    void start() override;
    void update(double dt) override;
    std::string timeText(double t) const override;
    std::string rateText() const override;

    double rateMin() const override { return folding() ? .01 : 2; }

    double rateMax() const override { return folding() ? 4 : 5000; }

    vec3 background() const override { return {.012f, .018f, .034f}; }

    float nearPlane() const override { return float(std::clamp(cam.dist * .02, .01, 1.)); }

    // ---- The stages of the story, for the "Stages" setting of Space::motion
    int stageCount() const override { return 5; }
    const char *stageName(int i) const override;
    bool stageDone(int i) const override;

    void draw(const View &v) override;
    void describe(Properties &p) override;

private:
    void drawChain(const View &v);
    void drawKit(const View &v);
    void drawRibosome(const View &v);

    ProteinState both;
    std::unique_ptr<Crowd> crowd;
    std::unique_ptr<Ribbon> ribbon;
    std::vector<int> kindOf;            // Crowd number of each part of the machine
    std::vector<glm::ivec2> bonds;      // pairs of atoms that share electrons
    int bondsFor = -1;                  // the protein that `bonds` belongs to
    int light = -1;                     // the amino acid that makes light (green fluorescent protein)
    vec3 tunnel{0};                     // the ribosome: its tunnel starts here, relative to the exit
    glm::quat ribosomeTurn{1, 0, 0, 0}; // the tunnel points to +x
    vec3 ribosomePos{0};
    double built = 0, rmsd = 0, last = -1, drawn = 0;
    int group = 0;
    uint64_t seed = 1;
};
} // namespace qc
