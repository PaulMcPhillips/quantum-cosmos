#include "common.glsl"
in vec2 vUv;
out float o;
layout(binding = 0) uniform sampler2D uDepth;
uniform float uRadius;

vec3 pos(vec2 u) {
    float z = uExtra.x / max(textureLod(uDepth, u, 0.).r, 1e-12);
    vec2 n = u * 2. - 1.;
    return vec3(n.x * uRes.z * uRes.x / uRes.y, n.y * uRes.z, 1.) * z;
}

void main() { // Screen-space ambient occlusion: small gaps between objects get less light
    float d0 = texture(uDepth, vUv).r;
    if (d0 <= 0.) {
        o = 1.;
        return;
    }
    vec3 p = pos(vUv);
    vec2 t = 1. / uRes.xy;
    vec3 dx = pos(vUv + vec2(t.x, 0)) - p, dx2 = p - pos(vUv - vec2(t.x, 0)),
         dy = pos(vUv + vec2(0, t.y)) - p, dy2 = p - pos(vUv - vec2(0, t.y));
    if (abs(dx2.z) < abs(dx.z)) dx = dx2;
    if (abs(dy2.z) < abs(dy.z)) dy = dy2;
    vec3 n = normalize(cross(dy, dx));
    if (n.z > 0.) n = -n;
    float r = uRadius / (p.z * uRes.z) * .5, a = hash1(vec3(gl_FragCoord.xy, 1.)) * 6.283, s = 0.;
    r = min(r, .25);
    for (int i = 0; i < 20; ++i) {
        float q = (float(i) + .5) / 20., an = a + float(i) * 2.39996;
        vec2 u = vUv + vec2(cos(an) * uRes.y / uRes.x, sin(an)) * r * sqrt(q);
        if (textureLod(uDepth, u, 0.).r <= 0.) continue;
        vec3 v = pos(u) - p;
        float l = length(v);
        s += max(dot(n, v / max(l, 1e-6)) - .05, 0.) * smoothstep(uRadius * 1.5, 0., l);
    }
    o = clamp(1. - s / 20. * 2.6, 0., 1.);
}
