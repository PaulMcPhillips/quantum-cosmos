#include "wave.h"
#include <algorithm>

namespace qc {
// Starts experiment i.
void WaveSpace::choose(int i) {
    preset = i;
    start();
}

// Gives the recorder a copy of the current wave function and
// time. A change of this copy does not change sim.
std::pair<std::vector<Tdse::C>, double> &WaveSpace::state() {
    st = {sim.psi, sim.time};
    return st;
}

// Calculates k_ time steps. With the radiation overlay, it
// adds the force of a light wave before each step.
void WaveSpace::advance(int k_) {
    if (engine.ov.radiation && sim.preset != Tdse::TwoParticles) {
        // d is the distance between two grid points.
        double d = sim.L / Tdse::N;
        for (int s = 0; s < k_; ++s) {
            // Field E(t) = 0.3 light cos(1.2 t). Its effect in one step is a phase factor exp(i E x dt).
            double kick = light * .3 * cos(sim.time * 1.2) * sim.dt;
            for (int i = 0; i < Tdse::N; ++i) {
                auto c = Tdse::C(std::polar(1., kick * (i - Tdse::N / 2) * d));
                for (int j = 0; j < Tdse::N; ++j) sim.psi[j * Tdse::N + i] *= c;
            }
            sim.step(1);
        }
    } else
        sim.step(k_);
} // light: an electric field that oscillates along x

// Goes back with the recorded states, or sets a target time that update() calculates.
// It replaces the base method, because state() gives a copy only.
void WaveSpace::seek(double t) {
    t = std::max(0., t);
    if (t < sim.time) {
        double at;
        if (auto *s = rec.rewind(t, at)) {
            sim.psi = s->first;
            sim.time = s->second;
        }
    }
    target = t > sim.time + sim.dt ? t : -1;
}

// Resets the wave function, the speed, the camera and the history.
void WaveSpace::start() {
    sim.reset(preset);
    potDirty = true;
    rate = preset == Tdse::Harmonic ? 6 : 3.5;
    cam.minDist = 8;
    cam.maxDist = 300;
    if (!ready) {
        cam.setDist(78);
        cam.pitch = .75;
        cam.yaw = -1.9;
    }
    // A state each 0.6 time units, at most 110 states. Each state holds 256 x 256 complex numbers.
    begin(.6, 60, 110);
    hits.clear();
    smooth = 0;
}

// 1 atomic time unit = 24.18884 attoseconds.
std::string WaveSpace::timeText(double t) const {
    char b[40];
    snprintf(b, 40, "%.1f as", t * 24.18884);
    return b;
}

// Sets the magnetic field from the overlay button, then does the normal time steps.
void WaveSpace::update(double dt) {
    // 0.25 atomic units of magnetic field is approximately 59 kilotesla.
    double B = engine.ov.magnetic ? .25 : 0;
    if (sim.magnetic != B) sim.magnetic = B;
    Stepped::update(dt);
}

// Sends psi and V to the GPU as textures, then draws them as two surfaces.
void WaveSpace::draw(const View &v) {
    auto &r = engine.r;
    r.ao = 0;
    r.exposure = 1.05f;
    r.bloom = .07f;
    const int N = Tdse::N;
    // Make the textures one time. RG32F holds the real and the imaginary part.
    if (!tp)
        for (auto [t, f] : {std::pair{&tp, GL_RG32F}, {&tv, GL_R32F}}) {
            glCreateTextures(GL_TEXTURE_2D, 1, t);
            glTextureStorage2D(*t, 1, f, N, N);
            glTextureParameteri(*t, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        }
    glTextureSubImage2D(tp, 0, 0, 0, N, N, GL_RG, GL_FLOAT, sim.psi.data());
    if (potDirty) {
        potDirty = false;
        glTextureSubImage2D(tv, 0, 0, 0, N, N, GL_RED, GL_FLOAT, sim.V.data());
    }
    // pk: largest |psi|^2. mx: largest |V|. Both set the vertical scale.
    float pk = 0;
    for (auto &c : sim.psi) pk = std::max(pk, std::norm(c));
    float mx = 0;
    for (float q : sim.V) mx = std::max(mx, std::abs(q));
    // The wave spreads and its peak falls. A moving average prevents sudden changes of the height.
    smooth = smooth > 0 ? smooth + (pk - smooth) * .08f : pk;
    float gain = float(9 * height) / std::max(std::max(smooth, pk * .6f), 1e-7f);
    // No vertex buffer: the vertex shader makes the grid from the vertex number.
    glBindVertexArray(0);
    wave.use();
    wave.set("uEye", vec3(v.eye));
    wave.set("uL", float(sim.L));
    wave.set("uGain", gain);
    wave.set("uPotGain", mx > 0 ? 4 / mx : 0);
    glBindTextureUnit(0, tp);
    glBindTextureUnit(1, tv);
    static GLuint vao = 0;
    if (!vao) glCreateVertexArrays(1, &vao);
    glBindVertexArray(vao);
    wave.set("uWhat", 0);
    // 255 x 255 squares, two triangles each. uWhat 0 is the wave.
    glDrawArrays(GL_TRIANGLES, 0, 255 * 255 * 6);
    // uWhat 1 is the potential. It is transparent, thus it must not write to the depth buffer.
    glDepthMask(0);
    r.blend(1);
    wave.set("uWhat", 1);
    glDrawArrays(GL_TRIANGLES, 0, 255 * 255 * 6);
    glDepthMask(1);
    r.blend(0);
    // Each measurement leaves a bright point.
    for (auto h : hits) r.points.push_back({v.rel({h.x, h.y, .4}), 14, {3, 2.6f, 1, 1}});
    r.flush();
    if (preset == Tdse::TwoParticles && engine.ov.labels) {
        engine.label(v, {sim.L / 2, 0, 0}, "position of particle 1", ink(200, 210, 255, 255));
        engine.label(v, {0, sim.L / 2, 0}, "position of particle 2", ink(200, 210, 255, 255));
    }
}
} // namespace qc
