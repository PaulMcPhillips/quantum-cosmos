#include "common.glsl"
layout(binding = 0) uniform sampler2D uPsi;
layout(binding = 1) uniform sampler2D uPot;
uniform float uL, uGain, uPotGain;
uniform int uWhat;
in vec3 vP;
in vec2 vUv;
in float vH;
out vec4 o;

void main() {
    vec3 n = normalize(cross(dFdx(vP), dFdy(vP)));
    if (dot(n, vP) > 0.) n = -n;
    vec3 d = normalize(vP), L = normalize(vec3(.4, .3, .9));
    float df = max(dot(n, L), 0.), sp = pow(max(dot(reflect(d, n), L), 0.), 50.),
          fr = pow(1. - max(dot(n, -d), 0.), 4.);
    if (uWhat == 1) {
        float a = clamp(abs(vH) * .25, 0., .55);
        vec3 c = vH < 0. ? vec3(.2, .9, .5) : vec3(.75, .82, 1.);
        o = vec4(c * (.25 + .5 * df + fr) * a + sp * a, a);
        return;
    }
    vec2 p = texture(uPsi, vUv).rg;
    float r = dot(p, p) * uGain, v = clamp(r * .55, 0., 1.);
    vec3 c = hsv(atan(p.y, p.x) / 6.2831853 + .5, .8, 1.);
    c = mix(vec3(.012, .016, .03), c, smoothstep(.004, .25, v));
    vec2 g = abs(fract(vUv * 16.) - .5);
    float grid = smoothstep(.49, .5, max(g.x, g.y));
    o = vec4(c * (.35 + .8 * df) + sp * .3 * v + fr * vec3(.1, .15, .3) + grid * vec3(.05, .08, .14) +
                 c * v * .5,
             1.);
}
