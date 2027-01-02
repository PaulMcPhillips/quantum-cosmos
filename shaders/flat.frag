// The flat Earth and its fall. The matter is a box of cells (see DiscField in engine/physics/flatearth.h). This
// shader follows the ray of each pixel through the box until it hits the surface.
//
// There are two ways to know where the surface is:
//   1. Each cell knows how far its matter has moved. Thus the shader goes back to the first place of this
//      matter and asks: was this point inside of the disc? This gives sharp edges and the exact map of the Earth,
//      also on ground that has moved and bent.
//   2. When the matter has mixed, there is no clear way back. Then the surface is where the cells are half full.
// `mixed` says how much of the second way a point needs.
//
// Unit: 1000 km, in the axes of the disc. z points to the north, and the middle of the top face is the North Pole.
#include "common.glsl"
in vec3 vP;
out vec4 o;
uniform mat3 uAxes;
uniform vec3 uCentre, uEye, uSun, uSunColour, uLow, uSize;
uniform vec4 uDisc; // radius, half of the thickness, height and width of the ice wall
uniform float uUnit, uFill, uTime, uTurned, uSeconds, uClouds; // uTime in hours after the release
uniform int uMaps;
layout(binding = 0) uniform sampler3D uWay;    // way of the matter; w: how full the cell is
layout(binding = 1) uniform sampler3D uMatter; // temperature, part of iron, mixed
layout(binding = 2) uniform sampler2D uDay;
layout(binding = 3) uniform sampler2D uHeight;
layout(binding = 4) uniform sampler2D uCloudMap;
layout(binding = 5) uniform sampler2D uNight;
layout(binding = 6) uniform sampler3D uEmpty; // blocks of 4 x 4 x 4 cells: how many blocks away is the matter?

const float cell = .3;

vec3 inBox(vec3 p) { return (p - uLow) / (cell * vec3(textureSize(uWay, 0))); }

// A ray can go so far from this point, and it meets no matter. 0: matter is near.
float emptyAhead(vec3 p) {
    ivec3 b = clamp(ivec3((p - uLow) / (cell * 4.)), ivec3(0), textureSize(uEmpty, 0) - 1);
    return (texelFetch(uEmpty, b, 0).r * 255. - 1.) * cell * 4. - cell;
}

// The height of the ice on top of the wall: towers, gaps and steps
float wallTop(vec3 q) {
    vec3 a = vec3(q.xy, 0.);
    float ridge = 1. - abs(2. * noise(a * 5.) - 1.);
    return uDisc.z * (.62 + .45 * (noise(a * 1.1) - .3) + .30 * ridge * ridge + .16 * (noise(a * 15.) - .5) + .07 * (noise(a * 43.) - .5));
}

// The distance from a point to the disc as it was at the start. Negative inside.
float disc(vec3 q) {
    // The noise needs the most time, and only the edge needs it. Over the middle, the disc is a flat plate.
    float far = length(q.xy);
    if (far < uDisc.x - 2.2) return abs(q.z) - uDisc.y;
    // Away from the edge, the distance to a simple ring round the edge and its wall is enough. It is never
    // larger than the true distance.
    float hull = length(max(vec2(far - uDisc.x - .12, max(q.z - uDisc.y - uDisc.z * 1.4, -q.z - uDisc.y - .03)), 0.));
    if (hull > .12) return hull;
    q.xy += .05 * (vec2(noise(q * 5.), noise(q * 5. + 31.)) - .5) * smoothstep(uDisc.x - 2., uDisc.x - 1.2, length(q.xy));
    float r = length(q.xy), edge = uDisc.x + .10 * (noise(vec3(q.xy * 1.7, q.z * 2.)) - .5) +
                                   .05 * (noise(vec3(q.xy * 6., q.z * 9.)) - .5);
    vec2 d = vec2(r - edge, abs(q.z) - uDisc.y);
    float rock = min(max(d.x, d.y), 0.) + length(max(d, 0.));
    if (abs(r - uDisc.x) > 2.) return rock;
    // The wall: a ring of ice. Its inner side is a cliff.
    float inner = uDisc.x - uDisc.w * (1. + .35 * (noise(vec3(q.xy * 2.3, 4.)) - .5) + .10 * (noise(vec3(q.xy * 13., 4.)) - .5));
    vec2 w = vec2(max(inner - r, r - edge - .02), max(uDisc.y - .05 - q.z, q.z - uDisc.y - wallTop(q)));
    return min(rock, min(max(w.x, w.y), 0.) + length(max(w, 0.)));
}

struct Spot {
    float f;     // distance to the surface, negative inside
    float mixed; // 0: the way back is exact, 1: nobody knows it
    float soft;  // the same for the shape. The eye sees errors of the shape earlier than errors of the colour
    vec3 from;   // the first place of this matter
    float full;
    float near; // 0: no matter is near
    float heat; // K
    float iron; // part of iron
};

Spot look(vec3 p) {
    Spot s;
    vec3 uvw = inBox(p);
    vec4 w = textureLod(uWay, uvw, 0.);
    vec4 m = textureLod(uMatter, uvw, 0.) * vec4(65535., 1., 8., 1.); // see FlatDisc::build()
    // Cells without matter hold zeros. m.w is the part of the cells here that know their way. The division by
    // it gives the mean of these cells alone.
    float known = max(m.w, 1e-3);
    s.near = m.w;
    s.heat = m.x / known;
    s.iron = m.y / known;
    m.z /= known;
    s.from = p - w.xyz / known;
    s.full = w.w;
    s.mixed = max(smoothstep(.45, 1.1, m.z), smoothstep(1.05, 1.5, uTime));
    s.soft = max(smoothstep(.12, .45, m.z), smoothstep(.55, .95, uTime));
    float dense = (.5 - w.w) * .8;
    // Where no matter is near, nobody knows a way back: this is empty space
    s.f = s.soft >= 1. ? dense : mix(m.w < .05 ? .2 : disc(s.from), dense, s.soft);
    return s;
}

float fieldAt(vec3 p) { return look(p).f; }

// A ray that is nearer to the surface than half a pixel is a hit. Far away, half a pixel is larger than the empty
// space in the box. Without the limit, the whole box would count as rock, and the Earth would be a cube.
float nearEnough(float t) { return min(.0004 * t, .03); }

// Light of hot matter compared with daylight. The law of Planck for red light grows by a factor of a million from
// 1000 K to 3000 K. The eye and the camera press this together, thus the curve has a small power.
vec3 glow(float T) {
    if (T < 750.) return vec3(0);
    float x = 1. / (exp(23980. / T) - 1.) / 3.5e-7; // 3.5e-7: the same for a white wall in the sunlight
    return blackbody(T) * .62 * pow(x, .20) * smoothstep(750., 1000., T);
}

// The temperature that the eye sees. The matter below can have 10 000 K, but above 2300 K rock boils, and its
// vapour hides the ground. Thus the light comes from the cooler top of the vapour.
float seen(float T) { return T < 2100. ? T : 2100. + 800. * (1. - exp(-(T - 2100.) / 6000.)); }

vec2 mapOf(vec3 q) { // place on the maps of the Earth. The distance from the middle is the distance from the North Pole
    return vec2(atan(q.y, q.x) / (2. * PI) + .5, clamp(length(q.xy) / uDisc.x, 0., 1.));
}

// The maps have a seam at the longitude of 180 degrees. The slopes across it would be wrong, thus the level of
// detail comes from the size of a pixel.
vec4 readMap(sampler2D t, vec2 uv, float foot) {
    float across = foot * float(textureSize(t, 0).x) / (2. * PI * max(uv.y * uDisc.x, .3)),
          along = foot * float(textureSize(t, 0).y) / uDisc.x;
    return textureLod(t, uv, log2(max(max(across, along) * .7, 1.)));
}

void main() {
    vec3 dir = normalize(vP), d = normalize(transpose(uAxes) * dir);
    // Where the ray goes into the box and out of it
    vec3 a = (uLow + cell - uEye) / d, b = (uLow + uSize - cell - uEye) / d, n0 = min(a, b), n1 = max(a, b);
    float t = max(max(n0.x, max(n0.y, n0.z)), 0.), end = min(n1.x, min(n1.y, n1.z));
    if (end <= t) discard;
    float pixel = uRes.z * 2. / uRes.y; // size of a pixel at the distance 1
    t += .3 * hash1(vec3(gl_FragCoord.xy, 1.)) * step(.9, uTime); // hides the edges between the steps

    vec3 light = vec3(0); // light of the air and of the vapour before the surface
    float pass = 1.;      // part of the light from behind that comes through
    bool hit = false;
    float last = t, f = 1.;
    bool known = false; // is f a real distance, or only a guess in empty space?
    // The air: 40 km high on this disc, because its gravity is weak. Later the heat drives it away.
    float air = 1. - smoothstep(.5, 1.2, uTime);
    for (int i = 0; i < 220 && t < end; ++i) {
        vec3 p = uEye + d * t;
        float jump = emptyAhead(p);
        if (jump > 0.) {
            last = t;
            known = false;
            t += jump;
            continue;
        }
        Spot s = look(p);
        // The height at the last step. In empty space nobody knows it: then the slope of the ray gives it.
        float before = known ? f : max(s.f - d.z * (t - last), s.f);
        known = s.near > .05;
        f = s.f;
        // The air gets thinner with the height h as exp(-h / 41 km). Between two steps the height changes evenly, thus
        // the light of this part has an exact formula. A simple sum of the steps would draw bands on the sea.
        if (air > 0. && f < .3 && s.near > .05 && s.mixed < 1. && s.from.z > uDisc.y - .02) {
            const float H = .041;
            float h0 = max(before, 0.), h1 = max(f, 0.), part = t - last;
            if (f < nearEnough(t) && h0 > f + 1e-3) { // the last part always goes to the ground itself
                part *= min(h0 / (h0 - f), 3.);
                h1 = 0.;
            }
            float e0 = exp(-h0 / H), e1 = exp(-h1 / H);
            float q = (abs(h0 - h1) > 1e-3 ? H * (e1 - e0) / (h0 - h1) : e1) * part * air;
            float sun = smoothstep(-.06, .12, uSun.z);
            light += pass * vec3(.16, .38, .95) * q * 1.5 * sun * uSunColour;
            pass *= exp(-q * .5);
        }
        if (f < nearEnough(t)) {
            hit = true;
            break;
        }
        // Mixed matter has no sharp edges, thus larger steps are enough there.
        float go = s.soft < 1. ? clamp(f * .75, max(.012, .0006 * t), .24) : clamp(f * 1.1, .02, .45);
        if (s.mixed > .3 && s.full > .015) { // vapour and drops of rock round the hot body
            float thick = s.full * smoothstep(.015, .2, s.full) * mix(2.4, 1.2, smoothstep(2.5, 5., uTime)) * go;
            vec3 c = glow(seen(s.heat) * .93) + vec3(.30, .25, .21) * .35 * smoothstep(2600., 1200., s.heat);
            float cover = 1. - exp(-thick);
            light += pass * c * cover;
            pass *= 1. - cover;
        }
        last = t;
        t += go;
        if (pass < .02) break;
    }
    if (!hit) {
        if (pass > .995 && dot(light, vec3(1)) < .002) discard;
        o = vec4(light, 1. - pass);
        gl_FragDepth = pass < .5 ? depthOf(dir * t * 1000.) : 0.;
        return;
    }
    for (int i = 0; i < 6; ++i) { // find the exact place between the last two steps
        float c = (last + t) * .5;
        if (fieldAt(uEye + d * c) < nearEnough(c)) t = c;
        else last = c;
    }
    vec3 p = uEye + d * t;
    Spot s = look(p);
    float T = s.heat, foot = t * pixel, e = max(mix(.006, .14, s.soft), min(foot * 1.2, .5));
    vec3 n = normalize(vec3(fieldAt(p + vec3(e, 0, 0)) - fieldAt(p - vec3(e, 0, 0)),
                            fieldAt(p + vec3(0, e, 0)) - fieldAt(p - vec3(0, e, 0)),
                            fieldAt(p + vec3(0, 0, e)) - fieldAt(p - vec3(0, 0, e))) + 1e-9);

    // ---- The material
    vec3 q = s.from, base;
    float r = length(q.xy), shiny = 0.;
    bool top = q.z > uDisc.y - mix(.06, .3, s.soft) && (s.soft < .5 || n.z > -.2);
    float ice = 0.;
    // Bare rock: layers, cracks and stones
    float layer = fbm(vec3(q.xy * .8, q.z * 14.), 4), grain = fbm(q * 9., 4);
    vec3 stone = mix(vec3(.20, .165, .135), vec3(.36, .29, .23), layer) * (.65 + .8 * grain);
    stone = mix(stone, vec3(.15, .14, .135), smoothstep(.15, .5, uDisc.y - abs(q.z)) * .5); // the mantle is darker
    base = stone;
    float bumps = 1.;
    if (top) {
        if (uMaps > 0) {
            vec2 uv = mapOf(q);
            base = readMap(uDay, uv, foot).rgb;
            shiny = smoothstep(.02, .12, base.b - base.r) * step(base.r, .25);
            // Mountains: the slope of the height map turns the light. 16 times too high, as on a relief map
            float h = max(foot, .012);
            vec2 e1 = vec2(h / (2. * PI * max(r, .2)), 0.), e2 = vec2(0., h / uDisc.x);
            float gx = readMap(uHeight, uv + e1, foot).r - readMap(uHeight, uv - e1, foot).r,
                  gy = readMap(uHeight, uv + e2, foot).r - readMap(uHeight, uv - e2, foot).r;
            vec3 radial = vec3(q.xy / max(r, 1e-3), 0.), around = vec3(-radial.y, radial.x, 0.);
            n = normalize(n - (around * gx + radial * gy) * (.16 / h) * (1. - shiny) * (1. - s.mixed));
        }
        // The wall of ice, and the ice at its foot
        float in_ = uDisc.x - uDisc.w * 1.25;
        ice = smoothstep(in_ - .5, in_, r) * (1. - s.mixed);
        float crack = fbm(q * vec3(14., 14., 5.), 4);
        vec3 frozen = mix(vec3(.42, .62, .80), vec3(.88, .93, .97), smoothstep(.25, .6, crack));
        frozen *= mix(1., .82, smoothstep(.55, .2, n.z)); // the cliff is clear, blue ice
        base = mix(base, frozen, ice);
        shiny *= 1. - ice;
        if (uMaps > 0 && uClouds > 0.) { // clouds, until the ground is hot
            float c = smoothstep(.12, .85, readMap(uCloudMap, mapOf(q), foot).r) * (1. - ice) * (1. - smoothstep(.45, .9, uTime));
            base = mix(base, vec3(.85), c * .9);
            shiny *= 1. - c;
        }
    }
    base = mix(base, stone, s.mixed);
    base = mix(base, vec3(.33, .32, .32) * (.7 + .5 * grain), s.iron * s.mixed);
    // Heat: the ice and the seas boil away, plants burn, and rock becomes black before it glows.
    base = mix(base, stone * .75, smoothstep(330., 620., T));
    shiny *= 1. - smoothstep(330., 400., T);

    // ---- The light
    float facing = dot(n, uSun), lit = max(facing, 0.);
    if (facing > 0.) { // does another part of the body stand before the Sun?
        float go = .04 + min(foot, .5), open = 1.;
        vec3 w = p + n * (.02 + min(foot * 2., .5));
        for (int i = 0; i < 26; ++i) {
            vec3 x = w + uSun * go;
            vec3 u = inBox(x);
            if (any(lessThan(u, vec3(0))) || any(greaterThan(x, uLow + uSize))) break;
            float jump = emptyAhead(x);
            if (jump > 0.) {
                go += jump;
                continue;
            }
            Spot k = look(x);
            if (k.near < .05) { // nothing is known here, thus the distance is only a guess. It makes no shadow
                go += .2;
                continue;
            }
            float h = k.f;
            open = min(open, clamp(h * 9. / go + .5, 0., 1.));
            if (open <= 0.) break;
            go += clamp(h * .8, .03 + go * .06, .5);
        }
        lit *= open;
    }
    vec3 c = base * (lit * uSunColour * 1.25 + uFill + .010);
    vec3 half_ = normalize(uSun - d);
    c += shiny * lit * uSunColour * .55 * pow(max(dot(n, half_), 0.), 90.);
    if (uMaps > 0 && top && uTime < .8) // city lights, while there are cities
        c += pow(readMap(uNight, mapOf(q), foot).rgb, vec3(1.35)) * vec3(1., .74, .42) * .5 * smoothstep(.03, -.03, uSun.z) *
             (1. - ice) * (1. - smoothstep(.2, .7, uTime));

    // ---- The glow. Lava has a dark skin with bright cracks. The pattern turns with the body.
    if (T > 700.) {
        float ca = cos(uTurned), sa = sin(uTurned);
        vec3 w = vec3(ca * p.x + sa * p.y, ca * p.y - sa * p.x, p.z);
        w += .5 * vec3(noise(w * .9 + uSeconds * .05), noise(w * .9 + 19.), noise(w * .9 + 41. - uSeconds * .04));
        float cold = fbm(w * 1.5 + 3., 5), fine = fbm(w * 6. + uSeconds * .03, 4);
        float vein = 1. - smoothstep(0., .10, abs(fbm(w * 2.6, 4) - .47));
        float S = seen(T);
        S -= (smoothstep(.34, .62, cold) * 620. + (fine - .45) * 420.) * smoothstep(700., 1700., T) * (1. - .55 * vein);
        // The ball at the end: clouds of rock drops in bands, because it turns fast. A cloud is cooler than the
        // gas below it, thus it is darker. At the rim the eye sees only the high and cool layers.
        float gas = smoothstep(2200., 5000., T);
        vec3 flow = vec3(w.xy * .35, w.z * 1.1);
        flow += .55 * (vec3(noise(w * .8 + uSeconds * .02), noise(w * .8 + 7.), noise(w * .8 + 23.)) - .5);
        float cloud = fbm(flow * 1.6 + 11., 6), small = fbm(flow * 7. - 5., 4);
        S -= gas * (smoothstep(.34, .60, cloud) * 1350. + (small - .45) * 900.);
        S *= mix(1., .80 + .20 * sqrt(clamp(-dot(n, d), 0., 1.)), gas);
        c += glow(S);
        }
    o = vec4(light + c * pass, 1.);
    gl_FragDepth = depthOf(dir * t * 1000.);
}
