#include "blackhole.h"
#include <algorithm>
#include <glm/gtc/type_ptr.hpp>

namespace qc {

const char *BlackHoleSpace::info() const {
    return "Each pixel follows a light ray through curved space (Schwarzschild metric). The disc looks "
           "bent because the gravity bends the light from behind the hole. One side is brighter because "
           "the gas moves toward you.";
}

// Moves the stars. The number of sub-steps increases near the horizon.
void BlackHoleSpace::advance(int n) {
    for (int c = 0; c < n; ++c) {
        for (auto &p : s.p) {
            if (p.lost) continue;
            double L2 = glm::dot(glm::cross(p.r, p.v), glm::cross(p.r, p.v));
            auto acc = [&](dvec3 r) {
                double q = glm::length(r);
                return -.5 * r / (q * q * q) * (1 + 3 * L2 / (q * q));
            };
            int sub = std::max(1, int(.4 / std::pow(glm::length(p.r) / 8, 1.5)));
            double h = .05 / sub;
            for (int i = 0; i < sub; ++i) {
                p.v += .5 * h * acc(p.r);
                p.r += h * p.v;
                p.v += .5 * h * acc(p.r);
                if (glm::length(p.r) < 1.02) {
                    p.lost = true;
                    ++captured;
                    break;
                }
            }
        }
        s.time += .05;
    }
} // exact geodesic of a mass in proper time: a = -GM/r^2 (1 + 3 L^2 / r^2 c^2)

// Adds a star. The factor f is 1 for the relativistic circular orbit.
void BlackHoleSpace::add(double r, double f, double incl, vec3 c, double size) {
    if (s.p.size() >= 6) s.p.erase(s.p.begin());
    double v = f * std::sqrt(.5 / r / (1 - 1.5 / r));
    s.p.push_back({{r, 0, 0}, dvec3(0, cos(incl), sin(incl)) * v, size, c, false});
    trail.assign(s.p.size(), {});
}

// Two stars orbit the hole at the start.
void BlackHoleSpace::start() {
    s = {};
    captured = 0;
    add(9, 1, .35, {1, .75f, .4f}, .55);
    add(17, .8, -.5, {.45f, .65f, 1}, .8);
    rate = 12;
    cam.minDist = 1.8;
    cam.maxDist = 200;
    if (!ready) {
        cam.setDist(22);
        cam.pitch = .16;
        cam.fov = .85;
    }
    begin(10, 3000);
    trail.assign(s.p.size(), {});
}

// Saves the path of each star for the trails.
void BlackHoleSpace::update(double dt) {
    Stepped::update(dt);
    if (trail.size() != s.p.size()) trail.assign(s.p.size(), {});
    for (size_t i = 0; i < s.p.size(); ++i) {
        auto &t = trail[i];
        if (playing && !s.p[i].lost && (t.empty() || glm::distance(t.back(), s.p[i].r) > .15))
            t.push_back(s.p[i].r);
        if (t.size() > 900) t.erase(t.begin());
    }
}

// The hole at 2/3 resolution, then the trails and the net of curved space.
void BlackHoleSpace::draw(const View &v) {
    auto &r = engine.r;
    r.ao = 0;
    r.exposure = 1;
    r.bloom = .09f;
    int w = std::max(1, r.w * 2 / 3), h = std::max(1, r.h * 2 / 3);
    if (w != fw || h != fh) {
        if (tex) glDeleteTextures(1, &tex);
        if (!fbo) glCreateFramebuffers(1, &fbo);
        glCreateTextures(GL_TEXTURE_2D, 1, &tex);
        glTextureStorage2D(tex, 1, GL_RGBA16F, w, h);
        glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, tex, 0);
        fw = w;
        fh = h;
    } // 2/3 resolution keeps the frame rate high
    GLuint old = sceneFbo();
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, w, h);
    View lo = v;
    r.uploadFrame(lo);
    glDisable(GL_DEPTH_TEST);
    hole.use();
    hole.set("uEye", vec3(v.eye));
    hole.set("uTime", float(s.time));
    hole.set("uDiscIn", 3.f);
    hole.set("uDiscOut", float(discOut));
    hole.set("uTemp", float(temp));
    hole.set("uDiscOn", float(disc));
    hole.set("uJet", engine.ov.magnetic ? 1.f : 0.f);
    hole.set("uLensing", float(lens));
    hole.set("uSky", .8f);
    hole.set("uDoppler", float(dopp));
    vec4 b[6], c[6];
    int n = 0;
    for (auto &p : s.p)
        if (!p.lost) {
            b[n] = vec4(vec3(p.r), p.radius);
            c[n++] = vec4(p.colour, 2.2f);
        }
    hole.set("uBodies", n);
    if (n) {
        hole.set("uBody", b, n);
        hole.set("uBodyCol", c, n);
    }
    r.fullscreen();
    glBindFramebuffer(GL_FRAMEBUFFER, old);
    glViewport(0, 0, r.w, r.h);
    blit.use();
    glBindTextureUnit(0, tex);
    r.fullscreen();
    if (engine.ov.paths)
        for (size_t i = 0; i < trail.size() && i < s.p.size(); ++i)
            for (size_t j = 1; j < trail[i].size(); ++j) {
                float f = float(j) / trail[i].size() * .6f;
                dvec3 a = trail[i][j - 1], q = trail[i][j];
                dvec3 m = q - v.eye;
                double along = glm::dot(-v.eye, glm::normalize(m));
                if (glm::length(m) > along && glm::length(glm::cross(v.eye, glm::normalize(m))) < 2.6)
                    continue;
                r.line(v.rel(a), v.rel(q), vec4(s.p[i].colour, f), vec4(s.p[i].colour, f), 1.6f);
            }
    if (engine.ov.gravity) {
        auto z = [](double R) { return 2 * std::sqrt(std::max(R - 1, 0.)) - 11; };
        vec4 c2(.3f, .55f, 1, .45f);
        for (int q = 0; q < 36; ++q) {
            double a = q * k::pi / 18;
            vec3 l;
            for (int i = 0; i <= 40; ++i) {
                double R = 1 + 24 * std::pow(i / 40., 2);
                vec3 x = v.rel({R * cos(a), R * sin(a), z(R)});
                if (i) r.line(l, x, c2, c2, 1.2f);
                l = x;
            }
        }
        for (int i = 0; i <= 14; ++i) {
            double R = 1 + 24 * std::pow(i / 14., 2);
            vec3 l;
            for (int q = 0; q <= 72; ++q) {
                double a = q * k::pi / 36;
                vec3 x = v.rel({R * cos(a), R * sin(a), z(R)});
                if (q) r.line(l, x, c2, c2, 1.2f);
                l = x;
            }
        }
    }
    r.flush();
    glEnable(GL_DEPTH_TEST);
    if (engine.ov.labels)
        for (size_t i = 0; i < s.p.size(); ++i)
            if (!s.p[i].lost) {
                char t[64];
                snprintf(t, 64, "star %d: %.2f c", int(i + 1),
                         glm::length(s.p[i].v) / std::sqrt(1 + glm::dot(s.p[i].v, s.p[i].v)));
                engine.label(v, s.p[i].r, t, ink(220, 220, 240, 220), -14);
            }
}
} // namespace qc
