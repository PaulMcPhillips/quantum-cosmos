#include "planet.h"
#include "../physics/solar.h"
#include "../world/space.h"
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
    if (gas) p.kind = 2; // clouds, and no solid ground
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
    // ETOPO1 has its numbers on the corners of the cells and not in the middle of them. The picture thus lies
    // half a cell, 3.7 km, too far to the north and to the east. Reading it half a cell further puts the
    // mountains into place.
    if (earth) p.heightShift = {.5f / 5400, -.5f / 2700};
    if (earth && close) {
        p.earth = true;
        p.ozone = 1;
        p.night = files.get("8k_earth_nightmap.jpg");
        p.cloudMap = files.get("8k_earth_clouds.jpg", false);
        p.glaciers = files.get("data/earth_glaciers.png", false);
        p.bareGround = files.get("data/earth_ground.jpg");
        p.packIce = files.get("data/earth_ice.jpg", false, true);
    }
    if (name == "Saturn" && close) {
        p.ringMap = files.get("8k_saturn_ring_alpha.png");
        p.ringIn = float(74500 / radius);
        p.ringOut = float(140220 / radius);
    }
}

// ---- Worlds without a map

void inventedLook(PlanetLook &p, const WorldData &w) {
    const Layers &mix = w.mix;
    double T = w.temperature, earths = w.mass / k::Mearth;
    auto part = [](double x, double from, double to) { // 0 to 1 between two limits
        return float(std::clamp((x - from) / (to - from), 0., 1.));
    };
    float vary = float(hash64(uint64_t(w.seed * 1000) + 17) % 1000) / 1000; // each planet is different
    p.seed = std::fmod(w.seed, 97.f);
    p.airHeight = .0016f;
    if (mix.gas > .02) { // giant planets

        // Their clouds depend on the temperature (classes of Sudarsky and others, 2000): ammonia, water,
        // no clouds, dark gas with sodium, and drops of rock.
        struct Class {
            double T;
            vec3 colour;
        };

        static const Class gas[] = {
            {0, {.80f, .66f, .50f}},     {150, {.80f, .66f, .50f}},  {210, {.84f, .84f, .83f}},
            {330, {.66f, .74f, .84f}},   {550, {.20f, .33f, .60f}},  {900, {.15f, .16f, .20f}},
            {1300, {.13f, .11f, .105f}}, {1900, {.36f, .28f, .22f}}, {1e9, {.36f, .28f, .22f}}};
        size_t i = 1;
        while (T > gas[i].T) ++i;
        p.colour = glm::mix(gas[i - 1].colour, gas[i].colour, part(T, gas[i - 1].T, gas[i].T));
        if (mix.gas > .5)
            p.colour *= glm::mix(vec3(1), vec3(1.08f, 1.12f, 1.12f), vary * part(T, 230, 150));
        else // ice giants: methane takes the red light away
            p.colour = glm::mix(glm::mix(vec3(.28f, .50f, .80f), vec3(.55f, .76f, .82f), vary), p.colour,
                                part(T, 140, 330));
        p.kind = 2;
        p.airHeight = .0012f;
        p.airDensity = .4f;
        p.light = .85f;
        p.heat = float(std::max(T > 850 ? T : 0., w.heat));
        p.glow = glowOf(p.heat, T);
        return;
    }
    // Does the planet hold its air? The escape speed must be 6 times higher than the speed of nitrogen.
    double molecule = .02985 * std::sqrt(std::max(T, 60.)); // km/s
    bool air = w.escape > 6 * molecule && w.mass > 2e22, wet = mix.water > .0002, ocean = mix.water > .1;
    bool runaway = T > 296; // the seas boil, and the steam makes the planet hotter and hotter
    p.heat = float(std::max(T > 850 ? T * 1.05 : 0., w.heat));
    if (air && wet && p.heat < 600 && (!runaway || ocean)) { // seas, or ice
        p.kind = 1;
        p.airDensity = float(std::clamp(earths, .25, 1.4));
        p.seaLevel = ocean ? .5f : .10f * (vary - .5f) - .14f * part(T, 284, 296);
        // The ice comes down from the poles when the planet is cold. Below 215 K it covers everything.
        p.iceFrom =
            T > 279 ? glm::mix(.93f, 1.4f, part(T, 279, 292)) : glm::mix(-.2f, .93f, part(T, 215, 279));
        p.plants = ocean || w.dark ? 0.f : part(T, 245, 262) * part(T, 296, 288);
        p.clouds = glm::mix(.35f, 1.f, part(T, 215, 250));
        p.ozone = p.plants;
        if (runaway) { // an ocean below thick clouds of steam
            p.haze = .55f + .4f * part(T, 296, 330);
            p.colour = {.82f, .84f, .86f};
        }
        return;
    }
    if (air && runaway && earths > .3 && p.heat < 600) { // as Venus: thick clouds, very hot below
        p.haze = .93f;
        p.colour = glm::mix(vec3(.80f, .70f, .50f), vec3(.78f, .60f, .42f), vary);
        p.airColour = {.55f, .6f, .75f};
        p.airDensity = .9f;
        return;
    }
    // Rock or ice without seas. The iron, the age and the sulphur give different colours.
    static const vec3 rocks[] = {
        {.42f, .385f, .345f}, {.50f, .37f, .27f}, {.33f, .32f, .315f}, {.46f, .42f, .33f}};
    p.colour = rocks[int(vary * 3.999f)];
    p.colour += vec3(.10f, -.02f, -.05f) * float(std::max(0., mix.iron - .35) * 2);
    if (mix.water > .25) p.colour = T < 175 ? vec3(.74f, .77f, .80f) : vec3(.40f, .38f, .36f);
    if (w.mass < 1e19) p.colour *= mix.water > .25 ? .22f : .5f; // comets and asteroids are dark
    p.craters = !air;
    p.airDensity = air ? float(std::clamp(earths * .8, .05, 1.)) : 0.f;
}

void forgedLook(PlanetLook &p, const CustomBody &c, double light) {
    p.flat = c.layers.gas > .5 ? .055f : .003f; // as Jupiter and the Earth
    inventedLook(p, {c.massKg, std::sqrt(2 * k::G * c.massKg / (c.radiusKm * 1000)) / 1000, c.layers,
                     groundTemperature(light), 0, seedOf(c.name)});
}

double groundTemperature(double light) { return 278.6 * std::pow(light, .25); }

// The camera adapts to the daylight. A gas giant near its star gets so much light that you cannot see its
// glow on the day side, although it is hot. The law of Planck gives the glow in red light (0.6 micrometres).
float glowOf(double heat, double ground) {
    if (heat < 600) return 0;
    auto planck = [](double T) { return 1 / (std::exp(23980 / T) - 1); };
    // The daylight at the Earth is 2.16e-5 of the brightness of the surface of the Sun: (radius /
    // distance)^2.
    double daylight = 2.16e-5 * std::pow(std::max(ground, 50.) / 278.6, 4) * planck(5772),
           x = std::clamp((heat - 900) / 1300, 0., 1.);
    // The camera has a limit for very bright planets. The second part is not physics: it makes the night side
    // a little visible.
    return float(std::min(planck(heat) / daylight, 3.) + .04 * x * x * (3 - 2 * x));
}

float seedOf(const std::string &name) { return float(hash64(std::hash<std::string>{}(name)) % 97); }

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
    s.set("uGlow", p.glow);
    s.set("uShineDir", p.shineDir);
    s.set("uShine", p.shine);
    s.set("uHasTex", p.day ? 1 : 0);
    s.set("uCraters", int(p.craters));
    s.set("uEarth", int(p.earth && p.night && p.cloudMap));
    s.set("uRelief", p.heightMap ? p.relief : 0.f);
    s.set("uHeightShift", p.heightShift);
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
    // The cloud of the weather model. Kind 2 is a planet with bands: there the model gives only the
    // difference to the mean of each circle of latitude, and the shader reads it in another way.
    const bool sim = p.cloudSim && p.cloudMix > 0;
    s.set("uSim", sim ? (p.simBands ? 2 : 1) : 0);
    s.set("uSimMix", p.cloudMix);
    s.set("uStorms", sim ? p.cyclones : 0);
    if (sim) {
        s.set("uSimTime", p.cloudTime);
        s.set("uPerMetre", p.cloudPerMetre);
        s.set("uInkMaps", p.inkMaps);
        if (p.inkMaps) {
            s.set("uInkFrom", p.inkFrom);
            s.set("uInkTime", p.inkTime);
            s.set("uInkMap", p.inkMap, p.inkMaps);
        }
        s.set("uWork", p.cloudWork);
        if (p.cyclones) {
            s.set("uStorm", p.cyclone, p.cyclones);
            s.set("uStormNow", p.cycloneNow, p.cyclones);
            s.set("uStormWay", p.cycloneWay, p.cyclones);
            s.set("uShieldOut", p.shieldOut);
        }
    }
    // The snow needs the maps of the Earth. While they load, or when the plates move, it is off.
    const bool snow = p.season && p.snowMaps() && (!moving || (p.plates == 3 && !p.seaFloor));
    s.set("uSeason", snow ? vec3(p.seasonPart, p.seasonMix, p.seasonFirst) : vec3(0));
    s.set("uSeasonAges", p.seasonAges);
    const GLuint tex[16] = {p.day,
                            p.night,
                            p.cloudMap,
                            p.ringMap,
                            p.heightMap,
                            moving ? p.plateId : 0,
                            moving ? p.plateData : 0,
                            p.cloudSim,
                            p.cloudWind,
                            p.cloudShapes,
                            p.cloudInk,
                            snow ? p.season : 0,
                            snow ? p.glaciers : 0,
                            snow ? p.bareGround : 0,
                            snow ? p.packIce : 0,
                            snow ? p.seasonTables : 0};
    glBindTextures(0, 16, tex);
    if (!vao) glCreateVertexArrays(1, &vao);
    r.blend(1);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    r.blend(0);
}
} // namespace qc
