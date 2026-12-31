// The clouds of a planet with bands: Jupiter, Saturn, Uranus and Neptune. Such a planet shows no ground, no
// sea and no coast. What a person sees is one deep layer of cloud that strong winds pull into bands, with
// vortices between them.
//
// The bands themselves come from the measured map of the planet. This model adds only what moves: the
// vortices and the swirls. It solves the equation of vorticity on the sphere (one layer of air), and the
// jets themselves are what makes the vortices: a wind that bends too sharply becomes unstable (Rayleigh
// and Kuo).
#pragma once
#include "weather.h"

namespace qc {

class BandedAir {
public:
    // Builds the bands and lets the vortices grow for nine days. nx must be a power of two. When another
    // thread sets `stop`, the function returns early.
    void reset(const AirSetup &s, int nx = 256, int ny = 128, const std::atomic<bool> *stop = nullptr);

    void step(double seconds); // half an hour is a good step

    int width() const { return cloud.nx; }

    int height() const { return cloud.ny; }

    // Paints the picture, four bytes for each cell. Only the first one is in use: the cloud minus the
    // mean of its circle of latitude, 128 = no difference. Thus the model cannot make a band brighter or
    // darker, and the bands of the map stay as they are.
    void paint(std::vector<uint8_t> &pixels) const;

    int bands() const { return cells * 2; } // bands of wind, both halves of the planet together

    double meanCloud() const;        // part of the planet under thick cloud, 0 to 1
    double windAt(double lat) const; // mean wind along a circle of latitude, m/s, east is positive
    double fastest() const;          // the fastest wind, m/s

private:
    void advance(double dt); // one part of a step

    AirSetup set{};
    int cells = 1;        // number of cells of wind in each half of the planet
    double jet = 10;      // speed of the wind in the bands, m/s
    double wave = 50;     // speed of a gravity wave in the layer, m/s
    double scaleH = 8000; // height of the layer, m
    double helmDt = 0;    // the time step for which `helmer` is ready
    uint64_t tick = 0;
    SpherePoisson solver; // for the stream function and the velocity potential
    SpherePoisson helmer; // for the half-implicit step of the divergence
    Field vort, divg;     // spin and spreading of the air, 1/s
    Field psi, chi;       // stream function and velocity potential
    Field geo;            // geopotential of the layer, m^2/s^2. Low = a low, high = a high
    Field warm;           // temperature of the layer, K
    Field cloud;          // cloud water, kg in each kg of gas
    Field u, v;           // wind to the east and to the north, m/s
    Field tmp, tmp2;      // work space
    std::vector<float> rhs, moved[5];
};
} // namespace qc
