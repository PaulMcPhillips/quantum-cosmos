// The space "Evolution": one tall page with the tree of life.
//
// It starts with a sunny landscape and an old oak. The roots of the oak go down through the soil, where the
// first cells live. Further down the soil becomes old paper, and a wide, faint arrow leads through the
// history of life to the living things of today. The clock of this space is the place on the page: 0 to 1 is
// the landscape, and then each unit is one width of the column. Thus the time slider and the play button
// scroll the page.
#pragma once
#include "../physics/lifetree.h"
#include "../render/lifepictures.h"
#include "../render/oak.h"
#include "../world/space.h"

namespace qc {
class EvolutionSpace : public Space {
public:
    explicit EvolutionSpace(Engine &e);
    ~EvolutionSpace() override;

    struct Preset {
        const char *name, *info;
        const char *goal; // the form at the upper edge, a period with "@", or "" for the landscape
    };

    static const std::vector<Preset> &presets();
    int preset = 0;

    const char *name() const override { return "Evolution"; }

    const char *scale() const override { return "4 billion years"; }

    const char *info() const override {
        return "The tree of life, from the first cell to today. Turn the mouse wheel to go down the page. "
               "Click on a life-form to see its line.";
    }

    double metre() const override { return 1; }

    void choose(int i) override;
    void start() override;
    void update(double dt) override;

    double now() const override { return at; }

    double tMax() const override { return bottom; }

    void seek(double t) override;
    std::string timeText(double t) const override;
    std::string rateText() const override;

    double rateMin() const override { return .01; }

    double rateMax() const override { return 1; }

    bool growing() const override { return !pictures || !pictures->complete() || baked < kStrips; }

    void draw(const View &v) override;

    bool flat() const override { return true; }

    bool wheel(const View &v, vec2 mouse, double turns, bool zoomKey) override;
    bool press(const View &v, vec2 mouse) override;
    void pull(const View &v, vec2 mouse) override;
    void release(const View &v, vec2 mouse) override;

    // Only the editor calls it
    void click(const View &, vec2 mouse) override { select(formAt(mouse), false); }

    void hover(const View &v, vec2 mouse, bool inside) override;
    bool cancel() override;
    void describe(Properties &p) override;

    // For the keys: moves the page by this part of the height of the window.
    void page(double screens);

    const LifeTree &tree() const { return life; }

    int selected = -1; // the form that the user clicked
    int goal = -1;     // the form at the end of the line that the page shows
    void select(int form, bool go);

private:
    static constexpr int kStrips = 48;   // the landscape texture is made in so many parts
    static constexpr float kLand = .56f; // height of the landscape in its unit
    static constexpr float kTop = .74f;  // from the lower edge of the landscape to the tree, in columns
    // Between these heights the soil fades away
    static constexpr float kSoil = kTop + 1.45f, kPaper = kTop + 2.35f;
    static constexpr vec2 kWide{.95f, .5f}; // size of the landscape texture in its unit

    // The sizes of this picture, in pixels
    struct Page {
        float land = 1000, column = 1000, middle = 500, h = 800, top = 0, low = 800;
    } now_;

    Page measure(const View &v, double zoom) const;
    double pixels(double t, const Page &p) const; // from the top of the page to the place t
    double placeOf(double pixel, const Page &p) const;
    float yOf(float treeY) const; // a height of the tree becomes a pixel of the picture
    float xOf(float treeX) const;
    int formAt(vec2 mouse) const;
    void zoomTo(double z, vec2 mouse, const View &v);

    LifeTree life;
    std::unique_ptr<LifePictures> pictures;
    std::unique_ptr<Oak> oak;
    std::vector<bool> lit; // the forms of the selected line

    struct Crumb { // a small cell between the stones of the soil
        float x, y, size, turn;
        int picture;
        vec3 colour;
    };

    std::vector<Crumb> crumbs;

    double at = 0, want = 0, bottom = 20;
    double zoom = 1, side = 0; // side: the page moved to the right, in pixels
    bool names = true, texts = true, moving = true, lines = true;
    int follow = 0, hovered = -1;
    vec2 pressed{0}, last{0};
    double throwing = 0; // speed of the page after the user let it go, pixels in a second
    bool dragging = false;
    double dragged = 0, wallBefore = 0;
    bool loaded = false;

    void load();
    void bake();
    void drawPage();
    void drawScenery();
    void drawRoots();
    void drawTree();
    void drawTexts();
    void note(vec2 at, float width, float size, std::string head, std::string small, std::string body,
              bool light, bool centre = false, float strength = 1);

    struct Body { // one picture, see shaders/evo_life.vert
        vec4 box, uv, kind, back, belly, marks;
    };

    std::vector<Body> bodies;
    std::vector<Curve> curves;
    void body(const std::string &picture, vec2 middle, vec2 half, char kind, int pattern,
              const uint32_t *colour, bool mirror, float motion, float air, float opacity, float number);
    void flushCurves(vec4 move = vec4(0));
    void flushBodies();

    Shader pageS{"full.vert", "evo_page.frag"}, landS{"full.vert", "evo_land.frag"},
        curveS{"evo_curve.vert", "evo_curve.frag"}, leafS{"evo_leaf.vert", "evo_leaf.frag"},
        lifeS{"evo_life.vert", "evo_life.frag"};
    Mesh curveM, leafM, bodyM;
    GLuint landTex = 0, landFbo = 0, girlsTex = 0;
    int baked = 0;
    float shownLand = 0; // the landscape fades in when it is complete
};
} // namespace qc
