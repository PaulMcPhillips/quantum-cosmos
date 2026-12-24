#include "galaxies.h"
#include "../physics/orbit.h"
#include <algorithm>
#include <glm/gtc/type_ptr.hpp>

namespace qc {

const char *GalaxySpace::info() const {
    static const char *n[] = {
        "In approximately 4 to 10 billion years our galaxy and the Andromeda galaxy can merge. Each "
        "point is the mass of millions of stars.",
        "A disc of stars in a halo of dark matter. Its own gravity makes spiral arms and a bar.",
        "A cloud that rotates slowly collapses under its own gravity and makes a galaxy.",
        "A large galaxy tears a small galaxy into long streams of stars."};
    return n[preset];
}

// Copies the particles from the GPU to the CPU, for the recorder.
GalState &GalaxySpace::state() {
    cpu.pos.resize(N);
    cpu.vel.resize(N);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    glGetNamedBufferSubData(buf[0], 0, N * 16, cpu.pos.data());
    glGetNamedBufferSubData(buf[1], 0, N * 16, cpu.vel.data());
    cpu.time = t;
    return cpu;
}

// Copies the particles from the CPU to the GPU and calculates the first forces.
void GalaxySpace::push() {
    glNamedBufferSubData(buf[0], 0, N * 16, cpu.pos.data());
    glNamedBufferSubData(buf[1], 0, N * 16, cpu.vel.data());
    t = cpu.time;
    std::vector<vec4> z(N, vec4(0));
    glNamedBufferSubData(buf[2], 0, N * 16, z.data());
    pass(1, 0);
}

void GalaxySpace::seek(double x) {
    x = std::max(0., x);
    if (x < t) {
        double at;
        if (auto *s = rec.rewind(x, at)) {
            cpu = *s;
            push();
        }
    }
    target = x > t + dtM ? x : -1;
}

// Runs the compute shader one time. Pass 0: half kick and drift. Pass 1: forces and second half kick.
void GalaxySpace::pass(int p, double dt) {
    comp.use();
    comp.set("uN", N);
    comp.set("uPass", p);
    comp.set("uDt", float(dt));
    comp.set("uSoft2", float(soft * soft));
    comp.set("uG", float(G * gScale));
    for (int i = 0; i < 3; ++i) glBindBufferBase(GL_SHADER_STORAGE_BUFFER, i, buf[i]);
    glDispatchCompute((N + 255) / 256, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
}

void GalaxySpace::advance(int n) {
    for (int i = 0; i < n; ++i) {
        pass(0, dtM);
        pass(1, dtM);
        t += dtM;
    }
    glFinish();
} // glFinish: the time limit must include the GPU work

void GalaxySpace::galaxy(int first, int n, double M, double Rd, dvec3 c, dvec3 vel, dvec3 axis, int type,
                         Rng &g) { // exponential disc 5 %, bulge 1.5 %, dark halo (Hernquist) 93.5 %
    double fh = .935, a = Rd * 8;
    int nh = int(n * .42), nb = int(n * .1), nd = n - nh - nb;
    axis = glm::normalize(axis);
    dvec3 e1 = glm::normalize(glm::cross(axis, std::abs(axis.z) < .9 ? dvec3(0, 0, 1) : dvec3(1, 0, 0))),
          e2 = glm::cross(axis, e1);
    auto enc = [&](double r) {
        double x = r / Rd;
        return M * (fh * r * r / ((r + a) * (r + a)) + .05 * (1 - (1 + x) * std::exp(-x)) +
                    .015 * r * r / ((r + .5) * (r + .5)));
    };
    for (int i = 0; i < n; ++i) {
        dvec3 p, v;
        double m;
        int ty;
        if (i < nh) {
            double u = std::sqrt(g.uniform() * .7), r = a * u / (1 - u);
            p = g.direction() * r;
            double s = std::sqrt(G * enc(r) / r / 2.6);
            v = dvec3(g.normal(), g.normal(), g.normal()) * s;
            m = M * fh * .7 / nh;
            ty = 0;
        } else if (i < nh + nb) {
            double u = std::sqrt(g.uniform() * .8), r = .5 * u / (1 - u);
            p = g.direction() * r;
            double s = std::sqrt(G * enc(r) / std::max(r, .1) / 3);
            v = dvec3(g.normal(), g.normal(), g.normal()) * s;
            m = M * .015 / nb;
            ty = 2;
        } else {
            double r;
            do r = -Rd * std::log((1 - g.uniform()) * (1 - g.uniform()));
            while (r > Rd * 6);
            double an = g.range(0, 2 * k::pi), z = g.normal() * Rd * .07,
                   vc = std::sqrt(G * enc(r) * r * r / std::pow(r * r + soft * soft, 1.5)), sg = .13 * vc;
            p = e1 * (r * cos(an)) + e2 * (r * sin(an)) + axis * z;
            v = (e2 * cos(an) - e1 * sin(an)) * (vc * .985 + g.normal() * sg * .7) +
                (e1 * cos(an) + e2 * sin(an)) * (g.normal() * sg) + axis * (g.normal() * sg * .5);
            m = M * .05 / nd;
            ty = g.uniform() < .22 ? 4 : type;
        }
        cpu.pos[first + i] = vec4(vec3(p + c), float(m));
        cpu.vel[first + i] = vec4(vec3(v + vel), float(ty));
    }
}

void GalaxySpace::choose(int i) {
    preset = i;
    start();
}

// Makes the particles of the selected experiment.
void GalaxySpace::start() {
    if (!vao) glCreateVertexArrays(1, &vao);
    for (auto &b : buf) {
        if (b) glDeleteBuffers(1, &b);
        glCreateBuffers(1, &b);
        glNamedBufferData(b, N * 16, nullptr, GL_DYNAMIC_COPY);
    }
    cpu.pos.assign(N, vec4(0));
    cpu.vel.assign(N, vec4(0));
    cpu.time = 0;
    Rng g{uint64_t(preset * 100 + 7)};
    dtM = 2;
    double view = 60;
    if (preset == 0) {
        double M1 = 100, M2 = 130, D = 130;
        double v = std::sqrt(2 * G * (M1 + M2) / D) * .92;
        galaxy(0, N / 2, M1, 2.9, {-D * .565, 0, 0}, dvec3(v * .565, v * .05, 0), {.2, -.6, .8}, 1, g);
        galaxy(N / 2, N - N / 2, M2, 4.2, {D * .435, 0, 0}, dvec3(-v * .435, -v * .04, 0), {-.5, .3, .8}, 3,
               g);
        view = 135;
    } else if (preset == 1) {
        galaxy(0, N, 100, 2.9, {0, 0, 0}, {0, 0, 0}, {0, 0, 1}, 1, g);
        view = 48;
    } else if (preset == 2) {
        for (int i = 0; i < N; ++i) {
            double r = 45 * std::cbrt(g.uniform());
            dvec3 p = g.direction() * r;
            double w = .62 * std::sqrt(G * 100 / std::pow(45., 3));
            int ty = i % 5 == 0 ? 4 : i % 3 == 0 ? 6 : 1;
            dvec3 v = dvec3(-p.y, p.x, 0) * w + dvec3(g.normal(), g.normal(), g.normal()) * (18 * KMS);
            cpu.pos[i] = vec4(vec3(p), 100.f / N);
            cpu.vel[i] = vec4(vec3(v), float(ty));
        }
        view = 130;
    } else {
        int n = N * 4 / 5;
        galaxy(0, n, 100, 2.9, {0, 0, 0}, {0, 0, 0}, {0, 0, 1}, 1, g);
        galaxy(n, N - n, 5, 1.0, {42, 0, 12}, dvec3(-20, 95, 30) * KMS, {1, .3, .2}, 3, g);
        view = 100;
    }
    push();
    rate = 60;
    cam.minDist = 2;
    cam.maxDist = 900;
    cam.setDist(view);
    cam.pitch = .7;
    begin(40, preset == 0 ? 6000 : 4000, 160);
}

std::string GalaxySpace::timeText(double x) const {
    char b[48];
    snprintf(b, 48, "%.0f million years", x);
    return b;
}

std::string GalaxySpace::rateText() const {
    return number(rate) + " million years per second" + (slow ? " (limit of the GPU)" : "");
}

// Draws two light points for each particle: a small one, and a large one that is soft and weak. Each
// particle stands for millions of stars, thus its light fills the space between the particles.
void GalaxySpace::draw(const View &v) {
    auto &r = engine.r;
    r.ao = 0;
    r.exposure = 1;
    r.bloom = .12f; // little bloom, thus the single stars stay sharp
    r.fxaa = false; // this scene has no edges. The smoothing would only make the stars soft.
    glDepthMask(0);
    r.blend(2);
    pts.use();
    pts.set("uEye", vec3(v.eye));
    // One galaxy with all the particles is two times as dense as a pair, thus each particle gets less
    // light.
    double share = preset == 1 || preset == 3 ? .5 : 1;
    pts.set("uBright", float(bright * share * .3 * std::sqrt(24576. / N)));
    pts.set("uHalo", halo || engine.ov.gravity ? .5f : 0.f);
    pts.set("uColour", int(speedCol));
    pts.set("uSoft", float(glow));
    // Size of an object of 1 kpc at a distance of 1 kpc, in pixels
    pts.set("uPix", float(r.h / 2. / std::tan(cam.fov / 2)));
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buf[0]);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, buf[1]);
    glBindVertexArray(vao);
    // First the soft light of the stars that are too small to see, then the sharp stars. The sharp pass
    // draws `sub` stars for each particle, thus the galaxy shows single stars and not a smooth fog.
    for (int glow = 1; glow >= 0; --glow) {
        pts.set("uGlow", glow);
        pts.set("uSub", glow ? 1 : sub);
        glDrawArrays(GL_POINTS, 0, glow ? N : N * sub);
    }
    glDepthMask(1);
    r.blend(0);
}
} // namespace qc
