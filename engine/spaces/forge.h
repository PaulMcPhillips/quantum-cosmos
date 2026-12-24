// Makes one object from elements. composeObject() in physics/cosmic.cpp decides what it becomes.
#pragma once
#include "../render/draw.h"
#include "../render/planet.h"

namespace qc {
// Makes one object from elements. composeObject() in physics/cosmic.cpp decides what it becomes.

class ForgeSpace : public Space {
public:
    PlanetPainter planet;
    Shader sun{"planet.vert", "sun.frag"}, hole{"full.vert", "blackhole.frag"};
    // Mass (power of ten, kg), age in millions of years and mass fractions of the elements in per cent.
    double logM = std::log10(k::Mearth), age = 100;
    std::map<std::string, double> mix{{"H", 0},   {"He", 0},  {"C", .5}, {"O", 30},
                                      {"Mg", 15}, {"Si", 16}, {"Fe", 34}};
    ObjectState obj;
    Profile prof;
    bool dirty = true;
    Burn burn;
    double burnRate = 3;
    bool burnOn = false;
    std::vector<std::array<float, 8>> hist;
    char nm[48] = "New world";
    double au = 1; // distance from the Sun. It gives a planet its temperature.
    using Space::Space;

    // The objects of the "Start from" buttons: name, mass, elements, age in millions of years, distance from
    // the Sun in au.
    struct Preset {
        const char *name;
        double mass;
        std::map<std::string, double> mix;
        double age, au = 1.5;
    };

    static const std::vector<Preset> &presets() {
        // The elements in per cent: in the Sun, in the Earth, and in a planet with much water.
        static const std::map<std::string, double> solar{{"H", 71},  {"He", 27}, {"C", .3}, {"O", .8},
                                                         {"Fe", .2}, {"Si", .1}, {"Mg", .1}},
            earth{{"C", .1}, {"O", 30}, {"Mg", 15}, {"Si", 16}, {"Fe", 34}, {"H", .03}},
            wet{{"C", .1}, {"O", 50}, {"Mg", 11}, {"Si", 12}, {"Fe", 22}, {"H", 3}};
        static const std::vector<Preset> t{{"Asteroid", 1e16, earth, 100, 2.7},
                                           {"Earth", k::Mearth, earth, 4600, 1},
                                           {"Water world", 2 * k::Mearth, wet, 4600, 1},
                                           {"Jupiter", k::Mjup, solar, 4600, 5.2},
                                           {"Sun", k::Msun, solar, 4600},
                                           {"Old Sun", k::Msun, solar, 12500},
                                           {"White dwarf", k::Msun, solar, 13900},
                                           {"Blue giant", 20 * k::Msun, solar, 2},
                                           {"Neutron star", 15 * k::Msun, solar, 100},
                                           {"Black hole", 40 * k::Msun, solar, 100}};
        return t;
    }

    const char *name() const override { return "Forge"; }

    const char *scale() const override { return "10\u2076 m"; }

    // Units: the radius of the object, and million years for the time.
    double metre() const override { return obj.radius; }

    double second() const override { return 1e6 * k::year; }

    const char *info() const override;

    double now() const override { return age; }

    // The slider starts with the age of the universe. When the clock comes near the end, the slider
    // becomes longer, thus the object can become as old as you want. A small star lives 10 million
    // million years.
    double tMax() const override { return std::max(14000., age * 1.4); }

    void seek(double t) override;

    std::string timeText(double t) const override { return number(t) + " million years"; }

    std::string rateText() const override { return number(rate) + " million years per second"; }

    double rateMin() const override { return .01; }

    double rateMax() const override { return 1000; }

    void choose(int i) override;
    CustomBody forged() const;
    void load(const CustomBody &b);
    void preset(double m, const std::map<std::string, double> &x);
    void start() override;
    void update(double dt) override;
    void draw(const View &v) override;

    void sky(const View &) { engine.r.fullscreen(); }

    void field(const View &v);
};
} // namespace qc
