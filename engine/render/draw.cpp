#include "draw.h"
#include "../physics/orbit.h"
#include "weathermap.h"
#include <algorithm>

namespace qc {
void drawStar(Engine &a, Shader &s, const View &v, dvec3 centre, double radius, double T, float power,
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

    // The plasma of the surface. One model is enough for all the stars, because the picture holds only
    // the pattern of the cells and not the star itself. It lives as long as the program: a static
    // object would give its texture back after OpenGL has already gone.
    static StarPlasma *plasma = new StarPlasma();
    static double last = 0;
    const double step = std::clamp(a.wall - last, 0., .2); // a long frame must not make a long step
    last = a.wall;
    float strength = 0;
    // The gas of a star turns over in about ten minutes. The model runs 150 times faster than the real
    // time, thus a person sees the cells grow and go while the clock of the game stands still or runs
    // over thousands of years: the boiling of a star belongs to the eye, not to the date.
    const GLuint plas = plasma->map(T, 24.47, v.pixels(radius, glm::length(centre - v.eye)), step * 150,
                                    strength);
    s.set("uPlasma", strength);
    glBindTextureUnit(1, plas);

    glBindVertexArray(vao);
    // First the corona. It is only light, thus it does not hide other objects: it writes no depth.
    for (int part = 0; part < 2; ++part) {
        s.set("uPart", part);
        glDepthMask(part == 1);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    a.r.blend(0);
}

// The points of the line are close together near the body, because the camera is frequently there. The line
// is bright behind the body and weak in front of it.
void orbitLine(Engine &a, const View &v, dvec3 centre, double mu, dvec3 r, dvec3 vel, vec4 c, float width,
               bool open) {
    auto e = elementsFromState(mu, r, vel);
    const bool ellipse = e.e < .9995 && e.a > 0;
    if (!ellipse && !open) return;
    dvec3 p, q;
    double E0 = 0, b = 0;
    if (ellipse) {
        orbitAxes(e.i, e.node, e.peri, p, q);
        E0 = solveKepler(e.M, e.e);
        b = std::sqrt(1 - e.e * e.e);
    }
    // An open orbit has no end. Show the places in this time before and after the present date, in s.
    const double reach = 6 * glm::length(r) / glm::length(vel);
    vec3 last;
    const int N = 240;
    for (int i = 0; i <= N; ++i) {
        double s = i * 2. / N - 1, E = E0 + k::pi * s * std::abs(s) * (.15 + .85 * std::abs(s));
        dvec3 place, speed;
        if (ellipse)
            place = e.a * ((cos(E) - e.e) * p + b * sin(E) * q);
        else
            propagate(mu, r, vel, reach * s * std::abs(s), place, speed);
        vec3 x = v.rel(centre + place);
        if (i) {
            float f = float(.18 + .82 * std::pow(1 - std::clamp(-s, 0., 1.), 1.) * (s < 0 ? 1 : .35));
            vec4 k_ = c;
            k_.a *= f;
            a.r.line(last, x, k_, k_, width);
        }
        last = x;
    }
}

void circleLine(Engine &a, const View &v, dvec3 centre, double radius, vec4 colour, dvec3 x, dvec3 y,
                float width) {
    vec3 last;
    for (int q = 0; q <= 160; ++q) {
        double t = q * k::pi / 80;
        vec3 p = v.rel(centre + (x * cos(t) + y * sin(t)) * radius);
        if (q) a.r.line(last, p, colour, colour, width);
        last = p;
    }
}

// Dust: each grain leaves the comet and follows its own orbit, with less gravity because the light pushes it
// (Finson & Probstein, 1968). Ions: the solar wind takes them straight away from the star.
void cometTail(Engine &engine, const View &v, dvec3 star, dvec3 h, dvec3 vel, double mu, double push,
               double active, int id) {
    double r = glm::length(h);
    dvec3 p = star + h * k::au_km;
    double d = glm::distance(p, v.eye);
    if (active < .3 || d > 40 * k::au_km) return;
    float I = float(std::min(1.4, active * .09));
    const int N = 1500;
    std::vector<PointInstance> g(N);
    float comaPx = std::clamp(v.pixels(1.2e5, d), 4.f, 600.f);
    engine.r.points.push_back({v.rel(p), comaPx, vec4(.35f, .75f, .6f, 1) * I * .5f});
    parallelFor(
        N,
        [&](int a, int b) {
            for (int i = a; i < b; ++i) {
                Rng q{uint64_t(id * 100003 + i) * 2654435761ull};
                // `beta`: force of the light / force of gravity. It is large for small grains.
                double beta = .02 * std::pow(60., q.uniform()) * push,
                       age = 75 * std::pow(q.uniform(), 1.4) * std::min(1., r);
                dvec3 rr, rv;
                propagate(mu, h, vel, -age, rr, rv); // the comet at the time when the grain left it
                rv += q.direction() * (.35 / 1731.46);
                dvec3 g1, g2;
                if (beta < .98)
                    propagate(mu * (1 - beta), rr, rv, age, g1, g2);
                else
                    g1 = rr + rv * age;
                dvec3 w = star + g1 * k::au_km;
                double dd = glm::distance(w, v.eye);
                float s = std::clamp(v.pixels(9e5 + glm::distance(w, p) * .07, dd), 2.5f, 90.f);
                g[i] = {v.rel(w), s,
                        vec4(1, .86f, .62f, 1) *
                            (I * .075f * float(1.3 - age / 75) * std::min(1.f, 700 / (s * s) + .12f))};
            }
        },
        64);
    engine.r.points.insert(engine.r.points.end(), g.begin(), g.end());
    dvec3 wind = glm::normalize(h) * 400. - vel * (k::au_km / 86400);
    for (int i = 0; i < 260; ++i) {
        Rng q{uint64_t(id * 77 + i) + 5};
        double age = std::pow(i / 260., 1.3) * 86400 * 1.6;
        dvec3 w = p + wind * age + q.direction() * (age * 7. * q.uniform() + 3000);
        float s = std::clamp(v.pixels(3e5 + age * 6, glm::distance(w, v.eye)), 2.f, 60.f);
        engine.r.points.push_back(
            {v.rel(w), s,
             vec4(.3f, .55f, 1, 1) * (I * .16f * float(1 - i / 260.) * std::min(1.f, 500 / (s * s) + .15f))});
    }
}

// A net with a side of 2 S around the point c. It goes down where gravity is strong: the depth follows the
// potential (the energy per kg) of all bodies together.
void gravityNet(Engine &engine, const View &v, dvec3 c, double S, const std::vector<Weight> &bodies) {
    const int N = 84;
    std::vector<double> h((N + 1) * (N + 1));
    auto at = [&](int i, int j) {
        return c + dvec3((i / double(N) * 2 - 1) * S, (j / double(N) * 2 - 1) * S, 0);
    };
    parallelFor(
        N + 1,
        [&](int a, int e) {
            for (int j = a; j < e; ++j)
                for (int i = 0; i <= N; ++i) {
                    dvec3 p = at(i, j);
                    double q = 0;
                    for (auto &b : bodies) {
                        dvec3 d = b.r - p;
                        q += b.gm /
                             std::sqrt(d.x * d.x + d.y * d.y + std::pow(std::max(b.radius, S * .012), 2));
                    }
                    h[j * (N + 1) + i] = q;
                }
        },
        4);
    double mn = 1e300, mx = -1e300;
    for (double q : h) mn = std::min(mn, q), mx = std::max(mx, q);
    // The potential of a star is a million times stronger than the potential of a planet. The power .42 makes
    // the small holes visible, too.
    auto pt = [&](int i, int j) {
        double q = (h[j * (N + 1) + i] - mn) / std::max(mx - mn, 1e-30);
        return std::pair{v.rel(at(i, j) - dvec3(0, 0, S * (.04 + .34 * std::pow(q, .42)))),
                         float(std::pow(q, .3))};
    };
    for (int j = 0; j <= N; ++j)
        for (int i = 0; i <= N; ++i) {
            auto [p, q] = pt(i, j);
            float edge = 1 - std::max(std::abs(i * 2.f / N - 1), std::abs(j * 2.f / N - 1));
            vec4 col(heat(q * .9f), .12f + .4f * std::min(edge * 4, 1.f));
            if (i < N) engine.r.line(p, pt(i + 1, j).first, col, col, 1.1f);
            if (j < N) engine.r.line(p, pt(i, j + 1).first, col, col, 1.1f);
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
    // The exposure of one picture is the start value for the next picture. Thus one value that is not a
    // number would make all later pictures black.
    if (!std::isfinite(w)) return;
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

// Draws the 12 edges of a cube with side b and its centre at the origin.
void drawBox(Engine &a, const View &v, double b, vec4 c) {
    for (int i = 0; i < 12; ++i) {
        // ax is the direction of the edge: 4 edges for each axis. The bits of i select the corner.
        int ax = i / 4;
        dvec3 p(0), q(0);
        p[(ax + 1) % 3] = q[(ax + 1) % 3] = (i & 1 ? .5 : -.5) * b;
        p[(ax + 2) % 3] = q[(ax + 2) % 3] = (i & 2 ? .5 : -.5) * b;
        p[ax] = -b / 2;
        q[ax] = b / 2;
        a.r.line(v.rel(p), v.rel(q), c, c, 1.2f);
    }
}

// The field lines of a magnet in the middle of the star. Each line has the form r = size * sin^2(angle).
void magnetLines(Engine &e, const View &v, std::initializer_list<double> sizes) {
    const vec4 c(.4f, .6f, 1, .5f);
    for (int q = 0; q < 10; ++q)
        for (double size : sizes) {
            vec3 last;
            for (int i = 0; i <= 40; ++i) {
                const double th = .12 + i * (k::pi - .24) / 40, R = size * sin(th) * sin(th),
                             a = q * k::pi / 5;
                const vec3 x = v.rel({R * sin(th) * cos(a), R * sin(th) * sin(a), R * cos(th)});
                if (i) e.r.line(last, x, c, c, 1.3f);
                last = x;
            }
        }
}

// A circle around the star, with a name.
void namedCircle(Engine &e, const View &v, double R, vec4 c, const char *text) {
    circleLine(e, v, {0, 0, 0}, R, c, {1, 0, 0}, {0, 1, 0}, 2);
    if (*text) e.label(v, {0, R, 0}, text, ink(vec3(c)));
}

// The light of the star decides where water is ice and where it is liquid.
void lightZones(Engine &e, const View &v, double light, double snow) {
    namedCircle(e, v, snow, {.4f, .7f, 1, .8f}, "snow line: ice is solid outside");
    namedCircle(e, v, .95 * std::sqrt(light), {.3f, 1, .4f, .8f}, "habitable zone");
    namedCircle(e, v, 1.67 * std::sqrt(light), {.3f, 1, .4f, .8f}, "");
}
} // namespace qc
