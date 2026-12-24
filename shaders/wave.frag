// The colour of the wave (the phase of psi) and of the potential (glass with height lines).
#include "common.glsl"
#include "wave.glsl"
in vec3 vP;
in vec2 vUv;
in float vH;
out vec4 o;

// The direction that is perpendicular to the surface. It comes from the heights at four near places, thus the
// light is smooth and the triangles are not visible.
vec3 normal() {
    const float e = 1. / 256.;
    return normalize(vec3(height(vUv - vec2(e, 0.)) - height(vUv + vec2(e, 0.)),
                          height(vUv - vec2(0., e)) - height(vUv + vec2(0., e)), 2. * e * uL));
}

void main() {
    vec3 n = normal(), d = normalize(vP), L = normalize(vec3(.4, .3, .9));
    if (dot(n, d) > 0.) n = -n; // the camera can be below the surface
    float df = max(dot(n, L), 0.), sp = pow(max(dot(reflect(d, n), L), 0.), 50.),
          fr = pow(1. - max(dot(n, -d), 0.), 4.); // glass reflects more at a flat angle (Fresnel)
    if (uWhat == 1) {
        // Two height lines for each unit. fwidth() is the change from pixel to pixel, thus all lines have the
        // same width on the screen. A flat roof gets no line.
        float k = vH * 2., w = fwidth(k),
              line = (1. - smoothstep(.5, 1.5, abs(fract(k - .5) - .5) / max(w, 1e-5))) *
                     smoothstep(.001, .01, w) * (1. - smoothstep(.3, .6, w));
        float there = smoothstep(.02, .5, abs(vH)); // no glass where the potential is zero
        vec3 c = vH < 0. ? vec3(.2, .9, .5) : vec3(.62, .74, 1.);
        float a = there * clamp(.12 + .4 * fr + .3 * line, 0., .8);
        o = vec4(there * (c * (.012 + .035 * df + .16 * fr + .22 * line) + sp * .12), a);
        return;
    }
    vec2 p = texture(uPsi, vUv).rg;
    float r = dot(p, p) * uGain, v = clamp(r * .55, 0., 1.);
    vec3 c = hsv(atan(p.y, p.x) / 6.2831853 + .5, .8, 1.); // the colour is the phase angle
    c = mix(vec3(.012, .016, .03), c, smoothstep(.004, .25, v));
    vec2 g = abs(fract(vUv * 16.) - .5);
    float grid = smoothstep(.49, .5, max(g.x, g.y));
    o = vec4(c * (.35 + .8 * df) + sp * .3 * v + fr * vec3(.1, .15, .3) + grid * vec3(.05, .08, .14) +
                 c * v * .5,
             1.);
}
