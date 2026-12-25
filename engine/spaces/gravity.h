// A space with objects that attract each other: stars, planets, moons, black holes and debris.
//
// The physics is in physics/sandbox.h, and the picture is in render/systemview.h. This space adds the plan:
// the user puts objects into the space, gives each one a place and a speed, and the simulation starts from
// this plan. Thus the editor can build a planetary system, and the game can play it.
#pragma once
#include "../physics/pacing.h"
#include "../physics/timeline.h"
#include "../render/systemview.h"
#include "../world/space.h"

namespace qc {
class GravitySpace : public Space {
public:
    explicit GravitySpace(Engine &e);

    Timeline line;
    SystemView view;
    double horizon = 3600 * 24 * 365.25 * 10; // end of the time slider, s
    uint32_t selected = 0;
    bool slowMotion = false;

    // ---- Space
    const char *name() const override { return "Gravity"; }

    const char *scale() const override { return "10\u2074 - 10\u00b9\u00b3 m"; }

    const char *info() const override {
        return "Objects attract each other. Newton gives the force, and a correction from Einstein turns the "
               "orbits near heavy objects. Objects that touch each other break apart or become one.";
    }

    double metre() const override { return 1000; } // one unit is one kilometre

    double reach() const override { return cam.maxDist * .3; }

    void start() override;
    void update(double dt) override;

    double now() const override { return line.now; }

    double tMax() const override { return horizon; }

    double timeCurve() const override { return 3600 * 24 * 30; }

    void seek(double t) override;
    std::string timeText(double t) const override;
    std::string rateText() const override;

    double rateMin() const override { return 1; }

    double rateMax() const override { return 3e9; }

    // One orbit at the distance of the camera, around everything that the player has built. The mass of
    // the system decides it, thus a pair of stars runs faster than a planet with one moon.
    double viewPeriod() const override {
        double m = 0;
        for (const auto &t : line.sim.s.things) m += t.mass;
        return orbitTime(std::max(cam.dist, 1.) * metre(), k::G * m);
    }

    bool busy() const override { return goal >= 0; }

    void draw(const View &v) override;

    float nearPlane() const override { return float(cam.dist * .004); }

    void click(const View &v, vec2 m) override;

    // ---- The plan
    void describe(Properties &p) override;
    void describe(Object &o, Properties &p) override;
    std::vector<ObjectType> objectTypes() const override;
    bool spot(uint32_t object, Spot &s) const override;
    uint32_t pick(const View &v, vec2 m) const override;
    bool changed(uint32_t object, const std::string &item) override;

private:
    const Thing *thing(uint32_t id) const;
    double goal = -1; // the time slider wants this time
    double carry = 0;
    double told = 0;
};
} // namespace qc
