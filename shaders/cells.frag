#include "common.glsl"
#include "light.glsl"
struct Cell {
    vec4 pos, colour, nucleus;
    uint first, count;
    float glow, flat_;
};
layout(std430, binding = 1) readonly buffer CellList { Cell cell[]; };
layout(std430, binding = 2) readonly buffer WallList { vec4 wall[]; };
layout(binding = 1) uniform sampler2DShadow uShadow;
uniform mat3 uLampAxes;
uniform vec4 uLampBox;
uniform float uShade, uClear;
flat in int vCell;
flat in vec3 vMid;
in vec3 vP;
out vec4 o;
// The square is in front of the cell. This promise lets the graphics card skip pixels behind other cells.
layout(depth_less) out float gl_FragDepth;

float lampLight(vec3 p, vec3 n) { // 1: light, 0: shadow. The mean of 10 tests gives a soft edge
    if (uShade <= 0.) return 1.;
    vec3 s = uLampAxes * (p + n * .012 / uLampBox.w);
    vec3 q = vec3((s.xy - uLampBox.xy) * uLampBox.w * .5 + .5, .5 + (s.z - uLampBox.z) * uLampBox.w * .25);
    if (any(lessThan(q.xy, vec2(0))) || any(greaterThan(q.xy, vec2(1)))) return 1.;
    float a = hash1(vec3(gl_FragCoord.xy, 3.)) * 6.283, sum = 0.;
    for (int i = 0; i < 10; ++i) {
        float r = sqrt((float(i) + .5) / 10.) * .006, w = a + float(i) * 2.39996;
        sum += texture(uShadow, vec3(q.xy + r * vec2(cos(w), sin(w)), q.z + .002));
    }
    return mix(1., sum / 10., uShade);
}

void main() {
    Cell c = cell[vCell];
    vec3 d = normalize(vP);
    float r = c.pos.w, b = dot(d, vMid);
    vec3 q = vMid - d * b;
    float h = r * r - dot(q, q);
    if (h < 0.) discard;
    // The part of the ray inside of the ball. Each wall makes it shorter.
    float t0 = b - sqrt(h), t1 = b + sqrt(h);
    for (uint i = c.first; i < c.first + c.count; ++i) {
        float a = dot(d, wall[i].xyz), k = wall[i].w + dot(vMid, wall[i].xyz);
        if (abs(a) < 1e-6) {
            if (k < 0.) discard;
            continue;
        }
        float t = k / a;
        if (a > 0.)
            t1 = min(t1, t);
        else
            t0 = max(t0, t);
    }
    if (t0 > t1 || t0 < 0.) discard;
    vec3 p = d * t0, x = p - vMid;
    // The normal is a soft mean of all surfaces that are near. Thus the edges between them look round.
    float s = r * .055, l = length(x), first = exp((l - r) / s), second = 0.;
    vec3 n = x / l * first;
    float top = first;
    for (uint i = c.first; i < c.first + c.count; ++i) {
        float e = exp((dot(x, wall[i].xyz) - wall[i].w) / s);
        n += wall[i].xyz * e;
        if (e > top) {
            second = top;
            top = e;
        } else
            second = max(second, e);
    }
    n = normalize(n);
    float edge = second / top; // 1 on the line where two surfaces meet
    vec3 v = -d;
    float nv = max(dot(n, v), 0.);
    // Small folds of the membrane
    float grain = noise(x / r * 9. + float(vCell) * 7.) * .6 + noise(x / r * 23. + float(vCell)) * .4;
    vec3 base = c.colour.rgb * (.86 + .28 * grain) * mix(1., .55, edge * edge * .8);
    // The nucleus: the light goes through the cell body, which hides a part of it.
    if (c.nucleus.w > 0.) {
        float R = c.nucleus.w * r, g = R * R - dot(q, q);
        if (g > 0.) {
            float tn = b - sqrt(g), deep = max(tn - t0, 0.) / r;
            vec3 m = normalize(d * max(tn, t0) - vMid);
            float see = mix(exp(-deep * 1.3) * .85, 1., uClear) * c.colour.a;
            vec3 dark = c.nucleus.rgb * (.55 + .6 * max(dot(m, v), 0.)) * (.8 + .4 * noise(m * 6. + float(vCell)));
            base = mix(base, dark, see);
        }
    }
    float light = lampLight(p, n);
    vec3 lamp = normalize(uRight.xyz * .5 + uUp.xyz * .8 - uFwd.xyz * .6);
    vec3 back = normalize(-uRight.xyz * .9 - uUp.xyz * .2 - uFwd.xyz * .2);
    float nl = dot(n, lamp), rough = mix(.30, .7, c.flat_);
    // Light enters a cell and comes out at a different place. Thus the shadow side is not black.
    float soft = max((nl + .45) / 1.45, 0.);
    vec3 half_ = normalize(lamp + v);
    float shine = pow(max(dot(n, half_), 0.), mix(90., 12., rough)) * mix(1.1, .15, rough);
    vec3 col = base * (vec3(1.75, 1.66, 1.52) * mix(soft * soft, max(nl, 0.), .55) * light + vec3(.07, .09, .14) * (.6 + .4 * n.z) +
                       vec3(.12, .2, .38) * max(dot(n, back), 0.));
    col += vec3(1., .97, .92) * shine * light;
    col += mix(base, vec3(.5, .65, .9), .4) * pow(1. - nv, 3.) * .42 * (1. - .6 * c.flat_);
    col += c.colour.rgb * c.glow * (.5 + pow(1. - nv, 2.) * 1.5);
    o = vec4(col, 1.);
    gl_FragDepth = depthOf(p);
}
