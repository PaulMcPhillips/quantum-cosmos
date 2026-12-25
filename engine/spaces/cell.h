// A complete living cell (see physics/minicell.h). Each protein has its measured atoms, thus the camera can go from the
// complete cell to one atom without a stop.
#pragma once
#include "../core/steady.h"
#include "../physics/minicell.h"
#include "../render/crowd.h"
#include "../world/space.h"
#include <future>

namespace qc {
class CellSpace : public Space {
public:
    CellSpace(Engine &e);
    ~CellSpace() override;

    // ---- Settings
    CellSettings live;              // food, temperature, antibiotic, radiation
    double microseconds = 1;        // speed of the molecules: microseconds in one second of real time
    double cut = 0;                 // 1 = the cell is closed, 0 = open to its middle, -1 = nearly all is away
    double build = 1;               // 0 to 1: the molecules come together
    bool building = false;          // the build-up runs by itself
    bool membrane = true, dna = true;
    bool group[6] = {true, true, true, true, true, true}; // see CellPart::group
    bool elements = false;          // show the colours of the chemical elements. Near an atom, they come by themselves
    static const char *groupName(int g);
    static vec3 groupColour(int g);

    // ---- The simulation
    CellLife life;
    CellMoment moment;    // the cell at the time of the clock
    double clock = 0;     // minutes
    double horizon = 1440; // end of the time slider, minutes

    // ---- The selected molecule
    Steady still;          // the mean place of each molecule, for the "Steady shape" setting
    int divisionsAtStart = 0; // the number of divisions when the stages began
    uint32_t selected = 0; // CellCrowd::Body::id, 0 = none
    int gene = -1;         // number of the selected gene
    bool follow = false;   // the camera follows the selection
    const CellPart *part() const; // the kind of the selected molecule
    dvec3 selectedPlace() const;
    void select(uint32_t id, bool near = false); // near: the camera goes there
    void selectGene(int number);
    void selectKind(int kind); // the molecule of this kind that is nearest to the cut
    int count(int kind) const { return kind < int(counts.size()) ? counts[kind] : 0; }

    double molecules() const { return double(now_.bodies.size()); }

    double molecularClock() const { return micro; } // microseconds since the start

    double diffusion() const { return measured; } // of the small proteins, square micrometres per second

    double crowding() const { return filled; }

    // ---- Space
    // ---- The stages of the story, for the "Stages" setting of Space::motion
    int stageCount() const override { return 5; }
    const char *stageName(int i) const override;
    bool stageDone(int i) const override;

    const char *name() const override { return "Cell"; }

    const char *scale() const override { return "10\u207b\u2077 m"; }

    const char *info() const override;

    double metre() const override { return 1e-9; }

    double second() const override { return 60; }

    double reach() const override { return 260; }

    void choose(int i) override;
    void start() override;
    void restart() override;
    void update(double dt) override;

    double now() const override { return clock; }

    double tMax() const override { return horizon; }

    void seek(double t) override;
    std::string timeText(double t) const override;
    std::string rateText() const override;

    double rateMin() const override { return .01; }

    // The cell divides about once a day. Three thousand minutes a second shows many generations in
    // one run; the slowest rate still shows single steps of the chemistry.
    double rateMax() const override { return 3000; }

    bool busy() const override { return now_.bodies.empty() || remake; }

    vec3 background() const override { return {.012f, .03f, .045f}; }

    float nearPlane() const override { return float(std::clamp(cam.dist * .02, .02, 4.)); }

    void draw(const View &v) override;
    void click(const View &v, vec2 m) override;
    bool cancel() override;
    void describe(Properties &p) override;

    struct Preset {
        const char *name, *info;
    };

    static const std::vector<Preset> &presets();
    int preset = 0;

private:
    // The molecules at one moment, in the format of the graphics card. A second thread calculates the next
    // moment while the picture shows the way between the last two. Thus the picture is smooth, although the
    // calculation is slower than the picture.
    struct Shot {
        std::vector<CrowdBody> bodies;
        std::vector<uint32_t> id;
        std::vector<CrowdNode> nodes;
        std::vector<CrowdMembrane> skins;
        std::vector<uint8_t> full[2]; // places of the membrane that proteins use
        std::vector<int> counts;
        double micro = 0, diffusion = 0, crowding = 0;
        double ball = 200, half = 0;
        bool jump = false; // the state is new: do not draw a way from the last one
    };

    struct Mask { // the area of one membrane protein in the two layers of fats
        int n = 0;
        float side = .5f;
        std::vector<uint8_t> at[2];
    };

    Shot work(CellMoment m, bool create, double ns, uint64_t seed);
    void fill(Shot &s);
    void frame(std::vector<CrowdNode> &out, const std::vector<vec3> &path, const std::vector<uint8_t> *has, vec3 shift);
    void place(Shot &s);
    void blend();
    vec3 ray(const View &v, vec2 m) const;
    bool away(vec3 p) const { return glm::dot(p, vec3(plane)) > plane.w; } // the cut removed this place
    void tracks(const View &v);

    CellCrowd crowd;                // only the second thread uses it
    CellCrowd::Body twin{};
    std::vector<CrowdBody> twinBodies; // the other daughter after a division
    std::vector<CrowdNode> twinNodes;
    CrowdMembrane twinSkin;
    double twinWay = 0;             // how far it is away, nm. 0 = there is none
    int divisions = -1;             // of the state in `crowd`
    std::future<Shot> job;
    Shot last, next, now_;          // the two calculated moments and the picture between them
    double jobStart = 0, jobTime = .05, mixStart = 0;
    bool remake = true;             // the time slider jumped: put all molecules at new places
    bool fresh = false;             // the graphics card needs the new membrane

    std::unique_ptr<Crowd> pictures;
    std::vector<int> kindOf;        // number of each CellPart in `pictures`
    int firstPair = 0, piece = 0, firstFat = 0;
    std::vector<Mask> masks;
    vec4 plane{0, 0, 1, 1e9f};      // the cut
    double cutShown = 1;
    std::vector<int> counts;
    double micro = 0, measured = 0, filled = 0;
    std::vector<dvec3> trail;       // path of the selected molecule
    double lastTrail = 0;
    CellSettings used;

    struct Track { // the way of one fast particle (radiation)
        vec3 a, b;
        double start;
        uint32_t seed;
    };

    std::vector<Track> rays;
    double nextRay = 0;
    Rng rng{99};
};
} // namespace qc
