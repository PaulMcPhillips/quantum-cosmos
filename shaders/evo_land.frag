// The landscape far behind the oak: mountains on the left, a plain with a river, and the coast on the right.
// The program draws this picture one time, in strips, and keeps it as a texture. Thus the shader can take its time.
// It walks along each ray until it meets the ground ("ray marching"). 1 unit = 1 km.
#include "evo.glsl"
in vec2 vUv;
out vec4 o; // alpha: 0 = sky, 1 = land, 2 = sea
uniform vec4 uPart; // the part of the picture for this call: lower left corner and size, 0..1
uniform vec2 uWide; // the picture goes from -uWide.x to +uWide.x, and from 0 to uWide.y downward

const vec3 L = vec3(-.62, .50, -.60); // direction to the sun in the landscape, not normalised
const float HORIZON = .285, EYE = .17;

// A random field with its slope: value, d/dx, d/dy
vec3 noiseD(vec2 p) {
    vec2 i = floor(p), f = fract(p), u = f * f * f * (f * (f * 6. - 15.) + 10.), du = 30. * f * f * (f * (f - 2.) + 1.);
    float a = hash21(i), b = hash21(i + vec2(1, 0)), c = hash21(i + vec2(0, 1)), d = hash21(i + vec2(1, 1));
    return vec3(a + (b - a) * u.x + (c - a) * u.y + (a - b - c + d) * u.x * u.y,
                du * (vec2(b - a, c - a) + (a - b - c + d) * u.yx));
}

// Mountains with sharp ridges and smooth valleys: where the ground is steep already, finer detail gets weaker. This
// copies the work of water, which carries loose rock down.
float ridges(vec2 p, int n) {
    float a = 0., b = 1.;
    vec2 d = vec2(0);
    for (int i = 0; i < n; ++i) {
        vec3 q = noiseD(p);
        d += q.yz;
        a += b * q.x / (1. + dot(d, d));
        b *= .5;
        p = mat2(1.6, -1.2, 1.2, 1.6) * p;
    }
    return a;
}

float coast(float z) { return z * (.215 + .03 * sin(z * 1.1 + 1.) + .012 * sin(z * 4.3)) - .002 * z * z; }

float river(vec2 p) { // distance to the middle of the river
    float z = 2.3 - .30 * p.x + .30 * sin(p.x * 2.4 + .5) + .10 * sin(p.x * 6.1);
    return abs(p.y - z);
}

float mountains(vec2 p) { // 0..1: how much of a mountain is here
    float q = p.x / p.y + .09 * (noise2(p * .5) - .5);
    return smoothstep(-.03, -.60, q) * smoothstep(1.6, 9., p.y) + .10 * smoothstep(15., 30., p.y) * smoothstep(.2, -.1, q);
}

// How much forest grows here, 0..1
float forest(vec2 p, float h) {
    float f = smoothstep(.47, .58, fbm2(p * 1.15 + 3., 4)) + .30 * smoothstep(.50, .62, fbm2(p * 3.1 + 21., 3)) + smoothstep(.05, .2, h) * .8;
    return clamp(f, 0., 1.) * smoothstep(1.25, .8, h + .3 * noise2(p * 3.)) * smoothstep(.07, .16, river(p)) *
           smoothstep(.05, .12, coast(p.y) - p.x);
}

float ground(vec2 p, int n) {
    float m = mountains(p);
    float h = .012 + .03 * fbm2(p * 1.7, 3) * smoothstep(.8, 2.5, p.y);
    h += .25 * smoothstep(.02, .30, m) * fbm2(p * .9 + 5., 4);                // the foothills
    if (m > .01) h += 3.3 * m * max(ridges(p * .31 + vec2(3.7, 1.3), n) - .22, 0.); // the high rock
    h *= smoothstep(-.02, .62, river(p)) * .95 + .05;                         // the wide valley of the river
    h -= .016 * smoothstep(.045, .0, river(p)) * step(p.x, coast(p.y) + .2);
    float s = (coast(p.y) - p.x) / (.06 + .02 * p.y);                         // below the sea on the right
    return mix(-.04, h, smoothstep(-.3, 1., s));
}

// The round tops of single trees
float trees(vec2 p, float f) {
    vec2 q = p * 46., i = floor(q);
    float best = 0.;
    for (int y = -1; y < 2; ++y)
        for (int x = -1; x < 2; ++x) {
            vec2 c = i + vec2(x, y), r = hash22(c);
            if (r.x * .9 + .08 > f) continue;
            float d = length(q - c - .2 - .6 * r.yx) / (.48 + .35 * r.y);
            best = max(best, sqrt(max(1. - d * d, 0.)) * (.6 + .6 * r.y));
        }
    return best;
}

float full(vec2 p, int n, float t) { // the ground with its trees
    float h = ground(p, n);
    if (t < 9. && h > .003) h += .017 * trees(p, forest(p, h)) * smoothstep(9., 5., t);
    return h;
}

vec3 sky(vec3 d) {
    float y = max(d.y, 0.);
    vec3 c = mix(vec3(.50, .66, .86), vec3(.055, .175, .54), pow(smoothstep(0., .55, y), .62));
    return c + vec3(.30, .20, .09) * exp(-y * 14.) * (.5 - .4 * d.x);
}

void main() {
    vec2 uv = uPart.xy + vUv * uPart.zw;
    vec2 at = vec2((uv.x * 2. - 1.) * uWide.x, (1. - uv.y) * uWide.y);
    vec3 d = normalize(vec3(at.x * 1.6, (HORIZON - at.y) * 1.6, 1.)), e = vec3(0, EYE, 0), l = normalize(L);
    vec3 air = sky(vec3(d.x, .0, d.z));
    float t = .5, last = .5, lastGap = 1.;
    bool hit = false, sea = false;
    for (int i = 0; i < 420 && t < 70.; ++i) {
        vec3 p = e + d * t;
        if (p.y > 3.6) break;
        float h = full(p.xz, 9, t), gap = p.y - max(h, 0.);
        if (gap < .0004 * t) {
            hit = true;
            sea = h < 0.;
            break;
        }
        last = t;
        t += clamp(gap * .42, .0016 * t, .5 + .05 * t);
    }
    if (!hit) {
        o = vec4(sky(d), 0.);
        return;
    }
    for (int i = 0; i < 9; ++i) { // find the exact place between the last two steps
        float m = (last + t) * .5;
        vec3 p = e + d * m;
        if (p.y < max(full(p.xz, 9, m), 0.)) t = m; else last = m;
    }
    vec3 p = e + d * t, c;
    if (sea || ground(p.xz, 5) < 0.) {
        t = EYE / max(-d.y, 1e-4);
        p = e + d * t;
        // Water: near the shore it is light green, further out dark blue. Small waves break the mirror.
        float deep = clamp((p.x - coast(p.z)) / (.10 + .09 * p.z), 0., 1.);
        float k = 1. / (1. + t * .6);
        vec2 w = vec2(fbm2(p.xz * vec2(30., 70.), 5), fbm2(p.xz * vec2(34., 62.) + 9., 5)) - .48;
        vec3 n = normalize(vec3(w.x * .7 * k, 1., w.y * 1.1 * k));
        float f = .03 + .97 * pow(1. - max(dot(-d, n), 0.), 5.);
        vec3 body = mix(vec3(.10, .34, .33), vec3(.012, .085, .16), pow(deep, .6));
        bool inland = p.x < coast(p.z) - .02;
        if (inland) body = vec3(.03, .09, .10);
        c = mix(body, sky(reflect(d, n) * vec3(1, 1, 1)), clamp(f, 0., .8));
        c += vec3(1.3, 1.15, .85) * pow(max(dot(reflect(d, n), l), 0.), 140.);
        float shore = (p.x - coast(p.z)) / (.02 + .012 * p.z); // foam in rows that follow the coast
        if (!inland) c = mix(c, vec3(.92), smoothstep(.55, .9, sin(shore * 5. + 3. * noise2(p.xz * 14.)) * .5 + .5) *
                                               smoothstep(3.2, .2, shore) * .75 * smoothstep(.3, .6, noise2(p.xz * 60.)));
        c = mix(c, air * 1.02, 1. - exp(-t * .045));
        o = vec4(c, inland ? 1. : 2.);
        return;
    }
    float s = .0011 * t, h = ground(p.xz, 12);
    vec3 n = normalize(vec3(full(p.xz - vec2(s, 0), 13, t) - full(p.xz + vec2(s, 0), 13, t), 2. * s,
                            full(p.xz - vec2(0, s), 13, t) - full(p.xz + vec2(0, s), 13, t)));
    vec3 big = normalize(vec3(ground(p.xz - vec2(.05, 0), 6) - ground(p.xz + vec2(.05, 0), 6), .1,
                              ground(p.xz - vec2(0, .05), 6) - ground(p.xz + vec2(0, .05), 6)));
    // The ground without its trees decides what grows here. The round tops of trees are steep, but they are no rock.
    vec3 slope = normalize(vec3(ground(p.xz - vec2(s, 0), 12) - ground(p.xz + vec2(s, 0), 12), 2. * s,
                                ground(p.xz - vec2(0, s), 12) - ground(p.xz + vec2(0, s), 12)));
    float f = forest(p.xz, h), patchy = fbm2(p.xz * 2.1 + 1.7, 5), fine = fbm2(p.xz * 26., 4);
    // ---- the colours of the land
    vec3 grass = mix(vec3(.16, .235, .045), vec3(.33, .33, .10), smoothstep(.38, .66, patchy));
    grass = mix(grass, vec3(.42, .36, .13), .55 * smoothstep(.60, .74, fbm2(p.xz * .8 + 11., 4))); // dry meadows
    grass *= .72 + .56 * fine;
    float strata = noise2(vec2(h * 38. + 3. * fine, p.x * 1.3));
    vec3 rock = mix(vec3(.25, .22, .20), vec3(.40, .36, .31), strata) * (.65 + .7 * fbm2(p.xz * 9., 5));
    c = mix(rock, grass, smoothstep(.72, .88, slope.y + .10 * (patchy - .5)) * smoothstep(1.7, .9, h + .4 * patchy));
    float top = t < 9. ? trees(p.xz, f) : .5;
    vec3 wood = mix(vec3(.022, .060, .012), vec3(.088, .140, .022), noise2(p.xz * 31.) * .6 + .4 * top);
    c = mix(c, wood, clamp(f * 1.6, 0., 1.) * smoothstep(.0, .12, t < 9. ? top : .5));
    float snow = smoothstep(1.25, 1.75, h + .7 * (fbm2(p.xz * 2.2, 5) - .5) + .25 * big.z * -1.) * smoothstep(.45, .68, slope.y);
    c = mix(c, vec3(.86, .90, .96), snow);
    float beach = smoothstep(.055 + .02 * p.z, .012, coast(p.z) - p.x);
    c = mix(c, vec3(.68, .56, .38) * (.85 + .3 * fine), beach);
    // ---- the light: the sun with the shadow of the mountains, and the blue sky
    float shade = 1.;
    for (float q = .03, i = 0.; i < 46. && q < 9.; ++i) {
        vec3 x = p + vec3(0, .002 * t, 0) + l * q;
        float g = x.y - ground(x.xz, 6);
        shade = min(shade, 9. * g / q + .35);
        if (shade < 0.) break;
        q += clamp(g * .6, .03, .5);
    }
    shade = smoothstep(0., 1., clamp(shade, 0., 1.));
    shade *= .62 + .38 * smoothstep(.40, .56, fbm2(p.xz * .32 + 2.2, 4)); // soft shadows of the clouds
    float sun = max(dot(n, l), 0.) * shade, open = .55 + .45 * n.y;
    c *= sun * vec3(2.45, 2.10, 1.58) + open * vec3(.27, .36, .52) + vec3(.07, .065, .035);
    c *= mix(1., .55 + .6 * top, f * step(t, 9.));
    // ---- the air between: far things become blue and light
    vec3 stay = exp(-t * vec3(.019, .025, .040));
    o = vec4(c * stay + air * 1.03 * (1. - stay), 1.);
}
