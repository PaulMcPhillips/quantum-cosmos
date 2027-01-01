#include "flatdisc.h"
#include <algorithm>

namespace qc {
FlatDisc::FlatDisc() {
    glCreateVertexArrays(1, &vao); // empty: planet.vert makes its corners itself
    for (GLuint *t : {&way, &matter}) {
        glCreateTextures(GL_TEXTURE_3D, 1, t);
        glTextureStorage3D(*t, 1, t == &way ? GL_RGBA32F : GL_RGBA16F, DiscField::kWide, DiscField::kWide,
                           DiscField::kHigh);
        glTextureParameteri(*t, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTextureParameteri(*t, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        for (GLenum w : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R})
            glTextureParameteri(*t, w, GL_CLAMP_TO_EDGE);
    }
}

FlatDisc::~FlatDisc() {
    glDeleteTextures(1, &way);
    glDeleteTextures(1, &matter);
}

void FlatDisc::show(const LiveFall &fall, double time) {
    time = std::min(time, fall.ready());
    if (time == shown) return;
    shown = time;
    size = fall.spacing();
    fall.at(time, moment);
    field.build(moment, fall.start(), fall.iron(), size);
    metal = fall.iron();
    const glm::ivec3 n = field.n;
    glTextureSubImage3D(way, 0, 0, 0, 0, n.x, n.y, n.z, GL_RGBA, GL_FLOAT, field.way.data());
    glTextureSubImage3D(matter, 0, 0, 0, 0, n.x, n.y, n.z, GL_RGBA, GL_FLOAT, field.matter.data());
}

double FlatDisc::reach() const {
    const vec3 a = glm::abs(field.low), b = glm::abs(field.low + vec3(field.n) * DiscField::kCell);
    return 1000. * glm::length(glm::max(a, b));
}

void FlatDisc::draw(Renderer &r, const Look &l) {
    if (shown < 0) return;
    const float R = float(reach()); // km
    s.use();
    s.set("uCentre", l.centre / R); // for planet.vert: the rectangle that covers a ball with the radius R
    s.set("uOuter", 1.f);
    s.set("uUnit", R);
    s.set("uAxes", l.axes);
    // The camera in the axes of the disc, 1000 km
    s.set("uEye", glm::transpose(l.axes) * (-l.centre / 1000.f));
    s.set("uSun", glm::transpose(l.axes) * l.sun);
    s.set("uSunColour", l.sunColour);
    s.set("uFill", l.fill);
    s.set("uLow", field.low);
    s.set("uSize", vec3(field.n) * DiscField::kCell);
    const FlatEarth disc;
    s.set("uDisc",
          vec4(disc.radius / 1000, disc.thickness() / 2000, disc.wallHeight / 1000, disc.wallWidth / 1000));
    s.set("uTime", float(shown / 3600));
    s.set("uTurned", float(moment.now.turned));
    s.set("uSeconds", l.seconds);
    s.set("uClouds", l.clouds ? 1.f : 0.f);
    const GLuint tex[6] = {way,
                           matter,
                           r.textures.get("8k_earth_daymap.jpg"),
                           r.textures.get("h_earth.png"),
                           r.textures.get("8k_earth_clouds.jpg", false),
                           r.textures.get("8k_earth_nightmap.jpg")};
    s.set("uMaps", tex[2] && tex[3] ? 1 : 0);
    glBindTextures(0, 6, tex);
    r.blend(1);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // The pieces that fly alone. Each one stands for a cloud of stones and drops, thus it becomes some small
    // rocks side by side.
    struct Rock {
        vec4 pos, look, more;
    };

    std::vector<Rock> rocks;
    for (int i : field.single) {
        const vec3 p = moment.place[size_t(i)];
        if (glm::length(p) > 390) continue; // it waits at the border of the numbers, see DiscFrame
        const float T = moment.heat[size_t(i)];
        const vec3 colour = metal[size_t(i)] ? vec3(.34f, .32f, .31f) : vec3(.36f, .31f, .26f);
        Rng g{uint64_t(i) * 31 + 7};
        for (int q = 0; q < 4; ++q) {
            const vec3 to = p + vec3(g.direction()) * float(size * (.2 + .9 * g.uniform()));
            rocks.push_back({vec4(l.centre + l.axes * (to * 1000.f), float(1000 * size * g.range(.03, .12))),
                             vec4(colour, std::min(T, 2000.f)), vec4(float(g.uniform()), .9f, .8f, 0)});
        }
    }
    if (!rocks.empty()) {
        pieces.upload(rocks.data(), rocks.size());
        rock.use();
        rock.set("uSunPos", l.sun * 1.5e8f);
        rock.set("uSunColour", l.sunColour);
        rock.set("uBlocks", 0);
        pieces.draw(GL_TRIANGLE_STRIP);
    }
    r.blend(0);
}
} // namespace qc
