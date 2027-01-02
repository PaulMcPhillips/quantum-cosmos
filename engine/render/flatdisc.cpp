#include "flatdisc.h"
#include <algorithm>

namespace qc {
FlatDisc::FlatDisc() {
    glCreateVertexArrays(1, &vao); // empty: planet.vert makes its corners itself
    for (GLuint *t : {&way, &matter}) {
        glCreateTextures(GL_TEXTURE_3D, 1, t);
        glTextureStorage3D(*t, 1, t == &way ? GL_RGBA32F : GL_RGBA16, DiscField::kWide, DiscField::kWide,
                           DiscField::kHigh);
        glTextureParameteri(*t, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTextureParameteri(*t, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        for (GLenum w : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R})
            glTextureParameteri(*t, w, GL_CLAMP_TO_EDGE);
    }
    // The empty blocks. The shader reads one block without a mean of its neighbours.
    glCreateTextures(GL_TEXTURE_3D, 1, &empty);
    glTextureStorage3D(empty, 1, GL_R8, DiscField::kWide / DiscField::kBlock,
                       DiscField::kWide / DiscField::kBlock, DiscField::kHigh / DiscField::kBlock);
    glTextureParameteri(empty, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(empty, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    thread = std::thread([this] { work(); });
}

FlatDisc::~FlatDisc() {
    {
        std::lock_guard<std::mutex> l(m);
        quit = true;
    }
    wake.notify_all();
    thread.join();
    glDeleteTextures(1, &way);
    glDeleteTextures(1, &matter);
    glDeleteTextures(1, &empty);
}

void FlatDisc::forget() {
    shown = wanted = -1;
    // The thread can still work on the old fall. The next show() waits for it and throws its grid away.
}

void FlatDisc::show(const LiveFall &fall, double time) {
    time = std::min(time, fall.ready());
    wanted = time;
    if (shown < 0) { // there is no old picture that could stay: make the grid here
        if (building >= 0) {
            std::unique_lock<std::mutex> l(m);
            wake.wait(l, [&] { return done; });
            done = false;
            building = -1;
        }
        size = fall.spacing();
        first = fall.start();
        metal = fall.iron();
        fall.at(time, front.moment);
        build(front);
        upload();
        spin = 0;
        shown = time;
        return;
    }
    if (building >= 0) {
        {
            std::lock_guard<std::mutex> l(m);
            if (!done) return;
            done = false;
        }
        std::swap(front, back);
        upload();
        const DiscFrame &a = back.moment.now, &b = front.moment.now; // before and now
        spin = b.time != a.time ? (b.turned - a.turned) / (b.time - a.time) : 0;
        shown = building;
        building = -1;
    }
    if (time == shown) return;
    fall.at(time, back.moment);
    building = time;
    {
        std::lock_guard<std::mutex> l(m);
        job = true;
    }
    wake.notify_all();
}

void FlatDisc::work() {
    for (;;) {
        {
            std::unique_lock<std::mutex> l(m);
            wake.wait(l, [&] { return job || quit; });
            if (quit) return;
            job = false;
        }
        build(back);
        {
            std::lock_guard<std::mutex> l(m);
            done = true;
        }
        wake.notify_all(); // show() can wait for the end
    }
}

void FlatDisc::build(Grid &g) const {
    g.field.build(g.moment, first, metal, size);
    // 0 to 65535 K, 0 to 1, 0 to 8000 km, 0 to 1. See look() in shaders/flat.frag.
    const vec4 scale(1, 65535, 65535 / 8.f, 65535);
    g.matter.resize(g.field.matter.size() * 4);
    uint16_t *to = g.matter.data();
    for (const vec4 &c : g.field.matter)
        for (int i = 0; i < 4; ++i) *to++ = uint16_t(std::clamp(c[i] * scale[i] + .5f, 0.f, 65535.f));

    // The pieces that fly alone. Each one stands for a cloud of stones and drops, thus it becomes some small
    // rocks side by side.
    g.rocks.clear();
    for (int i : g.field.single) {
        const vec3 p = g.moment.place[size_t(i)];
        if (glm::length(p) > 390) continue; // it waits at the border of the numbers, see DiscFrame
        const float T = g.moment.heat[size_t(i)];
        const vec3 colour = metal[size_t(i)] ? vec3(.34f, .32f, .31f) : vec3(.36f, .31f, .26f);
        Rng random{uint64_t(i) * 31 + 7}; // always the same numbers, thus the rocks do not jump
        for (int q = 0; q < 4; ++q) {
            const vec3 to = p + vec3(random.direction()) * float(size * (.2 + .9 * random.uniform()));
            const float radius = float(1000 * size * random.range(.03, .12));
            g.rocks.push_back({vec4(to * 1000.f, radius), vec4(colour, std::min(T, 2000.f)),
                               vec4(float(random.uniform()), .9f, .8f, 0)});
        }
    }
}

void FlatDisc::upload() {
    const DiscField &f = front.field;
    const glm::ivec3 n = f.n, b = f.blocks;
    glTextureSubImage3D(way, 0, 0, 0, 0, n.x, n.y, n.z, GL_RGBA, GL_FLOAT, f.way.data());
    glTextureSubImage3D(matter, 0, 0, 0, 0, n.x, n.y, n.z, GL_RGBA, GL_UNSIGNED_SHORT, front.matter.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1); // the rows of bytes have no gaps
    glTextureSubImage3D(empty, 0, 0, 0, 0, b.x, b.y, b.z, GL_RED, GL_UNSIGNED_BYTE, f.empty.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

double FlatDisc::reach() const {
    const DiscField &field = front.field;
    const vec3 a = glm::abs(field.low), b = glm::abs(field.low + vec3(field.n) * DiscField::kCell);
    return 1000. * glm::length(glm::max(a, b));
}

void FlatDisc::draw(Renderer &r, const Look &l) {
    if (shown < 0) return;
    const DiscMoment &moment = front.moment;
    const DiscField &field = front.field;
    const float R = float(reach()); // km
    // The grid is some hundredths of a second old. A ball that turns would move in small jerks, thus the axes
    // turn a little further. Before the matter is a ball, it has no common turn.
    const float more =
        float(std::clamp(spin * (wanted - shown), -.3, .3)) * glm::smoothstep(1.f, 2.f, float(shown / 3600));
    const float ca = std::cos(more), sa = std::sin(more);
    const mat3 axes = l.axes * mat3(vec3(ca, sa, 0), vec3(-sa, ca, 0), vec3(0, 0, 1));
    s.use();
    s.set("uCentre", l.centre / R); // for planet.vert: the rectangle that covers a ball with the radius R
    s.set("uOuter", 1.f);
    s.set("uUnit", R);
    s.set("uAxes", axes);
    // The camera in the axes of the disc, 1000 km
    s.set("uEye", glm::transpose(axes) * (-l.centre / 1000.f));
    s.set("uSun", glm::transpose(axes) * l.sun);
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
    const GLuint tex[7] = {way,
                           matter,
                           r.textures.get("8k_earth_daymap.jpg"),
                           r.textures.get("h_earth.png"),
                           r.textures.get("8k_earth_clouds.jpg", false),
                           r.textures.get("8k_earth_nightmap.jpg"),
                           empty};
    s.set("uMaps", tex[2] && tex[3] ? 1 : 0);
    glBindTextures(0, 7, tex);
    r.blend(1);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // The pieces that fly alone, see build()
    near = front.rocks;
    // The shader draws each rock at least one pixel large. From far away this is much too large, thus the
    // rocks get weaker there. Otherwise their light would hide the Earth.
    const float seen = std::clamp(1.3e5f / glm::length(l.centre), .03f, 1.f);
    for (Rock &q : near) {
        q.pos = vec4(l.centre + axes * vec3(q.pos), q.pos.w);
        q.more.z *= seen;
    }
    if (!near.empty()) {
        pieces.upload(near.data(), near.size());
        rock.use();
        rock.set("uSunPos", l.sun * 1.5e8f);
        rock.set("uSunColour", l.sunColour);
        rock.set("uBlocks", 0);
        pieces.draw(GL_TRIANGLE_STRIP);
    }
    r.blend(0);
}
} // namespace qc
