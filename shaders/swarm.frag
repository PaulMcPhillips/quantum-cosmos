// One rock in the light of the star. A small rock is only a point of light. A large one has an irregular shape.
#include "common.glsl"
flat in vec4 vLook;
flat in vec4 vRock;
flat in float vPixels;
out vec4 o;

void main() {
    vec2 c = (gl_PointCoord * 2. - 1.) * vec2(1, -1) * (vPixels + .5) / vPixels;
    float r2 = dot(c, c), large = smoothstep(2.5, 5., vPixels);
    if (r2 > 1.6) discard;
    // One pixel of soft edge, thus small rocks do not flicker when they move
    float a = clamp((1. - sqrt(r2)) * vPixels + .5, 0., 1.);
    vec3 col = vLook.rgb;
    if (large > 0.) {
        vec3 n = vec3(c, sqrt(max(1. - r2, 0.))), q = n * 1.6 + vRock.w;
        float shape = noise(q) * .75 + noise(q * 2.7) * .25; // bumps on the outline
        a = mix(a, clamp((1. - large * (.12 + .62 * shape) - r2) * vPixels * .7 + .5, 0., 1.), large);
        n = normalize(n + large * (vec3(noise(q * 2.3), noise(q * 2.3 + 9.), noise(q * 2.3 + 23.)) - .5) * 1.8);
        col *= mix(1., max(dot(n, vRock.xyz), 0.) * 1.9 * (.75 + .5 * noise(q * 5.)), large);
    }
    a *= vLook.a;
    if (a < .02) discard;
    o = vec4(col * a, a);
}
