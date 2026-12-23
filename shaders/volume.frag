// An electron cloud. |psi|^2 is the probability density; the colour is the phase of psi.
#include "common.glsl"
in vec2 vUv;
out vec4 o;
layout(binding = 0) uniform sampler3D uPsi;
layout(binding = 1) uniform sampler1D uShells;
layout(binding = 2) uniform sampler2D uDepth;
uniform vec3 uEye;
uniform float uBox, uGain, uPhase1, uPhase2, uTwist, uIso;
uniform vec2 uMix;
uniform int uMode, uCut, uPhaseColour; // mode 0: orbitals, 1: all shells of an atom

vec2 cis(float a) { return vec2(cos(a), sin(a)); }

vec2 mul(vec2 a, vec2 b) { return vec2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); }

vec2 psiAt(vec3 p) {
    float c = cos(uTwist), s = sin(uTwist);
    p.xy = mat2(c, -s, s, c) * p.xy;
    vec4 v = textureLod(uPsi, p / (2. * uBox) + .5, 0.);
    return uMix.x * mul(v.xy, cis(uPhase1)) + uMix.y * mul(v.zw, cis(uPhase2));
}

float dens(vec3 p) {
    vec2 v = psiAt(p);
    return dot(v, v);
}

void main() {
    vec3 rd = pixelRay(vUv * 2. - 1.), ro = uEye, inv = 1. / rd, a = (-uBox - ro) * inv,
         b = (uBox - ro) * inv, mn = min(a, b), mx = max(a, b);
    float t0 = max(max(mn.x, mn.y), max(mn.z, 0.)), t1 = min(mx.x, min(mx.y, mx.z));
    if (t1 <= t0) discard;
    float zd = texture(uDepth, vUv).r;
    if (zd > 0.) t1 = min(t1, uExtra.x / zd / dot(rd, uFwd.xyz));
    const int N = 190;
    float ds = 2. * uBox * 1.75 / float(N), t = t0 + ds * hash1(vec3(gl_FragCoord.xy, 9.));
    vec3 col = vec3(0);
    float T = 1.;
    vec3 L = normalize(uUp.xyz * .8 + uRight.xyz * .5 - uFwd.xyz * .3);
    for (int i = 0; i < N && t < t1 && T > .01; ++i, t += ds) {
        vec3 p = ro + rd * t;
        if (uCut == 1 && p.x > 0. && p.y > 0.) continue;
        vec3 c;
        float d;
        if (uMode == 1) {
            float r = length(p) / uBox;
            if (r > 1.) continue;
            vec4 s = texture(uShells, r);
            d = s.a;
            c = s.rgb;
        } else {
            vec2 v = psiAt(p);
            d = dot(v, v);
            c = uPhaseColour == 1 ? hsv(atan(v.y, v.x) / 6.2831853 + .55, .72, 1.)
                                  : mix(vec3(.1, .35, 1.), vec3(.6, .95, 1.), clamp(d * uGain, 0., 1.));
        }
        float x = d * uGain, al;
        if (uIso > 0. && uMode == 0) {
            al = smoothstep(uIso * .85, uIso, x) * 9.;
            if (al > 0.) {
                float e = uBox * .012;
                vec3 n = -normalize(vec3(dens(p + vec3(e, 0, 0)) - dens(p - vec3(e, 0, 0)),
                                         dens(p + vec3(0, e, 0)) - dens(p - vec3(0, e, 0)),
                                         dens(p + vec3(0, 0, e)) - dens(p - vec3(0, 0, e))) +
                                    1e-12);
                c *= .25 + .9 * max(dot(n, L), 0.);
                c += pow(max(dot(reflect(rd, n), L), 0.), 40.) * .8 + pow(1. - abs(dot(n, rd)), 3.) * .3;
            }
        } else {
            al = x / (1. + x * .25) * 1.3;
            c *= 1.1 + .8 * min(x, 2.);
        }
        float s = exp(-al * ds / uBox * 7.);
        col += T * c * .5 * (1. - s);
        T *= s;
    }
    o = vec4(col, 1. - T);
}
