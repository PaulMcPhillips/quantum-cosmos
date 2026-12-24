#include "atom.h"
#include "../core/text.h"
#include <algorithm>
#include <mutex>

namespace qc {
// The short description of the space.
const char *AtomSpace::info() const {
    return "Exact solutions of the Schr\u00f6dinger equation. The cloud shows where the electron can be. "
           "The colour shows the phase of the wave function.";
}

// The time in femtoseconds.
std::string AtomSpace::timeText(double x) const {
    char b[40];
    snprintf(b, 40, "%.4f fs", x);
    return b;
}

// Sets the speed and the camera.
void AtomSpace::start() {
    // fs per second. fov is the field of view in radians.
    rate = .06;
    cam.fov = .7;
    t = 0;
    cam.pitch = .45;
    build(); // after this, the size of the atom is known
    cam.setDist(box * 3.3);
}

// Moves the time forwards and switches the light drive with the radiation overlay.
void AtomSpace::update(double dt) {
    if (playing) {
        t += rate * dt;
        if (t > tMax()) t = 0;
    }
    if (engine.ov.radiation && !drive) drive = true;
    if (!engine.ov.radiation) drive = false;
}

// Samples psi on a 128^3 grid (or the shell density by radius) and sends it to the GPU.
// It first keeps the quantum numbers inside their permitted ranges.
void AtomSpace::build() { // calculate psi on a 3D grid with all processor cores
    dirty = false;
    const double old = box;
    n2 = std::max(1, n2);
    l = std::min(l, n - 1);
    m = std::clamp(m, -l, l);
    l2 = std::min(l2, n2 - 1);
    m2 = std::clamp(m2, -l2, l2);
    const int G = 128;
    // Make the two textures one time only (OpenGL direct state access functions).
    // GL_RGBA16F holds four numbers in each voxel: real and imaginary part of state 1 and of state 2.
    if (!tex) {
        glCreateTextures(GL_TEXTURE_3D, 1, &tex);
        glTextureStorage3D(tex, 1, GL_RGBA16F, G, G, G);
        for (GLenum w : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R})
            glTextureParameteri(tex, w, GL_CLAMP_TO_EDGE);
        glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glCreateTextures(GL_TEXTURE_1D, 1, &lut);
        glTextureStorage1D(lut, 1, GL_RGBA32F, 1024);
        glTextureParameteri(lut, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }
    // One-electron mode: put the hydrogen-like orbitals on the grid.
    if (mode == 0) {
        // State 2 is only necessary for a mix or for the light drive.
        bool two = mix > 0 || engine.ov.radiation;
        int nn = two ? std::max(n, n2) : n;
        // The size of an orbital grows with n^2 / Z. This formula gives a box that holds the cloud.
        box = (2.0 * nn * nn + 3.5 * nn + 1) / z;
        std::vector<vec4> d(G * G * G);
        double s1 = 1, s2 = 1;
        // Writes one orbital into the channels c and c + 1. It returns the largest |psi|^2.
        auto fill = [&](int N, int L, int M, int c) {
            double mx = 0;
            std::mutex mu;
            // Each thread calculates some of the z slices (a to b).
            parallelFor(
                G,
                [&](int a, int b) {
                    double q = 0;
                    for (int k = a; k < b; ++k)
                        for (int j = 0; j < G; ++j)
                            for (int i = 0; i < G; ++i) {
                                // The centre of the voxel, from -box to +box.
                                dvec3 p = (dvec3(i, j, k) + .5) / double(G) * 2. * box - box;
                                auto w = orbital(N, L, M, z, p);
                                q = std::max(q, std::norm(w));
                                d[(k * G + j) * G + i][c] = float(w.real());
                                d[(k * G + j) * G + i][c + 1] = float(w.imag());
                            }
                    // The threads share mx, thus a mutex protects it.
                    std::lock_guard lk(mu);
                    mx = std::max(mx, q);
                },
                4);
            return mx;
        };
        s1 = fill(n, l, m, 0);
        s2 = two ? fill(n2, l2, m2, 2) : 0;
        // Scale all values with the peak, thus the brightness is equal for all orbitals.
        peak = std::max(s1, s2 * .5);
        float s = float(1 / std::sqrt(peak));
        for (auto &q : d) q *= s;
        glTextureSubImage3D(tex, 0, 0, 0, 0, G, G, G, GL_RGBA, GL_FLOAT, d.data());
    } else {
        // All-shells mode: the cloud is spherical, thus a table by radius is sufficient.
        auto &e = engine.atoms.elements[z - 1];
        // Find the largest radius where the radial density (density x r^2) is still visible.
        double R = 1;
        for (double r = .2; r < 40; r += .1)
            if (electronDensity(e, r) * r * r > 2e-3) R = r;
        box = R * 1.15;
        std::vector<vec4> d(1024);
        double mx = 0;
        for (int i = 0; i < 1024; ++i) {
            double r = (i + .5) / 1024 * box;
            vec3 c(0);
            double sum = 0;
            // Calculate each subshell alone. The mean colour uses the density of each one as its weight.
            for (auto &s : e.shells) {
                Element one = e;
                one.shells = {s};
                double q = electronDensity(one, r) * r * r;
                // One colour for each shell n = 1 to 7.
                static const vec3 pal[] = {{1, .35f, .2f},  {1, .75f, .2f}, {.35f, 1, .4f}, {.2f, .85f, 1},
                                           {.35f, .45f, 1}, {.8f, .35f, 1}, {1, .4f, .7f}};
                c += pal[std::min(s.n - 1, 6)] * float(q);
                sum += q;
            }
            d[i] = vec4(sum > 0 ? c / float(sum) : c, sum);
            mx = std::max(mx, sum);
        }
        // The power 0.6 makes the weak outer shells easier to see.
        for (auto &q : d) q.a = std::pow(q.a / float(mx), .6f);
        glTextureSubImage1D(lut, 0, 0, 1024, GL_RGBA, GL_FLOAT, d.data());
    }
    // Adapt the camera to the new size: the cloud then has the same size on the screen as before.
    cam.minDist = box * .12;
    cam.maxDist = box * 8;
    cam.setDist(std::clamp(cam.dist * box / old, cam.minDist, cam.maxDist));
}

// Draws the nucleus, the axes and the field lines first. Then it draws the electron cloud over them.
void AtomSpace::draw(const View &v) {
    // A change of the radiation overlay changes the states on the grid, thus make the textures again.
    static bool last = false;
    if (last != engine.ov.radiation) {
        last = engine.ov.radiation;
        dirty = true;
    }
    if (dirty) build();
    auto &r = engine.r;
    r.ao = 0;
    r.exposure = 1;
    r.bloom = .1f;
    // The nucleus. It is much larger than the real size, thus you can see it.
    r.spheres.push_back({v.rel({0, 0, 0}), float(box * .012), {1, .6f, .3f, 1}, 6});
    // The three axes. L is the half length.
    double L = box * 1.15;
    for (int a = 0; a < 3; ++a) {
        dvec3 d(0);
        d[a] = L;
        vec4 c(a == 0, a == 1 ? .8f : .15f, a == 2, .35f);
        r.line(v.rel(-d), v.rel(d), c, c, 1.2f);
    }
    if (engine.ov.labels)
        engine.label(v, {0, 0, L}, engine.ov.magnetic ? "z axis = magnetic field B" : "z",
                     ink(140, 170, 255, 255));
    // Twelve vertical lines on two circles show the magnetic field along z.
    if (engine.ov.magnetic)
        for (int i = 0; i < 12; ++i) {
            double a = i * k::pi / 6, R = box * (.55 + .45 * (i % 2));
            dvec3 o(cos(a) * R, sin(a) * R, 0);
            r.line(v.rel(o - dvec3(0, 0, L)), v.rel(o + dvec3(0, 0, L)), {.3f, .5f, 1, .1f},
                   {.3f, .5f, 1, .8f}, 2);
        }
    // A sine wave along x shows the light. Its length is not to scale.
    if (drive)
        for (int i = 0; i < 60; ++i) {
            double x = -L * 1.6 + i * L * 3.2 / 60, x2 = x + L * 3.2 / 60, w = 9 / L;
            // f gives the point of the wave at x = q. engine.wall (real time, s) makes it move.
            auto f = [&](double q) { return dvec3(q, 0, sin(q * w - engine.wall * 6) * box * .22); };
            r.line(v.rel(f(x)), v.rel(f(x2)), {1, .85f, .3f, .8f}, {1, .85f, .3f, .8f}, 2.5f);
        }
    r.flush();
    // Angular frequency of each state, w = E / hbar. hbar = 0.6582119569 eV fs.
    double w1 = mode ? 0 : levelEnergy(z, n) / 0.6582119569,
           w2 = mode ? 0 : levelEnergy(z, n2) / 0.6582119569;
    float P = excited();
    // The cloud is a full-screen pass with transparency. The shader needs the depth of the nucleus. It
    // cannot read the depth texture that is in use for this picture, thus it gets a copy.
    r.copyPicture();
    glDisable(GL_DEPTH_TEST);
    r.blend(1);
    vol.use();
    vol.set("uEye", vec3(v.eye));
    vol.set("uBox", float(box));
    // All shells: a thin cloud, thus the inner shells are visible through the outer shells.
    vol.set("uGain", float(gain * (mode ? .32 : 6)));
    // Phase factor exp(-i E t / hbar). remainder() keeps the angle small, thus float stays precise.
    vol.set("uPhase1", float(std::remainder(-w1 * t, 2 * k::pi)));
    vol.set("uPhase2", float(std::remainder(-w2 * t, 2 * k::pi)));
    // Amplitudes of the two states. Their squares are the probabilities 1 - P and P.
    vol.set("uMix", vec2(std::sqrt(1 - P), std::sqrt(P)));
    vol.set("uMode", mode);
    vol.set("uCut", int(cut));
    vol.set("uPhaseColour", int(phase));
    vol.set("uIso", float(iso));
    vol.set("uTwist", engine.ov.magnetic ? float(std::remainder(field * 0.0879410 * t, 2 * k::pi))
                                         : 0.f); // Larmor rotation, e B / 2 m_e = 0.0879 rad/fs per kilotesla
    glBindTextureUnit(0, tex);
    glBindTextureUnit(1, lut);
    glBindTextureUnit(2, r.copyDepth);
    r.fullscreen();
    glEnable(GL_DEPTH_TEST);
    r.blend(0);
}
} // namespace qc
