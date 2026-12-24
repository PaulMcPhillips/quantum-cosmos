#include "common.glsl"
flat in vec4 vBall;
flat in vec3 vColour;
flat in float vGlow;
layout(depth_less) out float gl_FragDepth;
out vec4 o;
layout(binding = 1) uniform sampler2DShadow uShadow;
uniform mat3 uLampAxes;
uniform vec4 uLampBox;
uniform vec4 uFog;  // colour, and the density for 1 nm
uniform float uFogStart, uPixels, uShade;

float lampLight(vec3 p, vec3 n) { // 1: light, 0: shadow. The mean of 12 tests gives a soft edge
    if (uShade <= 0.) return 1.;
    p += n * .12 / (uLampBox.w * 100.);
    vec3 s = uLampAxes * p;
    vec3 q = vec3((s.xy - uLampBox.xy) * uLampBox.w * .5 + .5, .5 + (s.z - uLampBox.z) * uLampBox.w * .25);
    if (any(lessThan(q.xy, vec2(0))) || any(greaterThan(q.xy, vec2(1)))) return 1.;
    float a = hash1(vec3(gl_FragCoord.xy, 3.)) * 6.283, sum = 0.;
    for (int i = 0; i < 12; ++i) {
        float r = sqrt((float(i) + .5) / 12.) * .0035, w = a + float(i) * 2.39996;
        sum += texture(uShadow, vec3(q.xy + r * vec2(cos(w), sin(w)), q.z + .0012));
    }
    return mix(1., sum / 12., uShade);
}

void main() {
    vec3 d = pixelRay(gl_FragCoord.xy / uRes.xy * 2. - 1.);
    float b = dot(d, vBall.xyz);
    vec3 q = vBall.xyz - d * b;
    float h = vBall.w * vBall.w - dot(q, q);
    // Balls smaller than 1.5 pixels: a pixel can miss them. Then the ball would come and go while it moves.
    bool tiny = vBall.w * uPixels < 1.3 * b;
    if (h < 0. && !tiny) discard;
    float t = b - sqrt(max(h, 0.));
    vec3 p = d * t, n = tiny ? normalize(mix(-d, normalize(p - vBall.xyz + 1e-5), .5)) : normalize(p - vBall.xyz);
    // One strong lamp from above, a weak blue light from the other side, and light from all directions.
    vec3 v = -d, lamp = normalize(uRight.xyz * .55 + uUp.xyz * .8 - uFwd.xyz * .55),
         back = normalize(-uRight.xyz * .8 - uUp.xyz * .3 + uFwd.xyz * .1);
    float s = lampLight(p, n), nl = max(dot(n, lamp), 0.), nv = max(dot(n, v), 0.);
    vec3 half_ = normalize(lamp + v);
    float shine = pow(max(dot(n, half_), 0.), 48.) * .55, rim = pow(1. - nv, 3.);
    // Light that enters a soft object comes out near the edge of the shadow ("subsurface scattering").
    float soft = max((dot(n, lamp) + .35) / 1.35, 0.);
    vec3 c = vColour * (vec3(1.35, 1.28, 1.18) * mix(soft * soft, nl, .5) * s * 1.5 + vec3(.13, .15, .2) * (.65 + .35 * n.z) +
                        vec3(.12, .2, .42) * max(dot(n, back), 0.));
    c += vec3(1., .97, .9) * shine * s * .5 + vec3(.05, .08, .14) * rim;
    c += vColour * vGlow * (1. + 2. * rim) + vec3(1., .85, .4) * vGlow * rim;
    float f = 1. - exp(-max(t - uFogStart, 0.) * uFog.w);
    o = vec4(mix(c, uFog.rgb, f), 1.);
    gl_FragDepth = depthOf(p);
}
