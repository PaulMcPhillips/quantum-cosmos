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
uniform vec2 uHeightShift; // the height map of the Earth lies half a pixel beside the right place
// The weather (see engine/render/weathermap.h). uSim: 0 = off, 1 = the model makes the cloud of this planet,
// 2 = a planet with bands, where the model adds only the vortices. At the normal speed, the model gives a new picture
// about once in two seconds. The shader always holds two of them, the one before this moment and the one after it.
layout(binding = 7) uniform sampler2DArray uSky;   // low cloud, ice cloud, how broken it is, thunder
layout(binding = 8) uniform sampler2DArray uWinds; // low wind to the east and north, high wind to the east and north
layout(binding = 9) uniform sampler2D uShapes;     // how the water is shared out inside a field of cloud, see shareAt()
layout(binding = 10) uniform sampler2DArray uInk;  // the maps that say where the air stood before, see inkAt()
uniform int uSim;
uniform int uWork;        // 0 = least work, 1 = relief, shadow and lightning, 2 = the smallest heaps too
uniform float uSimMix;    // 0 = only the cloud map of the body, 1 = only the model
uniform float uPerMetre;  // radians of arc for each metre along the ground, = 1 / radius
uniform vec4 uSimTime;    // place between the pictures (0 to 1), s since the first, s until the second, first layer
uniform int uInkMaps;     // the number of maps of the ink, 0 to 2
uniform float uInkFrom;   // layer of the newest map in the first picture, -1 = it did not exist yet
uniform vec3 uInkTime;    // s since the first picture (or since the newest map started), s until the second, place
uniform vec4 uInkMap[2];  // age in hours | where it reads the photo: movement along the equator, upside down | layer
// Hurricanes: direction, radius | strength, turn of the shield (1/s), r0 of the shield, radius of the eye
uniform vec4 uStorm[10], uStormNow[10], uStormWay[10];
uniform int uStorms;
uniform float uShieldOut; // the wind out of a hurricane over the wind round it, Atmosphere::kShieldOut
// Snow and ice (see engine/render/seasonmap.h). Two pictures of the year, the one before this date and the one after it.
// seasonAt() explains the four numbers in them. The third layer never changes: height of
// the hills in km, temperature of the warmest month in degrees C, and how brown the plants become (SnowYear::places).
layout(binding = 11) uniform sampler2DArray uSeasons;
layout(binding = 12) uniform sampler2D uGlaciers; // red: 1 = ice lies on this land all year. Alpha: 1 = the water is a lake
layout(binding = 13) uniform sampler2D uGround;   // the ground below the painted snow of the colour map
layout(binding = 14) uniform sampler2D uPack;     // pack ice: the order in which it opens, and its brightness
layout(binding = 15) uniform sampler2DArray uTables; // random numbers and eddies, see snowTables() in seasonmap.cpp
uniform vec3 uSeason;    // how much of the snow shows (0 = off), place between the two pictures, layer of the first one
uniform vec3 uSeasonAges; // the number of the storms, how far the next ones have come, and the age of the ice edge in months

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

// The same curve from 16 single readings with exact weights. The filter of the graphics card knows only 256 steps
// between two pixels. On the ink maps one step is 300 m wide. When the camera is near, a pixel of the screen is not much
// larger, and these steps would give smooth cloud a grain like sand.
vec4 exactMap(sampler2DArray t, vec2 uv, float layer) {
    ivec2 size = textureSize(t, 0).xy;
    vec2 x = uv * vec2(size) - .5, f = fract(x), g = 1. - f;
    ivec2 first = ivec2(floor(x)) - 1;
    vec2 w0 = g * g * g / 6., w1 = 2. / 3. - f * f * (2. - f) * .5, w2 = 2. / 3. - g * g * (2. - g) * .5, w3 = f * f * f / 6.;
    vec4 wx = vec4(w0.x, w1.x, w2.x, w3.x), wy = vec4(w0.y, w1.y, w2.y, w3.y), sum = vec4(0);
    for (int j = 0; j < 4; ++j) {
        int row = clamp(first.y + j, 0, size.y - 1);
        for (int i = 0; i < 4; ++i) // the width is a power of two, thus & goes round the planet
            sum += wx[i] * wy[j] * texelFetch(t, ivec3((first.x + i) & (size.x - 1), row, int(layer + .5)), 0);
    }
    return sum;
}

// The picture of the weather at this moment. `way` is the movement on the map in one second of wind. The
// cloud of the first picture has moved on since then, and the cloud of the second one is not here yet, thus
// both are read at the place where this air was, or will be. Without this, a fast cloud would fade out at
// one place and in at the next one.
vec4 skyAt(vec2 uv, vec2 way) {
    return mix(smoothMap(uSky, uv - way * uSimTime.y, uSimTime.w),
               smoothMap(uSky, uv + way * uSimTime.z, 1. - uSimTime.w), uSimTime.x);
}

vec3 turn(vec4 q, vec3 v) { return v + 2. * cross(q.xyz, cross(q.xyz, v) + q.w * v); } // rotation

// ---- The ink. Read engine/physics/ink.h first: it explains the idea.
//
// The model gives two maps. Each one says where the air of a place stood when that map started. The shader follows
// them back, from the newest map to the older one. At the old place it reads the small shapes of the clouds from a table
// that comes from a photo of the real Earth (engine/physics/cloudshapes.h). Two pixels that are neighbours now can have
// old places far from each other, and this is what pulls the shapes into threads and folds.

const float kShareMost = 64.;         // the largest share in the table, the same as in engine/physics/cloudshapes.h
const float kInkEach = 10.;           // hours from one map to the next one, InkMaps::kEach
const vec2 kTakeOver = vec2(2.5, 7.5); // a new map takes over at this age in hours, at each place at another time ...
const float kTakeTime = 1.5;          // ... and the change needs two times this long
const vec2 kPull = vec2(3., 14.);     // how far the wind must pull a shape until it begins to fade, and until it is gone
const float kSharpen = .7;            // reads the photo a little sharper than the graphics card would do it
// A hurricane: streaks in its shield that are narrower than this many radii (25 km) are blurred, and the relief of
// the shield is this many times stronger.
const float kStormBlur = .004, kStormRidge = 3.;

// Where the air of the place p stood when the map in this layer started. The map holds the way to there. It has two
// more rows behind each pole, thus the smooth curve can read over the pole. `exact` chooses exactMap().
vec3 oldPlace(vec3 p, float layer, bool exact) {
    vec2 uv = uvOf(p);
    float rows = float(textureSize(uInk, 0).y);
    uv.y = (uv.y * (rows - 4.) + 2.) / rows;
    vec4 way = uWork == 0 ? textureLod(uInk, vec3(uv, layer), 0.)
               : exact    ? exactMap(uInk, uv, layer)
                          : smoothMap(uInk, uv, layer);
    return normalize(p + 2. * way.xyz);
}

// The share of the water at the old place y: 1 = the mean of the neighbourhood, 0 = a gap. Each map reads the photo at
// another longitude (place.x), and each second one reads it upside down (place.y). ex and ey are the steps from this
// pixel to the next ones, seen at the old place.
float shareAt(vec3 y, vec2 place, vec3 ex, vec3 ey) {
    vec2 uv = uvOf(y), dx = mapStep(y, ex) * kSharpen, dy = mapStep(y, ey) * kSharpen;
    uv.x += place.x;
    if (place.y > .5) { // upside down: the steps to the neighbours turn over too
        uv.y = 1. - uv.y;
        dx.y = -dx.y;
        dy.y = -dy.y;
    }
    float r = textureGrad(uShapes, uv, dx, dy).r; // the cube root of the share
    return kShareMost * r * r * r;
}

// Single heaps and gaps: about 10, 5, 2 and 1 km wide on the Earth. The photo (5 km for each pixel) cannot show them
// well. Only a near camera can see them. `most` is the size of a screen pixel at the old place, in radii. A size of
// noise that is smaller than three pixels is left out.
float heapsAt(vec3 y, float most) {
    float sum = 0., var = 0., f = 800., part = 3.;
    for (int o = 0; o < 4; ++o) {
        float w = part * (1. - smoothstep(.15, .4, f * most));
        if (w <= 0.) break;
        sum += w * (noise(y * f + float(o) * 19.7) - .5);
        var += w * w * .034; // the variance of noise()
        f *= 2.13;
        part *= .8;
    }
    return exp(sum - .5 * var); // its mean is 1, thus it adds no water
}

// A young hurricane is not a closed shield. It is a group of thunderstorms that stand apart, and they grow together when
// the storm becomes stronger. `young` = 1 for such a group and 0 for a closed shield. The result is how the water is
// shared out in it: heaps of 280 to 30 km, with the mean 1. y is the old place, thus the wind pulls the heaps too.
float groupAt(vec3 y, float young) {
    float sum = 0., f = 45., part = 4.5 * young;
    for (int o = 0; o < 4; ++o) {
        sum += part * (noise(y * f + float(o) * 7.3) - .5) - .5 * part * part * .034; // .034 = the variance of noise()
        f *= 2.13;
        part *= .85;
    }
    return exp(sum);
}

// The way back through one map. Map 0 is the newest one, and it still changes: the air of the place y stood at
// y - wind * uInkTime.x when the first picture was made, and it will stand at y + wind * uInkTime.y in the second one.
vec3 wayBack(vec3 y, int m, vec3 wind, bool exact) {
    float layer = uInkMap[m].w;
    if (m > 0) return oldPlace(y, layer, exact);
    vec3 was = normalize(y - wind * uInkTime.x), will = normalize(y + wind * uInkTime.y);
    if (uInkFrom >= 0.) was = oldPlace(was, uInkFrom, exact);
    return normalize(mix(was, oldPlace(will, layer, exact), uInkTime.z));
}

// The share of the water at the place c now. `lit` gets the same for a place that lies a small step nearer to the Sun.
//   wind     moves the ink, in radians for each second
//   ex, ey   the steps from this pixel to its neighbours along the ground
//   soft     shapes that are smaller than this are blurred, in radii
//   young    above 0 inside a young hurricane, see groupAt()
//   rim      the pixel beside this one can lie in the sky
//   sheet    how the water is shared out in the shield of a hurricane, at c and at the sunny side of it
float inkAt(vec3 c, vec3 wind, vec3 ex, vec3 ey, vec3 sunward, float soft, float young, bool rim, out float lit,
            out vec2 sheet) {
    // How the maps stretch the space decides which copy of the photo is right. The graphics card knows how each number
    // changes from one pixel to the next one (dFdx, dFdy). A step on the ground is a sum of these two pixel steps, and
    // its parts come from two equations. The same parts then give the step at the old place.
    vec3 px = dFdx(c), py = dFdy(c);
    float xx = dot(px, px), xy = dot(px, py), yy = dot(py, py), per = 1. / max(xx * yy - xy * xy, 1e-30);
    vec2 a = vec2(dot(ex, px) * yy - dot(ex, py) * xy, dot(ex, py) * xx - dot(ex, px) * xy) * per,
         b = vec2(dot(ey, px) * yy - dot(ey, py) * xy, dot(ey, py) * xx - dot(ey, px) * xy) * per;
    // y and z follow the way back, from this place and from the sunny side of it. The ridges of a smooth shield are
    // broad, thus the step to the Sun is longer there. Only y needs the exact way, because dFdx() reads its small steps.
    vec3 y = c, z = normalize(c + sunward * max(1., .3 * soft / max(length(sunward), 1e-9)));
    float sum = 0., sumLit = 0., all = 0.;
    vec2 group = vec2(0);
    // Without this, all clouds of the planet would change at the same moment.
    float when = mix(kTakeOver.x, kTakeOver.y, smoothstep(.25, .75, noise(c * 6.)));
    for (int m = 0; m < uInkMaps; ++m) {
        vec4 map = uInkMap[m];
        float w = smoothstep(when - kTakeTime, when + kTakeTime, map.x) *
                  (1. - smoothstep(when + kInkEach - kTakeTime, when + kInkEach + kTakeTime, map.x));
        // Where the newer map has taken over completely, the last map adds nothing. This is the case for 4 of 10 pixels.
        if (w <= 0. && m + 1 == uInkMaps) break;
        y = wayBack(y, m, wind, true);
        if (uWork > 0) z = wayBack(z, m, wind, false);
        vec3 qx = dFdx(y), qy = dFdy(y), ja = qx * a.x + qy * a.y, jb = qx * b.x + qy * b.y;
        if (rim) { // here dFdx has no meaning
            ja = ex;
            jb = ey;
        }
        if (w > 0.) {
            // How far the wind has pulled this air, 1 = not at all. Threads that are too thin mix with the air beside
            // them, and only their mean stays.
            float pulled = sqrt(.5 * (dot(ja, ja) / dot(ex, ex) + dot(jb, jb) / dot(ey, ey))),
                  mixed = smoothstep(kPull.x, kPull.y, pulled);
            ja *= max(1., soft / max(length(ja), 1e-9));
            jb *= max(1., soft / max(length(jb), 1e-9));
            float here = shareAt(y, map.yz, ja, jb), there = uWork > 0 ? shareAt(z, map.yz, ja, jb) : here;
            if (uWork > 1) {
                float most = sqrt(max(dot(ja, ja), dot(jb, jb)));
                here *= heapsAt(y, most);
                there *= heapsAt(z, most);
            }
            sum += w * mix(here, 1., mixed);
            sumLit += w * mix(there, 1., mixed);
            if (young > 0.) group += w * vec2(groupAt(y, young), uWork > 0 ? groupAt(z, young) : 1.);
            all += w;
        }
    }
    sheet = vec2(1);
    if (all < 1e-4) { // there are no maps: the water is spread evenly
        lit = 1.;
        return 1.;
    }
    if (young > 0.) sheet = group / all;
    lit = sumLit / all;
    return sum / all;
}

// The thicker a field of cloud is, the fewer gaps it has. `depth` is the optical depth of the whole cell. A group of
// showers keeps its gaps (broken = 1). The function Atmosphere::evenOut() in physics/atmosphere.h holds the same
// numbers; change the two together.
//
// `closed` is above 0 in the shield of a hurricane: the air streams outward from the wall of the eye and spreads the
// cloud, thus the shield is smooth in the middle, and it breaks up toward its edge. `sheet` is 1 for a strong storm; for
// a young one it comes from groupAt().
const float kFill = .6, kFull = 30.;

float evenOut(float share, float depth, float broken, float closed, float sheet) {
    float even = 1. - kFill * depth / (depth + kFull) * (1. - broken);
    return mix(pow(share, even) * (1.5 - .5 * even), sheet, .5 * closed);
}

// Optical depth of the low cloud and of the ice at one point. `s` is the picture of the model and `share` the number
// from above. Cloud that is thinner than kThin evaporates. Atmosphere::shown() holds the same number.
const float kThin = .3;

vec2 depths(vec4 s, float share) { return max(s.xy * s.xy * kDepthMax * share - kThin, 0.); }

// What the hurricanes change at the place c. They are too small for the maps of the model, thus the program sends each
// one as an object. The function changes `wind` to the wind of their shields: with the storm, round the eye like a slow
// wheel, and outward. Atmosphere::shieldTurn() explains the formula. `s` is the picture of the model.
struct Storms {
    float soft;   // see inkAt()
    float closed; // see evenOut()
    float young;  // see groupAt()
    float eye;    // the distance from the middle of a storm, 1 = the edge of its eye
};

Storms stormsAt(vec3 c, inout vec3 wind, inout vec4 s) {
    Storms o = Storms(0., 0., 0., 1e9);
    for (int i = 0; i < uStorms; ++i) {
        vec3 mid = uStorm[i].xyz, away = c - mid;
        float r = length(away), size = uStorm[i].w, part = r / size, strength = uStormNow[i].x, q = r / uStormNow[i].z;
        if (part > 1.6) continue;
        away = normalize(away - c * dot(c, away) + 1e-9); // along the ground
        wind = mix(wind, uStormWay[i].xyz, strength * smoothstep(1.2, .5, part));
        wind += uStormNow[i].y * r / (1. + q * q) * min((1.6 - part) / .6, 1.) *
                (cross(c, away) * sign(mid.z) + away * uShieldOut);
        o.soft = max(o.soft, kStormBlur * strength * smoothstep(1.2, .5, part));
        float closed = strength * smoothstep(.9, .1, part);
        if (closed > o.closed) {
            o.closed = closed;
            o.young = 1. - smoothstep(.35, .8, strength); // the shield closes while the wind grows from 22 to 33 m/s
        }
        s.z *= 1. - .8 * smoothstep(1.5, .5, part) * strength; // the shield is one sheet and not a group of showers
        if (uStormNow[i].w > 0.) o.eye = min(o.eye, r / uStormNow[i].w);
    }
    return o;
}

// Direction in the cube maps. The cells of the force model have equal angles, thus they need a correction.
vec3 mapDir(vec3 p) {
    if (uPlates != 2) return p;
    vec3 a = abs(p);
    return atan(p / max(a.x, max(a.y, a.z))) * (4. / PI);
}

// Height of the crust of today that belongs to a place in the past.
float oldHeight(uint id, vec3 p) {
    return textureLod(uHeight, uvOf(normalize(turn(uTurn[id * 3u], p))) + uHeightShift, 2.).r * 65535. - 32768.;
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
    if (uPlates == 0 || uPlates == 3) return look(uHeight, uvOf(p) + uHeightShift).r * 65535. - 32768.;
    vec4 d = crustAt(p);
    vec3 q = turn(gBack, p);
    float m;
    if (gFill) return 90. + (fbm(q * 30., 4) - .4) * 500. - uGeo.x;
    if (gFresh) { // new crust: height from the model, and small hills parallel to the ridge
        m = d.y + (fbm(q * 45., 5) - .47) * mix(700., 2600., smoothstep(0., 2500., d.y));
        if (uEarth == 0) m += 4200.; // a dry planet: use the old surface as the zero level
    } else {
        m = look(uHeight, uvOf(q) + uHeightShift).r * 65535. - 32768.;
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

// ---- Snow and ice of the Earth ---------------------------------------------------------------------
//
// The colour map of the Earth shows the snow of one day in the late spring. This snow goes first. Then the snow and the ice of
// the present date come on the ground. The model (engine/physics/seasons.h) has a cell for each 111 km. All smaller shapes
// come from the height of the ground, from the colours of the map, from a satellite picture of pack ice, and from noise.

float lightOf(vec3 c) { return dot(c, vec3(.3, .6, .1)); }

// How much a colour of the map is snow, 0 to 1. White is bright in all colours, and as blue as it is red. Sand and dry grass
// are yellow. The program that makes the map of the ground has the same rules (ground() in tools/maptool.cpp).
float whiteness(vec3 c) {
    return smoothstep(.09, .30, min(c.r, min(c.g, c.b))) * smoothstep(.78, .92, c.b / max(c.r, 1e-4));
}

// Takes the painted snow away. `m` is the height in metres. `old` tells how much of the pixel was painted white.
vec3 bare(vec3 c, vec2 uv, float m, float z, float glacier, out float old) {
    // Round the north pole the map has a white cap with a soft edge, over land and sea. Round Antarctica it has shelves of ice
    // that broke off years ago. The height says what is water, and there the white becomes open sea.
    float cap = max(smoothstep(.75, .95, c.b / max(c.r, 1e-4)) * smoothstep(.85, .87, z),
                    smoothstep(.02, .06, min(c.r, c.g)) * smoothstep(-.85, -.87, z));
    cap *= smoothstep(4., -12., m) * (1. - glacier);
    // The map is a JPEG file, and such a file keeps one colour for 16 pixels. Thus the coast of Greenland is grey in one block
    // and yellow in the next one. No ground without snow is so bright in the north: there the brightness alone decides.
    float bright = smoothstep(.15, .25, min(c.r, c.g)) * smoothstep(.80, .84, z);
    // The salt lakes of the subtropics are white too. Thus low ground counts only near the poles. South of 60 degrees the land
    // is white all year, thus its white stays.
    old = max(whiteness(c), bright) * (1. - cap) * (1. - glacier) * smoothstep(-.87, -.85, z) *
          max(smoothstep(.76, .80, abs(z)), smoothstep(1300., 2000., m) * smoothstep(.44, .50, abs(z)));
    if (old > 0.) c = mix(c, look(uGround, uv).rgb, old);
    return mix(c, vec3(.0131, .0439, .1778), cap); // the colour that the map has for the open sea
}

// The same kind of noise as noise() and fbm() in common.glsl, but from a table (snowTables() in seasonmap.cpp). One reading
// takes the place of eight random numbers. The pattern repeats after 256 cells, thus use it only for small shapes.
float quick(vec3 p) {
    vec3 i = floor(p), f = p - i;
    f = f * f * (3. - 2. * f);
    vec2 two = textureLod(uTables, vec3((i.xy + f.xy + vec2(37, 17) * i.z + .5) / 256., 0.), 0.).rg;
    return mix(two.x, two.y, f.z);
}

float quickSum(vec3 p, int n) {
    float a = .5, s = 0.;
    for (int i = 0; i < n; ++i) {
        s += a * quick(p);
        p = p * 2.03 + 17.1;
        a *= .5;
    }
    return s;
}

// Storms leave long, narrow stripes of snow on flat land, about 750 km long and 150 km wide. Their way round the Earth is a
// wave. After ten days other storms have come (StormClock in seasons.h), and the shader fades from the old ones to the new ones.
float storms(vec3 p, float lon) {
    vec2 s;
    for (int i = 0; i < 2; ++i) {
        float n = mod(uSeasonAges.x + float(i), 64.), side = asin(clamp(p.z, -1., 1.)) + .08 * sin(3. * lon + n * 1.7);
        vec3 q = vec3(p.xy * 8.5, side * 42.5) + n * vec3(5.3, 9.1, 3.7);
        s[i] = .85 * quick(q) + .3 * quick(q * vec3(2.6, 2.6, 2.1) + 7.) - .575; // a stripe, and pieces of stripes
    }
    float t = uSeasonAges.y;
    return mix(s.x, s.y, t) / sqrt(1. - 2. * t * (1. - t)); // the mean of two noises is weaker than one noise
}

// Eddies of the sea turn the edge of the ice into hooks and spirals. The table holds how far they move a place. `x` and `size`
// (the way from one eddy to the next) are in km, and `strength` goes from 0 = weak to 1 = strong.
vec2 eddies(vec2 x, float size, float strength) {
    vec4 d = textureLod(uTables, vec3(x / (16. * size), 1.), 0.);
    return x + size * mix(d.xy, d.zw, strength);
}

// The numbers of the model for this moment: height of the snow line in m, frost of the sea in K, temperature of the air at the
// level of the sea in degrees C, and frost of the lakes in K. `rise` says how the snow line moves, in m for one date.
vec4 seasonAt(vec2 uv, out float rise) {
    vec4 one = smoothMap(uSeasons, uv, uSeason.z), two = smoothMap(uSeasons, uv, 1. - uSeason.z);
    rise = two.r - one.r;
    return mix(one, two, uSeason.y);
}

// Turns a noise into an order: all values from 0 to 1 are equally frequent. The noise is nearly a bell curve, and `mean` and
// `spread` describe it.
float orderOf(float n, float mean, float spread) { return 1. / (1. + exp(-1.75 * (n - mean) / spread)); }

// Ice opens in an order: a pixel with a small `order` (0 to 1) becomes water first. `C` is the part of the sea under ice. The
// result is the ice in this pixel, with a soft step of the width `w`. The mean over all orders is exactly C.
float iceOf(float order, float C, float w) {
    float open = 1. - C;
    return clamp(C > 1. - .5 * w ? 1. - sqrt(2. * open / w) + order / w :
                 C < .5 * w      ? sqrt(2. * C / w) - (1. - order) / w :
                                   .5 + (order - open) / w, 0., 1.);
}

// A satellite picture of closed ice on the sea (512 km wide, NASA, 21 April 2016): x = the order in which the ice opens, as a
// number from a bell curve with the spread 1, y = the brightness of the ice. `x` is the place in km on a flat map of the pole,
// and `dx` and `dy` are its steps from one pixel of the screen to the next.
vec2 floes(vec2 x, vec2 dx, vec2 dy) {
    // The same picture again and again would look like a carpet. Thus the sea has areas of about 260 km with rough borders, and
    // each area has its own piece of the picture, turned by right angles or mirrored.
    vec2 y = x / 260. + .8 * vec2(quick(vec3(x / 150., 4.5)), quick(vec3(x / 150., 9.5))) +
             .12 * vec2(quick(vec3(x / 24., 1.5)), quick(vec3(x / 24., 7.5)));
    vec3 r = hash3(vec3(floor(y), 7.));
    mat2 turned = r.x < .5 ? mat2(1, 0, 0, 1) : mat2(0, 1, 1, 0);
    turned[0] *= fract(r.x * 2.) < .5 ? -1. : 1.;
    turned[1] *= fract(r.x * 4.) < .5 ? -1. : 1.;
    turned /= 512.;
    vec2 t = textureGrad(uPack, turned * x + r.yz, turned * dx, turned * dy).rg;
    t.x = clamp(t.x, .002, .998);
    // From far away one pixel holds many pixels of the picture, and the mean of many numbers lies near the middle. Nothing
    // would then open first, and the cracks would go away. This factor (measured) spreads the numbers again. `level` counts
    // how often the picture (two pixels for 1 km) became two times smaller.
    float level = clamp(.25 * log2(max(16. * dot(dx, dx) * dot(dy, dy), 1.)), 0., 5.);
    return vec2(log(t.x / (1. - t.x)) / 1.75 * (1. + .05 * level * level), t.y);
}

// The part of the sea under ice. The maps of the model show the mean of one month (SnowYear::icePart()). On one day the edge is
// 2.5 times sharper, and it has tongues and bays. They add as much ice as they take away, and they end inside the closed ice.
// `x` is the place in km, and `wide` the size of the pixel in km: a tongue that is smaller than two pixels goes away.
float tongues(vec2 x, float wide, float frost) {
    float s = 0., a = smoothstep(1.3, .3, abs(frost - .5)), cell = 210.;
    if (a <= 0.) return 0.;
    for (int i = 0; i < 4; ++i) {
        s += a * (quick(vec3(x / cell + 7.3 * float(i), uSeasonAges.z + 31. * float(i))) - .5) * smoothstep(.8, .4, wide / cell);
        a *= .55;
        cell *= .47;
    }
    return 2.79 * s;
}

// The same for one place: `day` comes from tongues(). Behind the edge the ice is loose, and it closes on the next 150 km. This
// takes some ice away, thus the edge lies 15 km farther out.
float closed(float frost, float day) { return smoothstep(-.25, .95, frost + day) * mix(1., smoothstep(-1., 2., frost), .5); }

// Ice on the sea: the colour, and the part of the pixel that it covers. `m` is the height of the sea floor in m, and `foot` is
// the size of the pixel in radians.
vec4 seaIce(vec3 p, vec2 uv, vec3 across, vec3 along, vec4 now, float m, float foot) {
    // A flat map of the pole, in km, gives each place on the sea two coordinates.
    const float R = 6371.;
    vec2 x = 2. * R * p.xy / (1. + abs(p.z));
    vec3 a = normalize(p + across), b = normalize(p + along);
    vec2 dx = 2. * R * a.xy / (1. + abs(a.z)) - x, dy = 2. * R * b.xy / (1. + abs(b.z)) - x;
    bool south = p.z < 0.;
    float wide = foot * R, day = tongues(x, wide, now.g), C = closed(now.g, day);

    // 1. The closed ice with its cracks. In the summer it is under pools of melted water, most of all in the north, and the
    //    floes are smaller. The floes round Antarctica are small all year.
    float pools = smoothstep(0., 4., now.b) * (south ? .3 : 1.), small = south ? 1. : pools, seen = smoothstep(8., 1.6, wide);
    vec2 t = vec2(0, 1);
    if (seen > 0.) {
        t = small < 1. ? floes(x, dx, dy) : vec2(0);
        if (small > 0.) t = mix(t, floes(x * 2.4, dx * 2.4, dy * 2.4), small) / vec2(sqrt(1. - 2. * small * (1. - small)), 1);
    }

    // 2. The edge. The sea moves the ice and breaks it into patches of all sizes. In deep water strong eddies wind some of them
    //    up into hooks and spirals. In shallow water the ice is frozen to the coast, thus it opens last.
    float patches = 0., close = smoothstep(.6, .92, C);
    if (now.g < 2.2 && wide < 12.) {
        float deep = 32768. - textureLod(uHeight, uv + uHeightShift, 3.).r * 65535.; // mean depth over 60 km, m
        float swirl = smoothstep(.4, .6, quick(vec3(x / 380., 6.5))) * smoothstep(80., 400., deep), rise;
        vec2 q = eddies(eddies(x, 56., swirl), 19., .35 * swirl), k = q / (2. * R);
        float z = (1. - dot(k, k)) / (1. + dot(k, k));
        float there = seasonAt(uvOf(vec3(k * (1. + z), south ? -z : z)), rise).g;
        C = mix(C, closed(there, day), smoothstep(12., 5., wide) * smoothstep(2.2, 1.6, now.g));
        patches = (quickSum(vec3(q / 34., 3.5), 5) - .484) / .096 + 1.4 * smoothstep(-45., -12., m) - .2;
    }
    // Some regions have many cracks, and others have almost none.
    float cracks = (.2 + .8 * smoothstep(.4, .65, quick(vec3(x / 420., 2.5)))) * smoothstep(-10., -40., m);
    vec2 weight = vec2(1. - close, mix(.75, 1., close) * seen);
    float order = orderOf(dot(weight, vec2(patches, t.x)) / max(length(weight), .01), 0., 1.);
    float part = iceOf(order, min(C, 1. - (.006 + .05 * pools) * cracks), mix(.3, .06, close) + .15 * smoothstep(.5, 2., wide));
    part = mix(C, part, mix(smoothstep(12., 5., wide), seen, close));

    // 3. The colours. In the cold a crack freezes again in one day, and young ice is grey. In the summer it stays open.
    float cold = smoothstep(-4., -14., now.b) * smoothstep(.5, .9, C), cover = mix(part, 1., cold);
    float white = mix(1., min(t.y, 1.), cold * cracks * .8) * (1. - .5 * max(quickSum(vec3(x / 300., 8.5), 4) - .47, 0.));
    vec3 floe = mix(vec3(.58, .62, .64), vec3(.80, .815, .845) * white, smoothstep(.35, .85, C));
    floe = mix(floe, vec3(.52, .55, .59), pools);
    return vec4(mix(vec3(.55, .565, .59), floe, part / max(cover, 1e-4)), cover);
}

// Snow and ice of the present date: the colour, and the part of the pixel that they cover. `base` is the colour of the ground
// in the units of the map, `m` the height in metres, `rough` the difference of the heights inside one pixel, and `toPole`
// the slope of the ground: above zero it goes down to the pole, thus the ground gets less light. `kind` tells which part of
// the pixel is a glacier, and if its water is a lake. In winter the function also makes the grass brown.
vec4 winter(vec3 p, vec2 uv, vec3 across, vec3 along, vec2 kind, float old, float m, float rough, float toPole,
            inout vec3 base) {
    float rise, glacier = kind.x, light = lightOf(base), foot = max(length(across), length(along)), lon = (uv.x - .5) * 2. * PI;
    vec4 now = seasonAt(uv, rise);
    float water = smoothstep(.0, .035, base.b - base.r * 1.08) * smoothstep(.22, .1, base.r) * (1. - glacier);
    float T = now.b - .0065 * max(m, 0.); // the air at the ground
    vec4 land = vec4(0), ice = vec4(0);

    if (water < 1.) {
        // 1. Snow on the ground. The model gives the height at which the snow starts.
        vec3 place = textureLod(uSeasons, vec3(uv, 2.), 0.).rgb;
        float ragged = 0., flat_ = 1. - smoothstep(.1, .5, place.x);
        // Storms bring new snow only where the air is cold enough. Where the line stands in warm air, only the rest of the
        // winter snow lies above it. Then all parts of the edge are up to 2.5 times smaller, see SnowYear::snowBelt().
        float belt = clamp((7.5 - (now.b - .0065 * now.r)) / 6.5, .4, 1.), above = (m - now.r) / belt;
        // The colour of ground under snow. Trees stand above the snow: a snowy forest is dark grey, and only open land is
        // white. Forests are dark in the map too, thus the map says how white the snow looks (a fit to NASA pictures).
        vec3 fresh = clamp(.07 + 3.3 * light + .55 * min(base.b / max(base.g, 1e-4), 1.), .20, .86) * vec3(1, 1, 1.04);
        if (abs(above) < 3200.) {
            ragged = (quickSum(p * 130., 3) - .4375) * 700. * smoothstep(.008, .003, foot) +
                     (quickSum(p * 1000., 3) - .4375) * mix(350., 150., flat_) * smoothstep(.0012, .0003, foot);
            // Storms, most of all on flat land. In the mountains the height decides. New snow lies in wide, loose fields. In
            // the spring the line moves up and only its edge melts, thus the edge is two times sharper.
            above += storms(p, lon) * mix(500., 2300., flat_) * mix(1., .5, smoothstep(-50., 200., rise));
            // Dark valleys and forests lose their snow first, and bright open land keeps it.
            float level = log2(max(max(length(gAcross * uTexSize.x), length(gAlong * uTexSize.x)), 1.)) + 3.;
            vec3 wide = textureLod(uDay, uv, level).rgb;
            above += clamp(light - lightOf(wide), -.12, .12) * 2500. * (1. - max(whiteness(wide), old));
            // Ground that leans to the pole keeps its snow longer. In the Alps this makes 170 m between the two sides.
            above += ragged + clamp(toPole * 1000., -100., 100.) / belt;
        }
        float soft = mix(350., 220., flat_) + .4 * rough / belt, snow = smoothstep(-soft, soft, above);

        // 2. Glaciers. They cool the air above them, thus their snow line lies lower. Below it the old ice comes out in bands,
        //    as in Greenland in July: blue and wet, then grey with lakes, then dark where dust lies on it, and light again at
        //    the border.
        float deep = now.r - 250. - m - ragged;
        vec3 old_ = mix(vec3(.84, .86, .90), vec3(.70, .80, .88), smoothstep(-120., 100., deep));
        old_ = mix(old_, vec3(.61, .65, .69), smoothstep(150., 400., deep));
        old_ = mix(old_, vec3(.36, .37, .41), smoothstep(450., 700., deep) * .85);
        old_ = mix(old_, vec3(.55, .60, .64), smoothstep(850., 1150., deep));
        land = vec4(mix(fresh, old_, glacier / max(glacier + (1. - glacier) * snow, 1e-4)), glacier + (1. - glacier) * snow);

        // 3. Grass, fields and forests without leaves are brown in the cold months. Fir trees stay dark green, and a desert
        //    has nothing to lose. The plants are half brown when the air is 1.8 degrees colder than in their warmest month,
        //    or at 13 degrees (a fit to twelve NASA pictures, see SnowYear::places).
        float half_ = min(place.y - .0065 * max(m, 0.) - 1.8, 13.3);
        float dead = smoothstep(half_ + 6., half_ - 6., T) * place.z * smoothstep(.035, .08, light) *
                     smoothstep(1.15, .95, base.r / max(base.g, 1e-4)) * (1. - water) * (1. - glacier);
        base = mix(base, vec3(1.29, 1.14, .80) * light + vec3(.002, .005, .012), dead);
    }
    float lake = smoothstep(.35, .65, kind.y);
    if (water > 0. && lake < 1. && now.g > -4.) ice = seaIce(p, uv, across, along, now, m, foot) * vec4(1, 1, 1, 1. - lake);
    if (water > 0. && lake > 0. && now.a > -1.) {
        // 4. Ice on the lakes. It has snow on it, and in the spring it becomes grey and wet. A large lake freezes in fields.
        float C = smoothstep(-1., 2., now.a), order = orderOf(quickSum(p * 110., 4), .468, .096);
        vec3 c = mix(vec3(.84, .85, .88), vec3(.55, .60, .65), smoothstep(-3., 4., T));
        ice = mix(ice, vec4(c, mix(iceOf(order, C, .35), C, smoothstep(.001, .003, foot))), lake);
    }
    float cover = mix(land.a, ice.a, water);
    return vec4(mix(land.rgb * land.a, ice.rgb * ice.a, water) / max(cover, 1e-4), cover);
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
        float ground = 0., rough = 0., toPole = 0.; // height in m, its difference in one pixel, slope down to the pole
        if (uRelief > 0.) {
            ground = metres(p);
            h = (uEarth == 1 && uFloor == 0 ? max(ground, 0.) : ground) * uRelief;
            float hx = heightAt(normalize(p + ea * e)) - heightAt(normalize(p - ea * e)),
                  hy = heightAt(normalize(p + no * e)) - heightAt(normalize(p - no * e));
            bump = normalize(n - (ea * hx + no * hy) / (2. * e));
            hills = reliefShadow(p, h, sun, nl, e * 1.3);
            rough = (abs(hx) + abs(hy)) * .5 / uRelief;
            toPole = -hy / uRelief / (2. * e * 6.371e6) * sign(p.z);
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
            vec4 white = vec4(0); // the snow and the ice: colour, and the part of the pixel that they cover
            if (uEarth == 1 && uSeason.x > 0.) {
                vec2 kind = look(uGlaciers, uv).ra;
                float old;
                vec3 clean = bare(base, uv, ground, p.z, kind.x, old);
                white = winter(p, uv, across * foot, along * slant, kind, old, ground, rough, toPole, clean);
                white.a *= uSeason.x;
                base = mix(base, clean, uSeason.x);
                // White slopes throw light on each other, thus their shadows are weak.
                bump = normalize(mix(bump, n, .5 * white.a));
                hills = mix(hills, 1., .35 * white.a);
            }
            // The map has no details below its pixel size. Add small noise when the camera is near. Snow is smooth.
            float zoomed = smoothstep(4., .7, foot * uTexSize.x / (2. * PI)) * (1. - .85 * white.a);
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
                base = mix(base, white.rgb, white.a);
                sea *= 1. - white.a;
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
            float ridge = 1.; // how much the relief of the cloud shows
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
                // The ink moves with the low wind in the tropics and with the mean of both layers in the belts of the
                // storms (InkMaps::move does the same). `lift` is the part of the high wind.
                float lift = .5 * smoothstep(15., 33., degrees(asin(min(abs(c.z), 1.))));
                vec3 wind = low + lift * (high - low);
                Storms storm = stormsAt(c, wind, s);
                vec2 sheet;
                float lit, own = inkAt(c, wind, across * foot, along * slant, sunward, storm.soft, storm.young,
                                       1. - side < 2.5 * t * pix, lit, sheet), full = dot(s.xy, s.xy) * kDepthMax;
                own = evenOut(own, full, s.z, storm.closed, sheet.x);
                lit = evenOut(lit, full, s.z, storm.closed, sheet.y);
                ridge = 1. + (kStormRidge - 1.) * storm.closed;
                // In the eye the air sinks and the cloud dries out. The wall round it leans outward, thus the cloud
                // becomes thick over 25 km and not at once.
                if (storm.eye < 9.) s.xy *= exp(-2.3 * clamp((1.7 - storm.eye * (.8 + .2 * own)) / 1.1, 0., 1.4));
                vec2 a = depths(s, own), b = uWork > 0 ? depths(s, lit) : a;
                // On the Earth the map of the satellites changes into the cloud of the model. The other worlds
                // have no such map; their change comes below.
                float part = uEarth == 1 ? uSimMix : 1.;
                here = mix(here, a, part);
                there = mix(there, b, part);
                // Lightning. A flash lights one tower from inside, thus it shows on the night side. The number of
                // flashes follows the thunder of the model. Space is cut into cubes, and nine times in each second every
                // cube gets new random numbers. The first one decides if there is a flash, and the others say where. The
                // light ends inside the cube, thus no flash is cut off at a wall.
                if (uWork > 0 && nl < .04) {
                    vec3 cube = floor(c * 70.), r = hash3(cube + mod(floor(uRes.w * 9.), 997.) * vec3(1.31, 2.17, .73));
                    if (r.x > .95) {
                        vec3 mid = cube + .35 + .3 * vec3(r.zy, fract(r.y * 7.));
                        float thunder = skyAt(uvOf(normalize(mid)), vec2(0)).w;
                        // The cloud spreads the light: a bright core and a wide, weak glow. Each flash has its own power.
                        float glow_ = max(1. - length(c * 70. - mid) / .35, 0.);
                        flash = step(1. - .05 * thunder * uSimMix, r.x) * smoothstep(.04, -.04, nl) * (.25 + .75 * r.y) *
                                1.6 * glow_ * glow_ * (.25 + .75 * glow_ * glow_);
                    }
                }
            }
            // From depth to light. The ice comes first, because the Sun meets it first: what it lets through
            // and the water sends back must come up through it again.
            float aIce = albedoOf(here.y, .78, mu); // crystals throw forward less than drops do
            float aLow = albedoOf(here.x, .85, mu), down = 1. - aIce;
            cloud = (aIce + down * aLow * down) * uCloudy;
            // A field of cloud is brighter than its mean in two directions. Toward the Sun, because each drop throws
            // light forward. And with the Sun behind the camera, because each heap then hides its own shadow. The curve
            // above is for a single drop. Inside a cloud the light turns many times and the sharp peak is gone, thus a
            // much weaker g and a limit stand here.
            float glint = min(forward(abs(dot(sun, rd)), .45), 2.5);
            float relief = .2 * ridge * clamp(log2((here.x + here.y + .7) / (there.x + there.y + .7)), -1.2 / ridge, 1. / ridge);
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
        glow += vec3(.62, .74, 1.) * flash * (.05 + 1.15 * cloud * cloud); // thick cloud shines, a gap stays dark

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
