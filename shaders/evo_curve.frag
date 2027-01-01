// The surface of a curve. Kind 0: a soft line. Kind 1: bark. Kind 2: a line with light that runs along it. Kind 3: a
// line with gaps, for a place in the tree that is not certain. Kind 4: a soft spot, for shadows and behind words.
#include "evo.glsl"
in vec2 vAt;
in vec4 vColour;
flat in vec2 vKind;
in float vWide;
in vec2 vNormal;
in float vEnd;
out vec4 o;

void main() {
    float x = vAt.y, a = clamp((1. - abs(x)) * max(vWide, .5) + .5, 0., 1.) * min(vWide * 1.6, 1.);
    vec3 c = vColour.rgb;
    if (vKind.x > .5 && vKind.x < 1.5) {
        // Bark: deep lines along the branch. The light comes from the upper left.
        float w = max(vWide, 1.);
        vec2 q = vec2(vAt.x / (w * 2.6 + 6.), x * 2.4 + vKind.y * 9.);
        float ridge = abs(fbm2(q * vec2(1.3, 3.2), vWide > 7. ? 4 : 2) * 2. - .95), knot = fbm2(q * .9 + 4., 3);
        float round_ = clamp(x, -1., 1.);
        vec3 n = normalize(vec3(vNormal * (round_ + .5 * (ridge - .3)), sqrt(max(1. - round_ * round_, .05))));
        float l = max(dot(n, SUN), 0.);
        c *= mix(.45, 1.25, smoothstep(.02, .38, ridge)) * (.75 + .5 * knot);
        c *= SUN_COLOUR * l * 1.05 + SKY_COLOUR * .42;
    } else {
        c *= 1. - .25 * x * x;
        if (vKind.x > 3.5)
            c = vColour.rgb;
        else if (vKind.x > 2.5)
            a *= smoothstep(.45, .55, abs(fract(vAt.x / max(vWide * 9., 9.)) * 2. - 1.));
        else if (vKind.x > 1.5) c += c * 1.6 * pow(max(0., sin(vAt.x * .035 - uRes.w * 3.)), 12.);
    }
    if (vKind.x > 3.5) a = smoothstep(1., .25, abs(x)) * smoothstep(0., .18, vEnd) * smoothstep(1., .82, vEnd);
    a *= vColour.a;
    o = vec4(c * a, a);
}
