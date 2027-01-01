// The whole background of the scene "Evolution": the landscape with its sky, the meadow in front, the cut through the
// sea and through the soil, and the old paper with the wide arrow that leads down through time.
#include "evo.glsl"
out vec4 o;
layout(binding = 0) uniform sampler2D uLand;
uniform vec4 uTop;        // landscape: x of its middle, y of its upper edge, size of its unit, y of its lower edge (pixels)
uniform vec2 uWide;       // size of the landscape texture in its units
uniform float uColumn;    // width of the column of the page, pixels
uniform vec4 uSoil;       // the soil fades from x to y (in columns); z = opacity of the landscape texture
uniform vec4 uArrow;      // the arrow: start and end (columns), half width, strength
uniform vec4 uBand[20];   // upper edge (columns) and colour of each period
uniform int uBands;
uniform vec4 uGround[16]; // the front of the land: x, back edge, front edge, kind (0 grass, 1 rock, -1 sand)
uniform int uGrounds;
uniform float uSea;       // height of the sea in the landscape
uniform float uCalm;      // 0 = nothing moves

// The back edge, the front edge and the kind of the land at x
vec3 land(float x) {
    for (int i = 1; i < uGrounds; ++i)
        if (x < uGround[i].x || i == uGrounds - 1) {
            float t = clamp((x - uGround[i - 1].x) / (uGround[i].x - uGround[i - 1].x), 0., 1.);
            return mix(uGround[i - 1].yzw, uGround[i].yzw, t * t * (3. - 2. * t));
        }
    return uGround[0].yzw;
}

// ---- stones in the soil: each cell of a grid can hold one. The result: height, number, distance to the edge
vec3 stones(vec2 p, float many) {
    vec2 i = floor(p);
    vec3 best = vec3(0, 0, -1);
    for (int y = -1; y < 2; ++y)
        for (int x = -1; x < 2; ++x) {
            vec2 c = i + vec2(x, y), r = hash22(c);
            float k = hash21(c + 31.7);
            if (k > many) continue;
            vec2 d = p - c - .25 - .5 * r;
            float a = r.x * 6.28;
            d = mat2(cos(a), -sin(a), sin(a), cos(a)) * d;
            d.y *= 1.3 + r.y;
            d += .08 * (vec2(noise2(d * 5. + c), noise2(d * 5. - c)) - .5);
            float q = 1. - dot(d, d) / pow(.16 + .26 * r.y, 2.);
            if (q > best.z) best = vec3(sqrt(max(q, 0.)), k / many, q);
        }
    return best;
}

vec3 soil(vec2 q, float wet) { // q in columns: x from the middle, y down from the lower edge of the landscape
    float warp = fbm2(q * vec2(2.3, 1.6), 4) - .5, d = q.y + .16 * warp;
    float grain = fbm2(q * 95., 4), fine = noise2(q * 420.);
    // The layers: dark humus, brown earth, yellow clay, grey rock
    vec3 c = mix(vec3(.052, .032, .018), vec3(.150, .085, .042), smoothstep(-.02, .22, d));
    c = mix(c, vec3(.235, .150, .080), smoothstep(.35, .75, d + .1 * warp));
    c = mix(c, vec3(.165, .125, .095), smoothstep(.95, 1.5, d));
    float layer = noise2(vec2(q.x * 1.5 + 4., d * 26.));
    c *= .74 + .30 * layer * smoothstep(.1, .5, d) + .55 * grain;
    c *= .90 + .22 * fine;
    vec2 g = vec2(fbm2(q * 60. + vec2(.05, 0), 3) - fbm2(q * 60. - vec2(.05, 0), 3),
                  fbm2(q * 60. + vec2(0, .05), 3) - fbm2(q * 60. - vec2(0, .05), 3));
    c *= 1. + 1.1 * (g.x * 1.2 + g.y); // small lumps in the light from the upper left
    for (int k = 0; k < 3; ++k) { // large, middle and small stones
        float size = k == 0 ? 7. : k == 1 ? 17. : 44., many = (k == 0 ? .20 : k == 1 ? .24 : .26) * smoothstep(-.02, .5, d);
        vec2 p = q * size + float(k) * 13.1;
        vec3 s = stones(p, many);
        // a soft shadow under the stone, then the stone
        vec3 u = stones(p - vec2(-.05, .09), many);
        c *= 1. - .5 * smoothstep(-.25, .4, u.z) * step(s.z, 0.);
        if (s.z > 0.) {
            float e = .02;
            vec2 n = vec2(stones(p + vec2(e, 0), many).x - s.x, stones(p + vec2(0, e), many).x - s.x) / e;
            vec3 N = normalize(vec3(-n.x * .5, n.y * .5, 1.));
            vec3 tone = mix(vec3(.20, .18, .165), vec3(.36, .29, .215), s.y) * (.7 + .6 * fbm2(p * 7., 4));
            if (fract(s.y * 7.) > .8) tone = vec3(.42, .39, .35) * (.8 + .4 * noise2(p * vec2(3., 22.)));
            float l = max(dot(N, SUN), 0.);
            c = mix(c, tone * (.28 + 1.05 * l), smoothstep(0., .12, s.z));
        }
    }
    return c * mix(1., .8, wet);
}

vec3 paper(vec2 q) { // old paper with fibres, and the soft colour of the period
    vec3 tint = vec3(.64, .50, .33);
    for (int i = 0; i < uBands; ++i) {
        float w = smoothstep(-.03, .03, q.y - uBand[i].x + .012 * (noise2(q * 9.) - .5));
        tint = mix(tint, mix(vec3(.64, .50, .33), uBand[i].yzw, .15), w);
    }
    float stain = fbm2(q * 2.2, 5), fibre = noise2(vec2(q.x * 260., q.y * 60. + 40. * noise2(q * 7.)));
    vec3 c = tint * (.90 + .22 * stain) * (.965 + .07 * fibre);
    c *= 1. - .10 * smoothstep(.62, .75, fbm2(q * 5.3 + 7., 4));
    float side = abs(q.x);
    return c * (1. - .22 * smoothstep(.42, .95, side));
}

// The wide, faint arrow: 1 inside, with a soft edge
float arrow(vec2 q, out float inside) {
    float wave = .012 * sin(q.y * 2.3) + .008 * sin(q.y * 5.1 + 1.);
    float w = uArrow.z, head = uArrow.y - .32, x = abs(q.x - wave);
    float reach = q.y < head ? w : max(w * 1.9 * (uArrow.y - q.y) / .32, 0.);
    inside = (reach - x) / w;
    return smoothstep(-.012, .012, reach - x) * step(q.y, uArrow.y);
}

vec3 clouds(vec3 c, vec2 at, float t) { // white clouds of fair weather on the blue sky
    float y = .285 - at.y;
    if (y < .004) return c;
    vec2 p = vec2(at.x * 1.5, 1.) / (y + .075) * .46 + vec2(t * .006, 0.);
    p.y *= 1.5;
    float d = fbm2(p, 6) + .10 * fbm2(p * 5., 3), cover = smoothstep(.53, .68, d);
    // The same field a little nearer to the sun: where it is thicker, this side is in the shadow.
    float to = fbm2(p + vec2(-.16, .22), 5) + .05;
    float lit = clamp(.62 + 2.6 * (d - to), 0., 1.);
    vec3 w = mix(vec3(.50, .58, .70), vec3(1.35, 1.30, 1.20), lit);
    return mix(c, w, cover * smoothstep(.004, .06, y) * .93);
}

void main() {
    vec2 p = vec2(gl_FragCoord.x, uRes.y - gl_FragCoord.y);
    float time = uRes.w * uCalm;
    vec2 at = (p - uTop.xy) / uTop.z;                          // in units of the landscape
    vec2 q = vec2(p.x - uTop.x, p.y - uTop.w) / uColumn;       // in columns
    vec3 c;
    float px = 1. / uTop.z;
    vec3 g = land(at.x);
    float deep = smoothstep(g.y, g.y + .002, at.y + .0022 * (noise2(vec2(at.x * 260., 1.)) - .5));     // below the front edge of the land
    if (p.y > uTop.w || at.y > g.y - .004) {
        float fade = smoothstep(uSoil.x, uSoil.y, q.y + .10 * (fbm2(q * 3.1, 4) - .5));
        c = fade < .999 ? soil(q, step(uGround[uGrounds - 1].x, 0.)) : vec3(0);
        if (fade > .001) c = mix(c, paper(q), fade);
        float in_, a = arrow(q, in_) * uArrow.w * smoothstep(uArrow.x, uArrow.x + 1.1, q.y);
        if (a > 0.) {
            // wide bands that point down and move slowly
            float v = fract((q.y - abs(q.x) * .55) * 1.25 - time * .012), band = smoothstep(.0, .5, v) * smoothstep(1., .62, v);
            float edge = smoothstep(.10, .0, in_);
            float strand = noise2(vec2(q.x * 46. + 2. * sin(q.y * 1.7), q.y * 1.1));
            c *= 1. - a * (.10 + .13 * band + .12 * edge + .08 * strand);
        }
    } else
        c = vec3(0);
    if (p.y <= uTop.w && deep < 1.) {
        vec3 front;
        // The grass stands a little higher than the edge of the land, blade by blade.
        float blade = 0.;
        if (g.z > -.5) {
            float wind = .0016 * sin(at.x * 60. + time * 1.1) * uCalm;
            for (int k = 0; k < 2; ++k) {
                float f = k == 0 ? 620. : 950., b = (at.x + wind * (g.x - at.y + .01) * 90.) * f + float(k) * 7.7;
                blade = max(blade, hash21(vec2(floor(b), k)) * (1. - abs(fract(b) * 2. - 1.)) * (.0062 - .002 * float(k)));
            }
            blade *= smoothstep(1.2, .2, abs(g.z)) * smoothstep(-.3, .0, g.z);
        }
        float sea = step(uSea + .0012 * sin(at.x * 90. + time * 1.3) + .0008 * sin(at.x * 210. - time * 2.), at.y) *
                    smoothstep(uSea - .004, uSea + .010, g.x); // the water becomes shallow at the beach
        if (at.y > g.x - blade) {
            // ---- the land in front, seen from a low place: detail is flat and wide at the back, and larger in front
            float s = clamp((at.y - g.x) / max(g.y - g.x, .001), 0., 1.), z = 1. / (.35 + s);
            vec2 m = vec2(at.x * z * 1.2, z * 1.4);
            float broad = fbm2(vec2(at.x * 16., at.y * 70.), 4), blades = noise2(vec2(at.x * 1500. * z * .6, at.y * 260.));
            vec3 grass = mix(vec3(.105, .190, .028), vec3(.270, .330, .070), broad) * (.62 + .75 * blades);
            grass *= .80 + .35 * s;
            vec2 fl = vec2(at.x, at.y * 2.2) * 150., fi = floor(fl); // flowers
            vec2 fr = hash22(fi);
            if (hash21(fi + 5.) > .90 && s > .05) {
                float r = length(fract(fl) - .25 - .5 * fr) - .10 - .07 * s;
                vec3 hue = fr.x < .4 ? vec3(.95, .93, .86) : fr.x < .7 ? vec3(.95, .70, .08) : fr.x < .87 ? vec3(.75, .10, .08)
                                                                                               : vec3(.34, .26, .78);
                grass = mix(grass, hue, smoothstep(.05, -.02, r) * smoothstep(.55, .3, abs(g.z)));
            }
            // Rock: steps of hard layers that fall to the right, with moss on the flat parts
            vec2 rp = vec2(at.x * 30. - at.y * 12., at.y * 52. - at.x * 17.);
            vec2 bend_ = vec2(fbm2(rp * .7, 4), fbm2(rp * .7 + 9., 4)) * 1.6;
            float e1 = fbm2(rp + bend_, 6), e2 = fbm2(rp + bend_ + vec2(-.05, -.16), 6), e3 = noise2(rp * vec2(14., 26.));
            vec3 rock = mix(vec3(.105, .092, .080), vec3(.285, .255, .215), smoothstep(.30, .68, e1)) * (.82 + .36 * e3);
            rock *= clamp(1. + 5.5 * (e1 - e2), .35, 1.7);
            rock = mix(rock, vec3(.100, .135, .032) * (.6 + .8 * e3), .75 * smoothstep(.50, .62, fbm2(at * vec2(26., 50.) + 31., 5)));
            vec3 sand = vec3(.62, .50, .33) * (.82 + .2 * fbm2(at * vec2(120., 340.), 4) + .12 * hash21(floor(at * 1400.)));
            front = mix(grass, rock, smoothstep(.30, .75, g.z + .7 * (fbm2(at * 17., 4) - .5)));
            front = mix(front, sand, smoothstep(.15, .65, -g.z + .35 * (fbm2(at * 26., 3) - .5)));
            // the shadow of the oak, with spots of light that go through the leaves
            vec2 sh = vec2((at.x - .045) / .150, (at.y - g.x - .028) / .030);
            float shade = smoothstep(1.15, .35, length(sh));
            float spots = smoothstep(.52, .70, fbm2(mat2(.8, .6, -.6, .8) * vec2(at.x * 110. + .3 * sin(time * .7), at.y * 300.), 3) * 1.12);
            front *= mix(1., .36 + .55 * spots, shade * .88);
            front *= SUN_COLOUR * .95;
            front = mix(front, vec3(.60, .70, .82), .05 * (1. - s));
        } else {
            vec2 uv = vec2(at.x / uWide.x * .5 + .5, 1. - at.y / uWide.y);
            vec4 far = texture(uLand, uv);
            front = far.rgb;
            if (far.a < 1.) {
                vec3 s = far.rgb;
                front = mix(clouds(s, at, time), s, clamp(far.a, 0., 1.));
            }
            if (far.a > 1.5) { // the sun on the small waves
                float w = noise2(vec2(at.x * 420. + time * .5, at.y * 2600. - time * .7)) * noise2(vec2(at.x * 300. - time * .4, at.y * 1900.));
                front += vec3(.9, .82, .6) * smoothstep(.52, .8, w) * .55;
            }
            front = mix(mix(vec3(.56, .70, .86), vec3(.20, .36, .66), smoothstep(.28, .0, at.y)), front, uSoil.z);
        }
        if (sea > 0.) {
            vec3 dry = front;
            // ---- the cut through the sea
            float d = (at.y - uSea) / .075;
            vec3 w = mix(vec3(.10, .40, .42), vec3(.008, .07, .15), 1. - exp(-d * 1.3));
            // light from above in soft beams
            float beam = fbm2(vec2(at.x * 26. + d * 2.2 + time * .05, time * .09), 3);
            w += vec3(.10, .26, .24) * smoothstep(.42, .75, beam) * exp(-d * 1.1);
            if (at.y > g.x) { // the sea floor behind the water
                float net = pow(1. - abs(2. * noise2(at * vec2(95., 190.) + vec2(time * .25, time * .1)) - 1.), 5.);
                front = front * mix(vec3(.50, .80, .78), vec3(.12, .34, .44), clamp(d * .7, 0., 1.)) + vec3(.06, .14, .12) * net;
                front = mix(front, w, clamp(.25 + d * .22, 0., .8));
            } else
                front = w;
            front = mix(front, vec3(.85, .96, 1.), .55 * smoothstep(.0022, .0004, at.y - uSea - .0010));
            front = mix(dry, front, sea);
        }
        c = mix(front, c, deep);
        // a dark line of roots under the grass
        c *= 1. - .30 * smoothstep(.005, .0, abs(at.y - g.y - .003)) * step(-.5, g.z);
    }
    o = vec4(max(c, 0.), 1.);
}
