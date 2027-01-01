// One oak leaf: round lobes on both sides of a middle vein.
#include "evo.glsl"
in vec2 vAt;
in vec3 vNormal;
flat in vec2 vRandom;
in float vShade;
out vec4 o;

void main() {
    float x = vAt.x, y = vAt.y, body = .78 * sqrt(max(1. - x * x, 0.)) * (.62 + .38 * (x * .5 + .5));
    float edge = body * (.80 + .20 * cos(x * 13.)) - abs(y);
    float k = max(fwidth(y), .001), a = clamp(edge / k + .5, 0., 1.);
    if (a < .02) discard;
    float r = fract(vRandom.x * 91.7);
    vec3 c = mix(vec3(.040, .098, .014), vec3(.120, .200, .028), r);
    c = mix(c, vec3(.26, .26, .05), smoothstep(.95, 1., r) * .7); // a few leaves turn yellow
    c *= 1. - .25 * smoothstep(.10, .0, abs(y));
    vec3 n = normalize(vNormal + .35 * vec3(fract(vRandom.x * 17.) - .5, fract(vRandom.x * 29.) - .5, 0.));
    float l = max(dot(n, SUN), 0.);
    // Light also goes through a leaf: the far side of a cluster is never black.
    c *= SUN_COLOUR * (l * l * 1.75 + .07) + SKY_COLOUR * (.35 + .25 * n.y);
    c *= mix(.20, 1.15, vShade);
    o = vec4(c, 1.) * a;
}
