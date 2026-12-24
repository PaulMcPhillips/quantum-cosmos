#include "planet.h"
#include "../core/solar.h"
#include <algorithm>

namespace qc {
// The maps are pictures with a different brightness for each body. The columns "albedo" and "mapMean" bring
// them to the real scale. Thus the Moon is dark grey next to the Earth, as in photographs from deep space.
// Albedo: NASA planetary fact sheets. A small relief factor makes the mountains visible from far away.
const SurfaceMap *surfaceMap(const std::string &name) {
    static const SurfaceMap t[] = {
        {"Mercury", "8k_mercury.jpg", "h_mercury.png", .142f, .21f, vec3(1), 2.2f},
        {"Venus", "4k_venus_atmosphere.jpg", "", .689f, .56f, {1, .97f, .92f}, 0},
        {"Earth", "8k_earth_daymap.jpg", "h_earth.png", .306f, .306f, vec3(1), 4},
        {"Moon", "8k_moon.jpg", "h_moon.png", .136f, .19f, vec3(1), 1.7f},
        {"Mars", "8k_mars.jpg", "h_mars.png", .17f, .17f, {.80f, 1.02f, 1.25f}, 2.5f},
        {"Jupiter", "8k_jupiter.jpg", "", .538f, .40f, vec3(1), 0},
        {"Saturn", "8k_saturn.jpg", "", .499f, .48f, vec3(1), 0},
        {"Uranus", "2k_uranus.jpg", "", .488f, .53f, vec3(1), 0},
        {"Neptune", "2k_neptune.jpg", "", .442f, .15f, {.9f, 1, 1}, 0},
        {"Ceres", "4k_ceres_fictional.jpg", "", .09f, .15f, vec3(1), 0},
        {"Pluto", "m_pluto.jpg", "", .52f, .40f, vec3(1), 0},
        {"Io", "m_io.jpg", "", .63f, .45f, vec3(1), 0},
        {"Europa", "m_europa.jpg", "", .67f, .62f, vec3(1), 0},
        {"Ganymede", "m_ganymede.jpg", "", .43f, .30f, vec3(1), 0},
        {"Callisto", "m_callisto.jpg", "", .20f, .10f, vec3(1), 0},
        {"Titan", "m_titan.jpg", "", .22f, .42f, vec3(1), 0},
        {"Mimas", "m_mimas.jpg", "", .96f, .25f, vec3(1), 0},
        {"Enceladus", "m_enceladus.jpg", "", 1.0f, .50f, vec3(1), 0},
        {"Tethys", "m_tethys.jpg", "", 1.0f, .30f, vec3(1), 0},
        {"Dione", "m_dione.jpg", "", .95f, .30f, vec3(1), 0},
        {"Rhea", "m_rhea.jpg", "", .90f, .30f, vec3(1), 0},
        {"Iapetus", "m_iapetus.jpg", "", .35f, .33f, vec3(1), 0},
        {"Ariel", "", "", .53f, .5f, vec3(1), 0},
        {"Umbriel", "", "", .26f, .5f, vec3(1), 0},
        {"Titania", "", "", .35f, .5f, vec3(1), 0},
        {"Oberon", "", "", .31f, .5f, vec3(1), 0},
        {"Miranda", "", "", .32f, .5f, vec3(1), 0},
        {"Triton", "m_triton.jpg", "", .72f, .30f, vec3(1), 0},
        {"Charon", "m_charon.jpg", "", .38f, .25f, vec3(1), 0},
        {"Phobos", "m_phobos.jpg", "", .071f, .15f, vec3(1), 0},
        {"Deimos", "", "", .068f, .5f, vec3(1), 0},
        {"Pallas", "", "", .155f, .5f, vec3(1), 0},
        {"Vesta", "", "", .423f, .5f, vec3(1), 0},
        {"Apophis", "", "", .3f, .5f, vec3(1), 0},
    };
    for (auto &m : t)
        if (name == m.name) return &m;
    return nullptr;
}

void realLook(PlanetLook &p, TextureCache &files, const std::string &name, double radius, bool close,
              bool clouds) {
    const SurfaceMap *m = surfaceMap(name);
    const BodyInfo *b = infoFor(name);
    bool gas = b && b->radius > 20000, earth = name == "Earth";
    p.colour = b ? b->colour : vec3(.5f, .485f, .46f);
    if (m) {
        p.light = m->albedo / m->mapMean;
        p.tint = m->tint;
        p.relief = float(m->relief / (radius * 1000));
        if (close) {
            p.day = files.get(m->day);
            p.heightMap = files.get(m->height);
        }
    }
    if (b) {
        p.airColour = b->airColour;
        p.airHeight = float(b->airHeight / b->radius);
        p.airDensity = float(b->airDensity);
    }
    p.craters = !earth && !gas && name != "Venus" && name != "Titan" && name != "Io" && name != "Europa";
    if (name == "Titan") { // thick orange haze up to 200 km, and a thin blue layer above it
        p.colour = {.62f, .36f, .10f};
        p.haze = .93f;
        p.airColour = {.35f, .45f, 1};
        p.airHeight = 22 / 2574.7f;
        p.airDensity = .3f;
    }
    if (!clouds && (name == "Venus" || name == "Titan")) { // the radar and infrared view
        // The files load in the background. The clouds stay until the map of the ground is ready.
        const GLuint ground = name == "Titan" ? p.day : close ? files.get("8k_venus_surface.jpg") : 0;
        if (ground || !close) p.haze = p.airDensity = 0;
        if (name == "Venus" && ground) {
            p.day = ground;
            p.heightMap = files.get("h_venus.png");
            p.relief = float(3 / (radius * 1000));
            p.light = 1;
        }
    }
    if (earth && close) {
        p.earth = true;
        p.ozone = 1;
        p.night = files.get("8k_earth_nightmap.jpg");
        p.cloudMap = files.get("8k_earth_clouds.jpg", false);
    }
    if (name == "Saturn" && close) {
        p.ringMap = files.get("8k_saturn_ring_alpha.png");
        p.ringIn = float(74500 / radius);
        p.ringOut = float(140220 / radius);
    }
}

// Sends the numbers to the shader and draws one rectangle that covers the planet. The shader calculates the
// exact shape for each pixel.
void PlanetPainter::draw(Renderer &r, const PlanetLook &p) {
    s.use();
    s.set("uCentre", p.centre);
    s.set("uSun", p.sun);
    s.set("uSunAngle", std::max(p.sunAngle, 1e-6f));
    s.set("uRot", p.rot);
    s.set("uFlat", p.flat);
    s.set("uUnit", p.unit);
    s.set("uSeed", p.seed);
    s.set("uShadowCount", p.shadows);
    if (p.shadows) s.set("uShadow", p.shadow, p.shadows);
    s.set("uColour", p.colour);
    s.set("uTint", p.tint);
    s.set("uAirColour", p.airColour);
    s.set("uAirHeight", p.airHeight);
    s.set("uAirDensity", p.airDensity);
    s.set("uOzone", p.ozone);
    s.set("uCloudy", p.clouds);
    s.set("uCloudShift", p.cloudShift);
    s.set("uLight", p.light);
    s.set("uFill", p.fill);
    s.set("uKind", p.kind);
    s.set("uHeat", p.heat);
    s.set("uSunColour", p.sunColour);
    s.set("uWorld", vec3(p.seaLevel, p.iceFrom, p.plants));
    s.set("uScars", p.scars);
    if (p.scars) {
        s.set("uScar", p.scar, p.scars);
        s.set("uScarNow", p.scarNow, p.scars);
    }
    s.set("uHaze", p.haze);
    s.set("uShineDir", p.shineDir);
    s.set("uShine", p.shine);
    s.set("uHasTex", p.day ? 1 : 0);
    s.set("uCraters", int(p.craters));
    s.set("uEarth", int(p.earth && p.night && p.cloudMap));
    s.set("uRelief", p.heightMap ? p.relief : 0.f);
    // Moving plates need the maps of today, because the shader turns these maps with the plates.
    bool moving = p.plates && p.day && p.heightMap;
    s.set("uPlates", moving ? p.plates : 0);
    s.set("uFloor", int(moving && p.seaFloor));
    s.set("uShowPlates", moving ? p.plateColours : 0.f);
    if (moving) {
        s.set("uWarp", p.plateCell);
        s.set("uGeo", p.geo);
        s.set("uIce", p.ice);
        s.set("uBasin", p.basin);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, p.plateTable);
    }
    int dw = 4096, hw = 4096; // the widths of the maps in pixels
    if (p.day) glGetTextureLevelParameteriv(p.day, 0, GL_TEXTURE_WIDTH, &dw);
    if (p.heightMap) glGetTextureLevelParameteriv(p.heightMap, 0, GL_TEXTURE_WIDTH, &hw);
    s.set("uTexSize", vec2(dw, hw));
    bool ring = p.ringMap && p.ringOut > 0;
    s.set("uRing", ring ? vec4(p.ringIn, p.ringOut, 1, 0) : vec4(0));
    float outer = 1.01f; // the rectangle must also cover the air and the rings
    if (p.airDensity > 0) outer = std::max(outer, (1 + p.airHeight * 9) * 1.002f);
    if (ring) outer = std::max(outer, p.ringOut * 1.01f);
    s.set("uOuter", outer);
    const GLuint tex[7] = {
        p.day, p.night, p.cloudMap, p.ringMap, p.heightMap, moving ? p.plateId : 0, moving ? p.plateData : 0};
    glBindTextures(0, 7, tex);
    if (!vao) glCreateVertexArrays(1, &vao);
    r.blend(1);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    r.blend(0);
}
} // namespace qc
