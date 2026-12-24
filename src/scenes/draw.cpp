#include "draw.h"
#include "../core/orbit.h"
#include <algorithm>

namespace qc {
void drawStar(App &a, Shader &s, const View &v, dvec3 centre, double radius, double T, float power,
              const mat3 &rot, GLuint tex) {
    static GLuint vao = 0; // the shader makes the corners itself, but OpenGL needs an (empty) vertex array
    if (!vao) glCreateVertexArrays(1, &vao);
    vec3 c = vec3((centre - v.eye) / radius);
    a.r.blend(1);
    s.use();
    s.set("uCentre", c);
    s.set("uOuter", 5.f);
    s.set("uRot", rot);
    s.set("uTemp", float(T));
    s.set("uUnit", float(radius));
    s.set("uPower", power);
    s.set("uSeed", float(T * .001));
    s.set("uHasTex", tex ? 1 : 0);
    glBindTextureUnit(0, tex);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    a.r.blend(0);
}

// The points of the line are close together near the body, because the camera is frequently there. The line
// is bright behind the body and weak in front of it.
void orbitLine(App &a, const View &v, dvec3 centre, double mu, dvec3 r, dvec3 vel, vec4 c, float width) {
    auto e = elementsFromState(mu, r, vel);
    if (!(e.e < .9995) || e.a <= 0) return;
    dvec3 p, q;
    orbitAxes(e.i, e.node, e.peri, p, q);
    double E0 = solveKepler(e.M, e.e), b = std::sqrt(1 - e.e * e.e);
    vec3 last;
    const int N = 240;
    for (int i = 0; i <= N; ++i) {
        double s = i * 2. / N - 1, E = E0 + k::pi * s * std::abs(s) * (.15 + .85 * std::abs(s));
        vec3 x = v.rel(centre + e.a * ((cos(E) - e.e) * p + b * sin(E) * q));
        if (i) {
            float f = float(.18 + .82 * std::pow(1 - std::clamp(-s, 0., 1.), 1.) * (s < 0 ? 1 : .35));
            vec4 k_ = c;
            k_.a *= f;
            a.r.line(last, x, k_, k_, width);
        }
        last = x;
    }
}

void circleLine(App &a, const View &v, dvec3 centre, double radius, vec4 colour, dvec3 x, dvec3 y,
                float width) {
    vec3 last;
    for (int q = 0; q <= 160; ++q) {
        double t = q * k::pi / 80;
        vec3 p = v.rel(centre + (x * cos(t) + y * sin(t)) * radius);
        if (q) a.r.line(last, p, colour, colour, width);
        last = p;
    }
}

// ------------------------------------------------------------------ The light meter

// The size is the radius in the picture as a part of half the picture height.
bool LightMeter::sees(const View &v, dvec3 place, double radius) {
    dvec3 d = place - v.eye;
    double dist = glm::length(d);
    if (v.pixels(radius, dist) / (v.h * .5) < .004) return false;
    // Is a part of the body in the picture?
    double off = std::acos(std::clamp(glm::dot(d / dist, dvec3(v.fwd)), -1., 1.)),
           half = std::atan(v.tanHalf * std::hypot(1., double(v.aspect())));
    return off - std::asin(std::min(1., radius / dist)) <= half;
}

void LightMeter::body(const View &v, dvec3 place, double radius, double day, double albedo) {
    if (!sees(v, place, radius)) return;
    double size = v.pixels(radius, glm::distance(place, v.eye)) / (v.h * .5),
           area = std::min(size * size, 1.), w = area * (.1 + day);
    sum += w * std::log(albedo);
    weight += w;
    lit += area * day;
}

void LightMeter::sun(const View &v, dvec3 place, double radius) {
    dvec3 d = place - v.eye;
    double size = v.pixels(radius, glm::length(d)) / (v.h * .5);
    if (glm::dot(d, dvec3(v.fwd)) > 0) star = std::max(star, std::clamp((size - .04) / .3, 0., 1.));
}

void LightMeter::end(double wall) {
    double part = std::clamp(weight / .02, 0., 1.);
    double wantE = weight > 0 ? 1 + (std::pow(.31 / std::exp(sum / weight), .62) - 1) * part : 1,
           wantA = std::clamp(lit / .08, 0., 1.);
    wantE = glm::mix(wantE, .8, star);
    wantA = std::max(wantA, star);
    double f = last >= 0 ? 1 - std::exp(-(wall - last) / .45) : 1;
    last = wall;
    exposure += (wantE - exposure) * f;
    dark += (wantA - dark) * f;
}

// ------------------------------------------------------------------ The sky

void StarField::load() {
    stars = loadStars(findPath("data"));
    mesh.upload(stars.data(), stars.size(), false);
    // The axes of the galaxy: z = its north pole, x = the direction to its centre (values for the year 2000).
    auto dir = [](double ra, double de) {
        ra *= k::pi / 180;
        de *= k::pi / 180;
        return equatorialToEcliptic({cos(de) * cos(ra), cos(de) * sin(ra), sin(de)});
    };
    dvec3 z = dir(192.85948, 27.12825), x = dir(266.40499, -28.93617);
    x = glm::normalize(x - z * glm::dot(x, z));
    toWorld = mat3(vec3(x), vec3(glm::cross(z, x)), vec3(z));
}

void StarField::drawStars(vec3 eye, double years, float bright, float fade) {
    s.use();
    s.set("uEye", eye);
    s.set("uYears", float(years));
    s.set("uBright", bright);
    s.set("uFade", fade);
    mesh.draw(GL_POINTS);
}

void StarField::draw(Renderer &r, const LightMeter &m) {
    MilkyWay::Look look;
    look.toWorld = toWorld;
    glDisable(GL_DEPTH_TEST);
    milky.draw(r, look, float(.035 * (1 - .95 * m.dark)), true);
    r.blend(2);
    glDepthMask(0);
    drawStars(vec3(0), 25, float(16 * (1 - .6 * m.dark) / m.exposure), 1);
    glDepthMask(1);
    r.blend(0);
    glEnable(GL_DEPTH_TEST);
}
} // namespace qc
