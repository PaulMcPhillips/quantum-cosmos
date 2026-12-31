// Draws one planet or moon as an exact ellipsoid with relief, atmosphere, clouds, night lights and rings.
// All lengths are in units of the equatorial radius. Full sunlight on a white surface gives the value 1.
#include "common.glsl"
in vec3 vP;
layout(location = 0) out vec4 o;
uniform vec3 uCentre, uSun, uColour, uAirColour, uTint;
uniform mat3 uRot;
uniform float uFlat, uSunAngle, uAirHeight, uAirDensity, uOzone, uUnit, uSeed, uLight, uFill, uCloudShift,
    uKind, uHeat, uGlow, uRelief, uCloudy, uHaze;
uniform vec2 uTexSize;            // width of the colour map and of the height map in pixels
uniform vec3 uShineDir, uShine;   // light that a near planet reflects to this moon
uniform int uHasTex, uEarth, uCraters, uShadowCount;
uniform vec4 uShadow[6];
uniform vec3 uSunColour;            // colour of the light. 1, 1, 1 = our Sun
uniform vec3 uWorld;                // only planets with seas and without a map: sea level, sine of the latitude
                                    // where the ice starts, plants on land (1 = as on the Earth)
uniform vec4 uScar[6], uScarNow[6]; // impacts: direction and size | temperature in K, strength
uniform int uScars;
uniform vec4 uRing; // inner radius, outer radius, on
layout(binding = 0) uniform sampler2D uDay;
layout(binding = 1) uniform sampler2D uNight;
layout(binding = 2) uniform sampler2D uClouds;
layout(binding = 3) uniform sampler2D uRingTex;
layout(binding = 4) uniform sampler2D uHeight;
// The weather (see engine/render/weathermap.h). uSim: 0 = off, 1 = the model makes the cloud of this planet,
// 2 = a planet with bands, where the model adds only the vortices. The model gives a new picture about once
// in each second. The shader always holds two of them, the one before this moment and the one after it.
layout(binding = 7) uniform sampler2DArray uSky;   // low cloud, ice cloud, how broken it is, thunder
layout(binding = 8) uniform sampler2DArray uWinds; // low wind to the east and north, high wind to the east and north
layout(binding = 9) uniform sampler3D uGrain;      // noise for the small shapes: round heaps, soft veils
uniform int uSim;
uniform int uWork;        // 0 = least work, 1 = relief and shadow of the small shapes, 2 = smaller shapes too
uniform float uSimMix;    // 0 = only the cloud map of the body, 1 = only the model
uniform float uPerMetre;  // radians of arc for each metre along the ground, = 1 / radius
uniform vec4 uSimTime;    // place between the pictures (0 to 1), s since the first, s until the second, first layer
uniform vec4 uFlow;       // the two times of the small shapes in s, weight of the first, blocks of noise per radius
uniform vec2 uFlowShift;  // the place in the noise from which each of the two readings starts
uniform vec4 uStorm[6], uStormNow[6]; // hurricanes: direction, radius | strength, turn in 1/s, twist, radius of the eye
uniform int uStorms;

// ---- Moving plates. Two cube maps hold the crust of one moment in geological time.
layout(binding = 5) uniform usamplerCube uPlateId;  // number of the crust piece
layout(binding = 6) uniform samplerCube uPlateData; // change of the height (m), height (m), age (Ma), volcanoes
layout(std430, binding = 3) readonly buffer Turns { vec4 uTurn[]; }; // for each number: back, drift, colour
uniform int uPlates;       // 0 = off, 1 = published past, 2 = force model, 3 = the plates of today do not move
uniform float uWarp;       // size of one map cell in radians. It makes the borders irregular
uniform vec4 uGeo;         // sea level (m), height of young mountains, plants on land, use of the colours of today
uniform vec3 uIce;         // sine of the latitude at which the ice starts (north, south), 1 = old ice is gone
uniform float uShowPlates; // 1 = each plate has its own colour
uniform float uBasin;      // depth in m of a basin in the centre of North America, 105 to 68 million years ago
uniform int uFloor;        // 1 = no water: show the sea floor with the colour of its age
vec4 gBack = vec4(0, 0, 0, 1), gDrift = vec4(0, 0, 0, 1); // rotations of the plate at this pixel
vec3 gPlate = vec3(1), gRough = vec3(0); // colour of the plate, small movement of its border
bool gFresh = false;                     // crust that did not exist at the start
bool gFill = false;                      // land that is stretched below the sea today
float ridged(vec3 p, int n);             // mountains, see below

// Distances along a ray to the entry and the exit of a sphere. x > y means "no hit".
vec2 hit(vec3 ro, vec3 rd, float r) {
    float b = dot(ro, rd);
    vec3 q = ro - rd * b;
    float h = r * r - dot(q, q);
    if (h < 0.) return vec2(1e9, -1e9);
    h = sqrt(h);
    return vec2(-b - h, -b + h);
}

vec2 uvOf(vec3 p) { return vec2(atan(p.y, p.x) / (2. * PI) + .5, .5 - asin(clamp(p.z, -1., 1.)) / PI); }

// ---- Map access. The size of one screen pixel on the map is known exactly from the geometry. The GPU then
// averages the correct long, thin area ("anisotropic filter"). Thus the edge of the planet stays sharp.
vec2 gAcross, gAlong;

vec2 mapStep(vec3 p, vec3 d) { // movement on the map for a small movement d on the sphere
    float c = max(1. - p.z * p.z, 1e-6);
    return vec2((p.x * d.y - p.y * d.x) / (2. * PI * c), -d.z / (PI * sqrt(c)));
}

vec4 look(sampler2D t, vec2 uv) { return textureGrad(t, uv, gAcross, gAlong); }

// ---- Cloud ---------------------------------------------------------------------------------------
//
// The weather model says how much cloud stands over each place (engine/physics/atmosphere.h). One pixel of
// its picture is 80 km wide on the Earth. This part does three things with it: it joins the pixels with a
// smooth curve, it adds the shapes that are smaller than a pixel, and it turns the cloud into light.

// The largest optical depth in the picture. A byte holds the square root of the depth over this number. The
// same number is in weather.h (Weather::kDepthMax); change the two together.
const float kDepthMax = 256.;

// How much of the light a cloud sends back.
//
// A drop of water does not swallow visible light, it only turns it round. What the cloud does not send back,
// it lets through. For that case the two-stream solution of the transfer equation is
//     albedo = (1 - g) tau / ((1 - g) tau + 2 mu)
// where g says how strongly one drop throws light forward and mu is the cosine of the angle of the Sun.
//
// The measurement: Cahalan and others (1994) report marine stratocumulus of optical depth 15 that sends back
// 0.69 of the light, with the Sun 60 degrees from overhead. Here g = .85 and mu = .5, thus (1 - g) tau = 2.25
// and the formula gives 2.25 / 3.25 = 0.69.
//
// The curve climbs slowly. With the Sun overhead, depth 2 sends back an eighth of the light and is only haze,
// and depth 15 sends back a half. Only a storm goes past 100 and is white. With the Sun 60 degrees from
// overhead the same depths send back a quarter and two thirds. This is why most of the sky looks clear.
float albedoOf(float tau, float g, float mu) {
    float x = (1. - g) * tau;
    return x / (x + 2. * max(mu, .04));
}

// How much light one drop throws at this angle, over the mean (Henyey and Greenstein, 1941). Drops
// throw most of it forward, thus a cloud with the Sun behind it has a bright edge: the silver lining.
float forward(float c, float g) {
    float d = max(1. + g * g - 2. * g * c, 1e-4);
    return (1. - g * g) / (d * sqrt(d));
}

// Reads a map with a smooth curve through its pixels, the cubic B-spline. The filter of the graphics card
// joins the pixels with straight lines. When one pixel of the map covers many pixels of the screen, the eye
// sees the kinks between these lines, and the cloud looks as if it was made of squares. The curve has no
// kinks. It needs only four readings, because each reading already joins two times two pixels (Sigg and
// Hadwiger, 2005).
vec4 smoothMap(sampler2DArray t, vec2 uv, float layer) {
    vec2 size = vec2(textureSize(t, 0).xy), x = uv * size - .5, f = fract(x), c = x - f + .5, g = 1. - f;
    vec2 w0 = g * g * g / 6., w1 = 2. / 3. - f * f * (2. - f) * .5, w3 = f * f * f / 6., s = w0 + w1;
    vec2 a = (c - 1. + w1 / s) / size, b = (c + 1. + w3 / (1. - s)) / size;
    return mix(mix(textureLod(t, vec3(b, layer), 0.), textureLod(t, vec3(a.x, b.y, layer), 0.), s.x),
               mix(textureLod(t, vec3(b.x, a.y, layer), 0.), textureLod(t, vec3(a, layer), 0.), s.x), s.y);
}

// The picture of the weather at this moment. `way` is the movement on the map in one second of wind. The
// cloud of the first picture has moved on since then, and the cloud of the second one is not here yet, thus
// both are read at the place where this air was, or will be. Without this, a fast cloud would fade out at
// one place and in at the next one.
vec4 skyAt(vec2 uv, vec2 way) {
    return mix(smoothMap(uSky, uv - way * uSimTime.y, uSimTime.w),
               smoothMap(uSky, uv + way * uSimTime.z, 1. - uSimTime.w), uSimTime.x);
}

// Turns a point back round the eye of a hurricane that is near. The small shapes that were round then lie
// along the arms of the storm: an arm winds inward by the same angle everywhere (a logarithmic spiral), and
// the whole storm turns, against the clock in the north and with it in the south.
vec3 unwind(vec3 p, float t) {
    for (int i = 0; i < uStorms; ++i) {
        vec3 c = uStorm[i].xyz;
        float r = length(p - c) / uStorm[i].w; // 1 = the edge of its shield of cloud
        if (r > 1.6) continue;
        vec4 now = uStormNow[i];
        float a = -(now.z * log(1.6 / max(r, .06)) + now.y * t) * now.x * smoothstep(1.6, .7, r);
        p = p * cos(a) + cross(c, p) * sin(a) + c * dot(c, p) * (1. - cos(a));
    }
    return p;
}

// The shapes that are smaller than a pixel of the model. Two numbers with the mean 0 and the width 1: heaps
// for the low cloud and veils for the ice. `low` and `high` are the winds in radians for each second. The
// noise is read two times and the readings fade into each other, see WeatherMaps::send.
//
// The wind high up pulls the ice into long streaks. A mean of some readings along the wind does the same with
// the noise: what lies along the wind stays, what lies across it is averaged away. `pull` says how strong
// this is, 0 = round shapes. The distance between the readings is smaller than the shapes of the smaller copy
// of the noise (lod 1), or the eye would see the single readings as the teeth of a comb.
float streaks(vec3 b, vec3 along, float pull, float lod) {
    float sum = textureLod(uGrain, b, lod).g - .5;
    if (pull <= 0.) return sum;
    int n = uWork > 0 ? 3 : 1;
    float all = 1.;
    for (int i = 1; i <= n; ++i) {
        float w = 1. - float(i) / float(n + 1);
        sum += w * (textureLod(uGrain, b + along * float(i), lod).g + textureLod(uGrain, b - along * float(i), lod).g - 1.);
        all += 2. * w;
    }
    return sum / all * (1. + .8 * pull); // the mean is flatter than one reading
}

vec2 grain(vec3 p, vec3 low, vec3 high, float pull, float lod) {
    vec2 sum = vec2(0);
    vec3 along = normalize(high + 1e-12) * .062 * pull;
    for (int k = 0; k < 2; ++k) {
        float t = uFlow[k];
        vec3 q = unwind(p, t), start = uFlowShift[k] * vec3(7.3, 3.1, 5.7), a = (q - low * t) * uFlow.w + start;
        float heap = textureLod(uGrain, a, lod).r - .5;
        // Shapes that are seven times smaller. They appear when the camera is near.
        if (uWork > 1 && lod < 1.) heap = (heap + .55 * (textureLod(uGrain, a * 7.1, lod + 2.83).r - .5)) / 1.14;
        float veil = streaks((q - high * t) * uFlow.w + start.zxy, along, pull, max(lod, pull));
        sum += (k == 0 ? uFlow.z : 1. - uFlow.z) * vec2(heap, veil);
    }
    // The mean of two patterns is flatter than one of them. This root gives the full width back. The noise
    // itself is .18 wide (kCloudNoiseWidth in physics/cloudnoise.h).
    return sum / (.18 * sqrt(uFlow.z * uFlow.z + (1. - uFlow.z) * (1. - uFlow.z)));
}

// Optical depth of the low cloud and of the ice. `s` is the picture of the model and `n` the small shapes.
//
// The water inside a field of cloud follows a curve of Gauss in its logarithm (Cahalan and others, 1994),
// thus the shapes go in as e to the power of the noise. Half of the square of the width goes out again: the
// mean depth stays the one of the model. A narrow curve gives the smooth sheet of a front, and a wide one
// gives single heaps with clear air between them. Cloud that is thinner than kThin evaporates. The function
// Atmosphere::shown() in physics/atmosphere.h holds the same numbers; change the two together.
const float kThin = .3;

vec2 depths(vec4 s, vec2 n) {
    vec2 wide = mix(vec2(.6, .75), vec2(1.3, .95), s.z);
    return max(s.xy * s.xy * kDepthMax * exp(wide * n - .5 * wide * wide) - kThin, 0.);
}

vec3 turn(vec4 q, vec3 v) { return v + 2. * cross(q.xyz, cross(q.xyz, v) + q.w * v); } // rotation

// Direction in the cube maps. The cells of the force model have equal angles, thus they need a correction.
vec3 mapDir(vec3 p) {
    if (uPlates != 2) return p;
    vec3 a = abs(p);
    return atan(p / max(a.x, max(a.y, a.z))) * (4. / PI);
}

// Height of the crust of today that belongs to a place in the past.
float oldHeight(uint id, vec3 p) {
    return textureLod(uHeight, uvOf(normalize(turn(uTurn[id * 3u], p))), 2.).r * 65535. - 32768.;
}

// Before a continent breaks, its crust is stretched. Today the stretched parts are below the sea at both new
// coasts. Thus the coasts of today do not touch each other in Pangaea. This function finds such a seam: in
// two opposite directions there is dry land of two different plates, and between them there is no sea floor.
// The result is the number of the nearest plate.
uint seam(vec3 p, vec3 e1, vec3 e2, uint id) {
    vec4 here = textureLod(uPlateData, p, 0.);
    // Heights in this map: 0 = continent, negative = sea floor. The age -1 means "no crust of today".
    bool none = id == 65535u, land = here.y > -1.;
    if (!none && (!land || oldHeight(id, p) > 0.)) return id;
    const float steps[6] = float[6](3., 8., 15., 24., 35., 47.); // distances in map cells
    float widest = 62. + 40. * (noise(p * 30.) - .5), best = 1e9;
    uint result = id;
    for (int i = 0; i < 4; ++i) {
        float a = float(i) * PI * .25, far[2] = float[2](1e9, 1e9);
        uint who[2] = uint[2](65535u, 65535u);
        vec3 d = (e1 * cos(a) + e2 * sin(a)) * uWarp / 1.6;
        for (int s = 0; s < 2; ++s)
            for (int k = 0; k < 6; ++k) {
                vec3 q = normalize(p + d * steps[k] * float(s * 2 - 1));
                vec4 c = textureLod(uPlateData, q, 0.);
                if (c.z < -.5) continue;     // no crust: walk on
                if (c.y < -1.) break;        // sea floor: this is a real ocean
                uint n = texture(uPlateId, q).r;
                if (n == 65535u || oldHeight(n, q) < 0.) continue;
                far[s] = steps[k];
                who[s] = n;
                break;
            }
        if (who[0] == who[1] || far[0] + far[1] > min(best, widest)) continue;
        best = far[0] + far[1];
        result = far[0] < far[1] ? who[0] : who[1];
        gFill = true;
    }
    return result;
}

// Finds the plate at a place. The map of the force model shows a moment that is up to 2 million years
// earlier. "Drift" moves the point back to this moment. Then the crust at this place is known exactly.
void findPlate(vec3 p) {
    uint id = texture(uPlateId, mapDir(p)).r;
    if (uPlates != 2) {
        vec3 e1 = normalize(cross(p, abs(p.z) < .9 ? vec3(0, 0, 1) : vec3(1, 0, 0))), e2 = cross(p, e1);
        for (int i = 0; i < 4 && id == 65535u; ++i) { // very thin gaps between two shapes: use the neighbour
            float a = float(i) * PI * .5 + .7;
            id = texture(uPlateId, normalize(p + (e1 * cos(a) + e2 * sin(a)) * uWarp)).r;
        }
        if (uPlates == 1) id = seam(p, e1, e2, id);
        if (id == 65535u) { // sea floor that no longer exists today
            gFresh = true;
            gPlate = vec3(.35, .4, .5);
            return;
        }
    } else
        for (int i = 0; i < 2; ++i) {
            // Without the noise, the borders would look like stairs. The noise moves with the plate.
            vec3 m = turn(uTurn[id * 3u], p) / (uWarp * 6.);
            gRough = (vec3(fbm(m, 5), fbm(m + 17., 5), fbm(m + 41., 5)) - .47) * uWarp * 6.;
            id = texture(uPlateId, mapDir(normalize(turn(uTurn[id * 3u + 1u], p) + gRough))).r;
        }
    gBack = uTurn[id * 3u];
    gDrift = uTurn[id * 3u + 1u];
    gPlate = uTurn[id * 3u + 2u].rgb;
    gFresh = uTurn[id * 3u + 2u].a > .5;
}

// Data of the crust: change of the height, height, age of the sea floor, volcanoes. Nobody knows the age of
// sea floor that is gone today, thus it gets the age -1.
vec4 crustAt(vec3 p) {
    if (uPlates == 1 && gFresh) return vec4(0, -4600, -1, 0);
    return texture(uPlateData, mapDir(turn(gDrift, p) + gRough));
}

// Height of the ground in metres. With moving plates, the relief of today moves together with its plate.
float metres(vec3 p) {
    if (uPlates == 0 || uPlates == 3) return look(uHeight, uvOf(p)).r * 65535. - 32768.;
    vec4 d = crustAt(p);
    vec3 q = turn(gBack, p);
    float m;
    if (gFill) return 90. + (fbm(q * 30., 4) - .4) * 500. - uGeo.x;
    if (gFresh) { // new crust: height from the model, and small hills parallel to the ridge
        m = d.y + (fbm(q * 45., 5) - .47) * mix(700., 2600., smoothstep(0., 2500., d.y));
        if (uEarth == 0) m += 4200.; // a dry planet: use the old surface as the zero level
    } else {
        m = look(uHeight, uvOf(q)).r * 65535. - 32768.;
        if (uPlates == 1 && m > 1200.) m = 1200. + (m - 1200.) * uGeo.y; // the high mountains of today are young
        if (uBasin > 0.) { // distance to the line from the Gulf of Mexico to the Arctic Ocean
            const vec3 A = vec3(-.1066, -.8681, .4848), B = vec3(-.1682, -.3164, .9336);
            vec3 ab = B - A, x = q - A;
            float l = length(x - ab * clamp(dot(x, ab) / dot(ab, ab), -.1, 1.1)) / .085;
            m -= uBasin * exp(-l * l);
        }
        float first = d.y - d.x; // mean height at the start
        if (uPlates == 2 && d.x < 0. && first > 0. && m > 0.) m = d.y > 0. ? m * d.y / first : m + d.x; // erosion
        else m += d.x > 200. ? d.x * (.55 + ridged(q * 28., 5) * 1.3) : d.x; // new mountains
    }
    return m - (uEarth == 1 ? uGeo.x : 0.);
}

float heightAt(vec3 p) { // height in planet radii
    float m = metres(p);
    return (uEarth == 1 && uFloor == 0 ? max(m, 0.) : m) * uRelief;
}

// Part of the Sun disc that other bodies do not cover (eclipses).
float sunVisible(vec3 p, vec3 sun) {
    float v = 1.;
    for (int i = 0; i < uShadowCount; ++i) {
        vec3 d = uShadow[i].xyz - p;
        float l = length(d), c = dot(d / l, sun);
        if (c <= 0.) continue;
        float a = acos(clamp(c, -1., 1.)), s = uShadow[i].w / l, u = uSunAngle;
        v *= 1. - min(1., s * s / (u * u)) * smoothstep(s + u, abs(s - u), a);
    }
    return v;
}

// ---- Rings
float ringAlpha(float r) {
    if (uRing.z < .5 || r < uRing.x || r > uRing.y) return 0.;
    return texture(uRingTex, vec2((r - uRing.x) / (uRing.y - uRing.x), .5)).a;
}

// Light that a slanted ray loses in the ring: the path through the ring is longer (Beer-Lambert law).
float ringBlock(float r, float slope) {
    float a = min(ringAlpha(r), .985);
    return 1. - pow(1. - a, min(.45 / max(abs(slope), .02), 12.));
}

// ---- Procedural surfaces, for bodies without a map
float craters(vec3 p, float first, int octaves) {
    float h = 0.;
    for (int k = 0; k < octaves; ++k) {
        float s = first * pow(2.3, float(k));
        vec3 q = p * s + uSeed * 3.1, c = floor(q);
        for (int i = 0; i < 27; ++i) {
            vec3 g = c + vec3(i % 3 - 1, i / 3 % 3 - 1, i / 9 - 1), r = hash3(g + float(k) * 7.);
            if (r.x < .55) continue;
            float d = length(q - g - r) / (.18 + .3 * r.y); // 1 = the rim of the crater
            if (d < 1.6)
                h += (d < 1. ? (d * d - 1.) * .5 + .1 : .1 * smoothstep(1.6, 1., d)) / (1. + float(k));
        }
    }
    return h;
}

float ridged(vec3 p, int n) { // noise with sharp ridges: mountain chains
    float a = .5, s = 0., w = 1.;
    for (int i = 0; i < n; ++i) {
        float r = 1. - abs(noise(p) * 2. - 1.);
        r *= r * w;
        w = clamp(r * 1.6, 0., 1.);
        s += r * a;
        p = p * 2.07 + 11.3;
        a *= .5;
    }
    return s;
}

float worldHeight(vec3 p) { // a planet with seas: 0 = sea level, 1 = about 8 km
    vec3 q = p * 1.35 + uSeed * 1.7;
    q += (vec3(fbm(q * 1.7 + 3., 3), fbm(q * 1.7 + 19., 3), fbm(q * 1.7 + 41., 3)) - .44) * .9;
    float c = fbm(q, 7) - .47;
    return c * 1.6 + smoothstep(-.02, .12, c) * ridged(p * 4.3 + uSeed, 6) * .42 - uWorld.x;
}

float height(vec3 p) { // rock without water
    float h = fbm(p * 3. + uSeed, 6) * .9;
    return uCraters == 1 ? h + craters(p, 3., 4) : h + ridged(p * 3.1 + uSeed, 5) * .4;
}

// Colours of dry land. Climate: rain forest at the equator, deserts near 25 degrees, forest, tundra and ice.
// y = sine of the latitude, q = place on the plate, h = height (1 = about 8 km), plants: 0 = only bare rock.
vec3 landColour(float y, vec3 q, float h, float plants) {
    float lat = abs(y) + (fbm(q * 5. + uSeed, 4) - .47) * .22, dry = fbm(q * 3.1 + uSeed * 3., 5);
    vec3 land = mix(vec3(.045, .075, .02), vec3(.36, .25, .13), smoothstep(.40, .56, dry + .2 * exp(-pow((lat - .42) * 7., 2.))));
    land = mix(land, vec3(.07, .085, .035), smoothstep(.5, .66, lat));
    if (plants < 1.) land = mix(mix(vec3(.30, .19, .12), vec3(.19, .15, .125), smoothstep(.35, .6, dry)), land, plants);
    land = mix(land, vec3(.24, .2, .17), smoothstep(.12, .4, h));
    return mix(land, vec3(.78, .82, .86), smoothstep(.86, .94, lat * step(.5, plants) + max(h, 0.) * .85));
}

// Colour of the sea floor for its age: red = new, blue = 180 million years, grey = unknown. Geologists use
// such maps.
vec3 ageColour(float t) {
    if (t < 0.) return vec3(.10, .105, .12);
    if (t > 250.) return vec3(.20, .27, .30); // the edge of a continent below the sea
    float x = clamp(t / 180., 0., 1.);
    vec3 c = mix(vec3(.75, .04, .02), vec3(.95, .42, .03), smoothstep(0., .14, x));
    c = mix(c, vec3(.9, .82, .12), smoothstep(.14, .30, x));
    c = mix(c, vec3(.15, .62, .16), smoothstep(.30, .50, x));
    c = mix(c, vec3(.05, .45, .72), smoothstep(.50, .74, x));
    return mix(c, vec3(.10, .08, .50), smoothstep(.74, 1., x)) * .5;
}

vec3 gasBands(vec3 p) {
    float y = p.z, t = fbm(vec3(p.xy * 3., y * 14.) + uSeed, 5) * .25;
    float w = fbm(vec3(p.xy * 7., y * 34.) + uSeed * 2., 5) - .5;
    float b = noise(vec3(uSeed, 0., (y + t * .22 + w * .012) * 13.)), f = noise(vec3(uSeed, 5., (y + w * .03) * 47.));
    vec3 c = mix(uColour * vec3(.5, .46, .42), uColour * 1.3, clamp(b * .8 + f * .3, 0., 1.));
    float d = length(vec2((p.y - .5) * 1.4, (y + .35) * 2.6));
    return mix(c, uColour * vec3(1.25, .55, .36), smoothstep(.26, .1, d) * step(0., p.x) * .8);
}

// Places where something hit the planet: a crater with a bright rim and rays of thrown rock. Fresh ones glow.
void scars(vec3 p, bool gas, inout vec3 base, inout vec3 bump, inout float sea, inout vec3 glow) {
    for (int i = 0; i < uScars; ++i) {
        vec3 c = uScar[i].xyz, q = p / uScar[i].w, side = p - c;
        float T = uScarNow[i].x, fade = uScarNow[i].y, d = length(side) / uScar[i].w; // d = 1 is the rim
        if (d > 4.) continue;
        float w = fbm(q * 2.2 + float(i) * 7., 5) - .47, a = d + w * .35;
        if (gas) { // brown dust from the impact, high above the clouds, as on Jupiter in July 1994
            base = mix(base, base * vec3(.16, .11, .08), smoothstep(1.6, .5, a) * fade);
            if (T > 600.) glow += blackbody(T) * pow(T / 1700., 4.) * smoothstep(.9, .2, a);
            continue;
        }
        vec3 way = normalize(side - c * dot(side, c) + 1e-6);
        float in_ = smoothstep(1.03, .87, a), rim = exp(-pow((d + w * .14 - 1.02) / .13, 2.));
        float ray = pow(noise(way * 7. + float(i) * 3.), 2.5), blanket = smoothstep(3.6, 1., d) * (1. - in_) * (.25 + 1.5 * ray);
        base = mix(base, vec3(.15, .128, .112) * (.65 + .7 * noise(q * 9.)), in_ * fade * .92);
        base = mix(base, vec3(.31, .285, .255), clamp(rim * .6 + blanket * .55, 0., 1.) * fade * .85);
        sea *= 1. - in_ * fade;
        bump = normalize(bump + way * (smoothstep(.72, 1., d) - 2. * smoothstep(1., 1.3, d)) * smoothstep(1.7, 1.2, d) * .42 * fade);
        if (T > 600.) {
            float crack = pow(ridged(q * 3. + float(i), 5), 2.), t = T * mix(.68, 1.08, crack);
            float drops = step(.70, noise(q * 13.)) * blanket;
            glow += blackbody(t) * pow(t / 1700., 4.) * (in_ * (.3 + crack * 2.) + rim * .3 + drops) * fade;
        }
    }
}

// ---- Atmosphere
// Length of the path of the sunlight to a point in the air, in units of the vertical column ("Chapman
// function", approximation of Schueler 2012). X = planet radius / scale height, h = height / scale height,
// c = cosine of the angle between the vertical and the Sun. Behind the horizon the value becomes very large.
float sunPath(float X, float h, float c) {
    float q = sqrt((X + h) * 1.5708); // sqrt(pi / 2 * x): the value for a Sun on the horizon
    if (c >= 0.) return q / ((q - 1.) * c + 1.) * exp(-h);
    float x0 = sqrt(max(1. - c * c, 0.)) * (X + h), q0 = sqrt(x0 * 1.5708);
    return 2. * q0 * exp(min(X - x0, 30.)) - q / ((q - 1.) * -c + 1.) * exp(-h);
}

// The ozone layer is about 25 km high. It takes green and orange light away, thus the twilight is blue.
vec3 ozone(float c) {
    float s = 1. - c * c, k = 1. / sqrt(max(1. - s * .9922, .004));
    return vec3(.0098, .0282, .0013) * uOzone * k * (c < 0. ? 1.7 : 1.);
}

// Collects the sunlight that the air scatters into the view ray between s0 and s1 (Rayleigh and Mie).
void air(vec3 ro, vec3 rd, float s0, float s1, bool ground, vec3 sun, out vec3 light, out vec3 pass) {
    const int N = 14;
    float H = uAirHeight, X = 1. / H, Hm = H * .16, mu = dot(rd, sun), od = 0., om = 0.;
    vec3 beta = uAirColour * .28 * uAirDensity, R = vec3(0), M = vec3(0); // vertical optical depth
    float bm = .016 * uAirDensity, a = s0;
    for (int i = 1; i <= N; ++i) {
        // The steps are short where the air is dense: at the ground, or in the middle of a ray past the edge.
        float u = min(float(i) / float(N), 1.), x = u * 2. - 1.; // without min(), pow() can fail
        u = ground ? 1. - pow(max(1. - u, 0.), 1.9) : .5 + .5 * sign(x) * pow(abs(x), 1.7);
        float b = mix(s0, s1, u), ds = b - a;
        vec3 p = ro + rd * (a + b) * .5;
        a = b;
        float r = length(p), h = max(r - 1., 0.), c = dot(p, sun) / r;
        float dr = exp(-h / H) * ds / H, dm = exp(-h / Hm) * ds / Hm;
        float pr = sunPath(X, h / H, c), pm = sunPath(1. / Hm, h / Hm, c);
        vec3 T = exp(-beta * (od + dr * .5 + pr) - bm * 1.1 * (om + dm * .5 + pm) - ozone(c));
        if (uShadowCount > 0) T *= sunVisible(p, sun);
        od += dr;
        om += dm;
        R += T * dr;
        M += T * dm;
    }
    // Phase functions: Rayleigh scatters evenly, dust and drops (Mie) scatter forward. The factor 1.18 is
    // for light that the air scatters more than one time.
    light = PI * (R * beta * .0597 * (1. + mu * mu) * 1.18 +
                  M * bm * .1194 * .4224 * (1. + mu * mu) / (pow(1.5776 - 1.52 * mu, 1.5) * 2.5776));
    pass = exp(-beta * od - bm * 1.1 * om);
}

// Shadow of mountains and crater walls: walk from the ground to the Sun and look for higher ground.
float reliefShadow(vec3 p, float h, vec3 sun, float nl, float first) {
    if (uRelief <= 0. || nl > .5) return 1.;
    float v = 1., s = first;
    for (int i = 0; i < 14; ++i) {
        vec3 q = p * (1. + h) + sun * s;
        float r = length(q);
        v = min(v, .5 + (r - 1. - heightAt(q / r)) / (s * uSunAngle * 6. + 1e-7));
        if (v <= 0.) return 0.;
        s *= 1.42;
    }
    return clamp(v, 0., 1.);
}

void main() {
    vec3 dir = normalize(vP);
    mat3 inv = transpose(uRot);
    vec3 sq = vec3(1, 1, 1. / (1. - uFlat)); // stretch the space so that the ellipsoid becomes a sphere
    vec3 ro = inv * -uCentre * sq, rs = inv * dir * sq;
    float k = length(rs);
    vec3 rd = rs / k, sun = normalize(inv * uSun * sq);
    float pix = uRes.z * 2. / uRes.y; // angle of one screen pixel
    vec2 g = hit(ro, rd, 1.);
    bool solid = g.x < 1e8 && g.y > 0.;
    float t = max(g.x, 0.), alpha = 0., tEnd = 1e9, edge = 1.;
    vec3 col = vec3(0);
    if (solid) {
        vec3 p = ro + rd * t, n = normalize(p);
        float nv = max(dot(n, -rd), 0.), nl = dot(n, sun);
        // The edge pixels are partly covered by the planet. This gives a smooth edge.
        float side = length(ro - rd * dot(ro, rd));
        edge = clamp((1. - side) / max(t * pix, 1e-7) + .5, 0., 1.);
        vec3 ea = normalize(vec3(-p.y, p.x, 1e-5)), no = cross(p, ea); // east and north
        vec3 across = normalize(cross(p, rd) + 1e-6), along = cross(across, p);
        float foot = t * pix, slant = foot / max(nv, .04);
        // Moving plates: q is the place of this crust today. The maps of today are read there.
        bool moved = uPlates == 1 || uPlates == 2;
        vec3 q0 = p;
        if (uPlates > 0) findPlate(p);
        if (moved) q0 = normalize(turn(gBack, p));
        gAcross = mapStep(q0, moved ? turn(gBack, across * foot) : across * foot);
        gAlong = mapStep(q0, moved ? turn(gBack, along * slant) : along * slant);
        vec2 uv = uvOf(q0);
        // `shadow` is the shade of other bodies and of the rings, and it falls on everything. `hills` is the
        // shade that a mountain throws on the ground beside it. The clouds stand above it.
        float shadow = sunVisible(p, sun), hills = 1., e = max(foot, 1.2 * PI / uTexSize.y);
        vec3 base, bump = n, glow = vec3(0);
        float sea = 0., cloud = 0., cloudShade = 1., cloudLight = 0., h = 0., dust = 1.;

        // 1. The surface: colour, relief, water
        if (uRelief > 0.) {
            h = heightAt(p);
            float hx = heightAt(normalize(p + ea * e)) - heightAt(normalize(p - ea * e)),
                  hy = heightAt(normalize(p + no * e)) - heightAt(normalize(p - no * e));
            bump = normalize(n - (ea * hx + no * hy) / (2. * e));
            hills = reliefShadow(p, h, sun, nl, e * 1.3);
        }
        if (uHasTex == 1) {
            base = look(uDay, uv).rgb * uTint;
            if (uRelief <= 0. && uCraters == 1) { // no height map: bright areas are assumed to be higher
                float d = max(foot, 2. * PI / uTexSize.x);
                vec2 a = mapStep(p, ea * d), b = mapStep(p, no * d);
                const vec3 w = vec3(.3333);
                float hx = dot(look(uDay, uv + a).rgb - look(uDay, uv - a).rgb, w),
                      hy = dot(look(uDay, uv + b).rgb - look(uDay, uv - b).rgb, w);
                bump = normalize(n - (ea * hx + no * hy) * .8 * smoothstep(.02, .002, foot));
            }
            // The map has no details below its pixel size. Add small noise when the camera is near.
            float zoomed = smoothstep(4., .7, foot * uTexSize.x / (2. * PI));
            if (zoomed > 0. && uKind < 1.5) {
                float s = uTexSize.x * .22;
                float d = fbm(q0 * s, 4) - .47;
                base *= 1. + d * zoomed * .55;
                bump = normalize(bump + (vec3(noise(q0 * s * 2.), noise(q0 * s * 2. + 31.), noise(q0 * s * 2. + 67.)) - .5) *
                                            .22 * zoomed);
            }
            if (uEarth == 1) {
                sea = smoothstep(.0, .035, base.b - base.r * 1.08) * smoothstep(.22, .1, base.r);
                // The map includes the blue light of the air. The shader adds this light itself, thus remove it.
                base = max(base - vec3(.002, .005, .012), 0.);
                base = mix(base * vec3(1.06, 1., .86), base * vec3(.42, .5, .5), sea);
                if (!moved) glow = pow(look(uNight, uv).rgb, vec3(1.35)) * vec3(1., .74, .42) * 1.5;
            }
            if (moved || uFloor == 1) {
                vec4 d = crustAt(p);
                float m = metres(p), blur = max(slant * 6.371e6 * .02, 25.); // width of the coast line in m
                if (uEarth == 1) {
                    // Land keeps the colours of today when it stays at the same latitude. Other land gets the
                    // colours of the climate at its new latitude.
                    float below = 1. - smoothstep(-blur, blur, m), far = abs(abs(p.z) - abs(q0.z));
                    float ice = smoothstep(-.015, .015, abs(p.z) - (p.z > 0. ? uIce.x : uIce.y) +
                                                            (fbm(p * 7., 4) - .47) * .14 + clamp(m, 0., 5000.) * 1.6e-5);
                    float keep = gFresh || gFill ? 0. : (1. - sea) * uGeo.w * (1. - smoothstep(.10, .34, far));
                    keep *= 1. - smoothstep(.25, .45, base.b) * (1. - ice) * uIce.z; // the ice sheets of today
                    base = mix(landColour(p.z, q0, m / 8000., uGeo.z), base, keep);
                    if (uFloor == 1) {
                        base = mix(base, ageColour(d.z), below);
                        ice = 0.;
                        sea = 0.;
                    } else {
                        vec3 water = mix(vec3(.010, .042, .055), vec3(.0042, .0115, .0245), smoothstep(-20., -1500., m));
                        base = mix(base, water, below);
                        sea = below * (1. - ice);
                    }
                    base = mix(base, vec3(.70, .76, .82), ice);
                } else if (gFresh) { // a dry planet: dark lava rock. New rock at a ridge still glows
                    float crack = pow(ridged(q0 * 60., 5), 2.), hot = exp(-max(d.z, 0.) / 1.2);
                    base = vec3(.075, .068, .064) * (.6 + .8 * fbm(q0 * 24., 5));
                    base = mix(uColour * .32, base, .35 + .65 * exp(-max(d.z, 0.) / 50.)); // dust covers old rock
                    glow += blackbody(1450.) * crack * hot * 1.6;
                }
                // Volcanoes behind a trench
                glow += vec3(1., .30, .06) * smoothstep(.70, .82, noise(q0 * 190.)) * d.w * step(0., m) * 1.6;
            }
            if (uShowPlates > 0.) base = mix(base, gPlate * (.16 + 1.1 * dot(base, vec3(.33))), uShowPlates * .62);
        } else if (uKind > 1.5 && uKind < 2.5)
            base = gasBands(p);
        else if (uKind > .9) { // a planet with seas
            h = worldHeight(p);
            float d = max(slant, .0015);
            sea = smoothstep(.004, -.004, h);
            vec3 q = n - (ea * (worldHeight(normalize(p + ea * d)) - h) + no * (worldHeight(normalize(p + no * d)) - h)) /
                             d * .045;
            bump = sea > .5 ? n : normalize(q);
            float lat = abs(p.z) + (fbm(p * 5. + uSeed, 4) - .47) * .22;
            // The climate belts move with the ice: a cold planet has tundra at the equator.
            vec3 land = landColour(sign(p.z) * max(abs(p.z) + .93 - uWorld.y, 0.), p, h, uWorld.z);
            base = mix(land, mix(vec3(.004, .014, .034), vec3(.012, .06, .075), smoothstep(-.09, 0., h)), sea);
            float ice = smoothstep(uWorld.y, uWorld.y + .025, lat);
            base = mix(base, vec3(.72, .78, .84), ice);
            sea *= 1. - ice;
        } else {
            float d = max(slant * 1.5, .002);
            h = height(p);
            bump = normalize(n - (ea * (height(normalize(p + ea * d)) - h) + no * (height(normalize(p + no * d)) - h)) /
                                     d * .05);
            base = uColour * (.55 + .8 * fbm(p * 5. + uSeed * 2., 5)) * (.8 + .4 * h);
        }
        base = mix(base, uColour, uHaze); // thick haze hides the ground (Titan)
        if (uScars > 0) scars(p, uKind > 1.5, base, bump, sea, glow);
        if (uHeat > 600. && uKind > 1.5) {
            // A hot giant planet: the light comes from deep below the clouds. Bright clouds hide it, as in the
            // infrared pictures of Jupiter. At the edge you see only the higher and colder gas (limb darkening).
            float deep = 1.35 - 1.4 * min(dot(base, vec3(.3333)), .8), centre = max(nv, 0.);
            glow += blackbody(uHeat * mix(.42, 1., centre * min(deep + .25, 1.))) * uGlow * deep * (.2 + .8 * centre);
        } else if (uHeat > 600.) { // molten rock: a dark crust with glowing cracks. Hot bodies glow everywhere.
            float crack = pow(ridged(p * 5. + uSeed + uRes.w * .004, 6), 2.), hot = smoothstep(900., 1900., uHeat);
            float T = mix(uHeat * .62, uHeat * 1.08, clamp(crack * 1.5 + hot * .55, 0., 1.));
            glow += blackbody(T) * pow(T / 1700., 4.) * (.35 + crack * 2.);
            base = mix(base, vec3(.03, .026, .024), smoothstep(600., 1000., uHeat));
            sea = 0.;
        }

        // A planet with bands keeps the bands of its map, and the weather model adds what moves: the
        // vortices and the swirls that the jets pull apart. The model sends the difference to the mean
        // of the circle of latitude, thus it cannot make the bands themselves brighter or darker.
        if (uSim == 2) {
            vec2 at = uvOf((ro + rd * max(hit(ro, rd, 1.0016).x, 0.)) / 1.0016);
            float e = (skyAt(at, vec2(0)).r - .5) * 2. * uSimMix;
            base *= 1. + .4 * e;
            base = mix(base, vec3(dot(base, vec3(.3333))) * 1.35, max(e, 0.) * .3); // fresh cloud is white
        }

        // 2. Cloud. It floats 5 km above the ground, thus the view ray meets it at a different place.
        gAcross = mapStep(p, across * foot); // the clouds do not move with the plates
        gAlong = mapStep(p, along * slant);
        float flash = 0.;
        if ((uEarth == 1 || uSim == 1) && uCloudy > 0.) {
            vec3 c = normalize(ro + rd * max(hit(ro, rd, 1.0008).x, 0.));
            float mu = max(nl, 0.);
            // The place of the cloud that stands between this place and the Sun. The lower the Sun, the
            // farther away it is. It gives two things: its shadow on the ground here, and the relief, because
            // a heap with a thicker heap on its sunny side lies in the shade.
            vec3 sunward = normalize(sun - c * dot(sun, c) + 1e-6) *
                           clamp(.0008 * sqrt(1. - mu * mu) / max(mu, .1), 1.4 * foot, .008);
            vec2 here = vec2(0), there = vec2(0), at = uvOf(c);
            if (uSimMix < 1. && uEarth == 1) {
                // Far away: the satellite map. Its grey says how thick the cloud is: solid white is a deep
                // cloud that hides the ground, thin grey is a veil that does not.
                float m = look(uClouds, at + vec2(uCloudShift, 0)).r;
                float n = look(uClouds, at + mapStep(c, sunward) + vec2(uCloudShift, 0)).r;
                here.x = 80. * m * m * m;
                there.x = 80. * n * n * n;
            }
            if (uSim == 1) {
                // The winds. A byte of 128 is still air, and one step is .75 m/s (Weather::kWindUnit).
                vec4 w = (mix(textureLod(uWinds, vec3(at, uSimTime.w), 0.),
                              textureLod(uWinds, vec3(at, 1. - uSimTime.w), 0.), uSimTime.x) * 255. - 128.) * .75;
                vec3 low = (ea * w.x + no * w.y) * uPerMetre, high = (ea * w.z + no * w.w) * uPerMetre;
                vec4 s = skyAt(at, mapStep(c, .5 * (low + high)));
                // How many cells of the noise fall into one pixel of the screen
                float lod = log2(max(sqrt(foot * slant) * uFlow.w * 64., 1e-3)) - .5;
                // The streaks need a fast wind.
                float pull = clamp(length(w.zw) / 30. - .15, 0., 1.);
                // A hurricane has a shield of dense cloud with a few broad arms, thus the small shapes go. In
                // its eye the air sinks, and the sky is clear.
                for (int i = 0; i < uStorms; ++i) {
                    float r = length(c - uStorm[i].xyz), in_ = smoothstep(1.5, .5, r / uStorm[i].w) * uStormNow[i].x;
                    pull *= 1. - in_;
                    lod = mix(lod, max(lod, 2.), in_);
                    s.z *= 1. - .8 * in_;
                    if (uStormNow[i].w > 0.) s.xy *= smoothstep(.7, 1.3, r / uStormNow[i].w);
                }
                vec2 a = depths(s, grain(c, low, high, pull, lod));
                vec2 b = uWork > 0 ? depths(s, grain(c + sunward, low, high, pull, lod)) : a;
                // On the Earth the map of the satellites changes into the cloud of the model. The other worlds
                // have no such map; their change comes below.
                float part = uEarth == 1 ? uSimMix : 1.;
                here = mix(here, a, part);
                there = mix(there, b, part);
                // Lightning. A flash lights one tower from inside, thus it shows on the night side. The number
                // of flashes follows the thunder of the model.
                if (uWork > 0 && s.w > .02 && nl < .04) {
                    vec3 cell = floor(c * 70.);
                    float tick = mod(floor(uRes.w * 9.), 997.);
                    vec3 r = hash3(cell + tick * vec3(1.31, 2.17, .73)), d = c * 70. - cell - .25 - .5 * r.zxy;
                    flash = step(1. - .05 * s.w * uSimMix, r.x) * exp(-dot(d, d) * 14.) * smoothstep(.04, -.04, nl);
                }
            }
            // From depth to light. The ice comes first, because the Sun meets it first: what it lets through
            // and the water sends back must come up through it again.
            float aIce = albedoOf(here.y, .78, mu); // crystals throw forward less than drops do
            float aLow = albedoOf(here.x, .85, mu), down = 1. - aIce;
            cloud = (aIce + down * aLow * down) * uCloudy;
            // A cloud throws a little more light forward than back. The curve above is for a single drop.
            // Inside a cloud the light turns many times and its sharp peak is gone, thus a much weaker g and
            // a limit stand here.
            float glint = min(forward(dot(sun, -rd), .45), 2.5);
            float relief = .2 * clamp(log2((here.x + here.y + .7) / (there.x + there.y + .7)), -1.2, 1.);
            cloudLight = mu * (1. + .14 * (glint - 1.)) * (1. + relief);
            cloudShade = 1. - albedoOf(there.x + there.y, .84, mu) * uCloudy;
        }
        // A world without a map, for example one that the player made. From far away it has drawn clouds that
        // stand still. When the camera comes near, the clouds of the model take their place step by step.
        float model = uSim == 1 ? uSimMix : 0.;
        if (uEarth == 0 && model < 1.) {
            vec3 drawn = vec3(0., cloudLight, 1.); // a rock without water has no drawn clouds
            if (uKind > .9 && uKind < 1.5) {
                vec3 q = p * vec3(2.6, 2.6, 5.) + uSeed * 5.;
                q += (vec3(fbm(q * 1.3, 4), fbm(q * 1.3 + 9., 4), 0.) - .45) * 1.7;
                float c = fbm(q, 7);
                drawn = vec3(smoothstep(.47, .72, c) * uCloudy, max(nl, 0.) * mix(.75, 1., smoothstep(.5, .7, c)),
                             1. - .6 * uCloudy * smoothstep(.47, .72, fbm(q + sun * .02, 6)));
            }
            cloud = mix(drawn.x, cloud, model);
            cloudLight = mix(drawn.y, cloudLight, model);
            cloudShade = mix(drawn.z, cloudShade, model);
        }

        // 3. Sunlight at the ground, after its way through the air
        if (uRing.z > .5 && sun.z * p.z < 0.) {
            float a = -p.z / sun.z;
            shadow *= 1. - .93 * ringBlock(length(p.xy + sun.xy * a), sun.z);
        }
        vec3 pass = vec3(1), sky = vec3(0);
        if (uAirDensity > 0.) {
            vec3 od = uAirColour * .28 * uAirDensity;
            float path = sunPath(1. / uAirHeight, 0., nl);
            pass = exp(-od * path * .8 - .018 * uAirDensity * min(path, 40.) - ozone(nl));
            // Light of the blue sky: at noon a small part, after sunset the only light.
            sky = (1. - exp(-od * 1.6)) * exp(-od * .35 * path) * smoothstep(-.12, .35, nl) * .55;
        }
        // The Sun is a disc and not a point, thus the light does not stop suddenly at the terminator.
        // A mountain top sees the Sun a short time longer than the ground (term with h).
        float soft = uSunAngle * 1.3, up = uRelief > 0. ? sqrt(max(2. * h, 0.)) : 0.,
              mu0 = max(dot(bump, sun), 0.) * smoothstep(-soft, soft, nl + up) * shadow * hills;
        vec3 lit;
        if ((uKind > 1.5 && uKind < 2.5) || uHaze > .5) {
            // Gas giants: the light goes into the cloud layers and comes back mostly upwards (Minnaert law).
            float m0 = max(nl * .985 + .015, 0.);
            lit = base * pow(m0, 1.05) * pow(max(nv, .02), .12) * shadow;
            lit *= mix(vec3(1), vec3(1.03, .97, .88), pow(1. - nv, 3.)); // haze at the edge
        } else if (uAirDensity <= .5 && uKind < .9) {
            // Dusty bodies without much air: Lommel-Seeliger law mixed with Lambert's law (McEwen 1991).
            // The full disc looks flat, and the contrast grows toward the terminator.
            float phase = acos(clamp(dot(sun, -rd), -1., 1.)), L = clamp(1. - phase * .62, 0., 1.),
                  mv = max(dot(bump, -rd), .03);
            lit = base * mu0 * mix(1., 2. / (mu0 + mv + .02) * .5, L) * (1. + .35 * exp(-phase * 7.)) * pass;
        } else
            lit = base * (mu0 * pass * cloudShade + sky * shadow * hills * mix(1., cloudShade, .4));

        // 4. Water: the waves are many small mirrors. Their slopes give the size of the bright Sun spot
        // (measured by Cox and Munk, 1954, here for a wind of 6 m/s).
        if (sea > 0. && nl > -.05) {
            vec3 hv = normalize(sun - rd);
            float ch = max(dot(n, hv), .01), slope2 = (1. - ch * ch) / (ch * ch), mss = .034;
            float wind = .55 + .9 * fbm(p * 22., 3); // smooth and rough areas
            float f = .02 + .98 * pow(1. - max(dot(hv, -rd), 0.), 5.);
            float glint = f * exp(-slope2 / mss) / (4. * mss * ch * ch * ch * ch * max(nv, .06)) * wind * .75;
            lit += sea * glint * pass * shadow * hills * cloudShade * smoothstep(-.02, .06, nl);
            lit += sea * (.02 + .98 * pow(1. - nv, 5.)) * sky * .5; // mirror image of the sky
        }
        // Cloud is barely blue: it turns a little more of the short light than the long. It also
        // stands above most of the air, thus the reddening of a low Sun reaches it weakened.
        vec3 cloudCol = vec3(.93, .945, .97) *
                        (cloudLight * mix(vec3(1), pass, .65) * smoothstep(-soft, soft + .01, nl) +
                         sky * .55) * shadow;
        // The plain order: what the cloud sends back, over what comes up past it. The ground has
        // already lost the light the cloud kept, in cloudShade, so nothing is counted twice.
        lit = mix(lit, cloudCol, cloud);
        if (uEarth == 1) glow *= smoothstep(.02, -.14, nl) * cloudShade;
        glow += vec3(.62, .74, 1.) * flash * (.2 + cloud);

        // 5. Weak light on the night side: from a near planet, from the bright ring, or fill light of the menu
        lit += base * uShine * max(dot(bump, inv * uShineDir), 0.);
        if (uRing.z > .5) lit += base * .045 * smoothstep(0., .5, p.z * sign(sun.z)) * abs(sun.z) * 2.;
        lit += base * uFill;
        col = lit * uLight * uSunColour + glow;
        alpha = edge;
        tEnd = t;
    }

    // The thin layer of air, before the planet and around its edge
    vec4 beside = vec4(0); // light and opacity of the air beside the ground, for the pixels on the edge
    if (uAirDensity > 0.) {
        vec2 a = hit(ro, rd, 1. + uAirHeight * 9.);
        if (a.x < 1e8 && a.y > 0.) {
            float s0 = max(a.x, 0.), s1 = solid ? min(a.y, t) : a.y;
            if (s1 > s0) {
                vec3 light, pass;
                air(ro, rd, s0, s1, solid, sun, light, pass);
                col = col * pass + light * uLight * uSunColour;
                if (!solid) alpha = 1. - dot(pass, vec3(.3333));
            }
            if (solid && edge < 1.) {
                // The ground covers only a part of this pixel. A second ray goes through the middle of the other
                // part and meets only air. Without it, a thin dark line runs around the planet.
                vec3 away = ro - rd * dot(ro, rd);
                float side = length(away);
                vec3 from = ro + away / side * (.5 * (1. + .5 * t * pix - side));
                a = hit(from, rd, 1. + uAirHeight * 9.);
                if (a.x < 1e8 && a.y > 0.) {
                    vec3 light, pass;
                    air(from, rd, max(a.x, 0.), a.y, false, sun, light, pass);
                    beside = vec4(light * uLight * uSunColour, 1. - dot(pass, vec3(.3333)));
                }
            }
        }
    }
    if (solid) { // colours are multiplied by their opacity ("premultiplied alpha")
        col = mix(beside.rgb, col, edge);
        alpha = mix(beside.a, 1., edge);
    }

    if (uRing.z > .5 && abs(rd.z) > 1e-5) {
        float tr = -ro.z / rd.z;
        vec3 p = ro + rd * tr;
        float r = length(p.xy), a = tr > 0. && tr < tEnd ? ringBlock(r, rd.z) : 0.;
        if (a > 0.) {
            vec3 tint = texture(uRingTex, vec2((r - uRing.x) / (uRing.y - uRing.x), .5)).rgb;
            // Shadow of the planet on the ring, with a soft edge
            float along = dot(p, sun), miss = length(p - sun * along),
                  sh = along < 0. ? smoothstep(-.004, .004, miss - 1. + .0008 * along) : 1.;
            // The lit face reflects. The other face shows only the light that comes through thin parts.
            bool same = rd.z * sun.z < 0.;
            float thin = ringAlpha(r), cosPh = dot(rd, sun);
            float face = same ? .62 + .3 * pow(max(-cosPh, 0.), 12.) : .30 * thin * (1. - thin * .85) * 2.2;
            vec3 rc = tint * 1.9 * face * sh * (1. + 1.6 * pow(max(cosPh, 0.), 10.) * (1. - thin));
            rc += tint * .012 * smoothstep(-.3, 1., dot(normalize(p), sun)) * (1.25 / r); // light from the planet
            rc = rc * uLight * uSunColour + tint * uFill;
            col = rc * a + col * (1. - a);
            alpha = a + alpha * (1. - a);
            if (a > .4 && !solid) tEnd = tr;
        }
    }
    if (alpha <= .001 && dot(col, col) < 1e-9) discard;
    o = vec4(col, alpha);
    gl_FragDepth = tEnd < 1e8 ? uExtra.x / max(dot(dir * (tEnd / k) * uUnit, uFwd.xyz), uExtra.x)
                              : uExtra.x / max(length(uCentre) * uUnit, uExtra.x);
}
