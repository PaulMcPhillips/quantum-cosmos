// Solves the time-dependent Schrodinger equation in two dimensions.
//     i dpsi/dt = ( -1/2 laplacian + V ) psi        (atomic units: hbar = m_e = e = 1)
// The split-operator method applies V in position space and the kinetic energy in momentum
// space. A fast Fourier transform (FFT) moves between the two. The total probability is constant.
#pragma once
#include "../core/util.h"
#include <complex>

namespace qc {
class Tdse {
public:
    using C = std::complex<float>;

    enum Preset { DoubleSlit, Barrier, Harmonic, Atom, Scatter, TwoParticles, Lattice, PresetCount };

    static const char *presetName(int p);
    static const char *presetInfo(int p);
    static constexpr int N = 256;                                   // grid points on each side
    double L = 80;                                                  // side of the box, Bohr radii
    double dt = 0.04, time = 0;                                     // atomic time units (24.19 attoseconds)
    double momentum = 2.0, width = 5.0, height = 4.0, magnetic = 0; // user parameters
    bool absorb = true;                                             // absorb waves at the edge of the box
    std::vector<C> psi;
    std::vector<float> V;
    void reset(int preset);
    void rebuildPotential(); // call after a change of `height`
    void step(int count);
    double norm() const;
    double energy() const;           // probability, hartree
    dvec3 mean() const;              // <x>, <y>
    double probabilityRight() const; // probability for x > 0
    void measure(Rng &rng);          // position measurement: the wave function collapses
    int preset = 0;

private:
    void fft(std::vector<C> &a, bool inverse) const;
    void line(C *row, bool inverse) const;
    void shear(const std::vector<C> &phase); // moves each row by its own distance
    void transpose();
    void tables();
    std::vector<C> expV, expT, tw, shearX, shearY;
    mutable std::vector<C> tmp;
    std::vector<int> rev;
    double tableDt = -1, tableL = 0, tableB = 0;
};
} // namespace qc
