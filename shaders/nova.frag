// The gas of an exploded star: a shell with bright threads that grows. Unit: its present radius.
#include "common.glsl"
in vec3 vP;
out vec4 o;
uniform vec3 uCentre;
uniform float uUnit, uSeed, uYoung, uBright; // uYoung: 1 = hot and dense, 0 = thin and cold
layout(binding = 1) uniform sampler2D uDepths;

float threads(vec3 p) { // thin bright lines, where the gas of the star pushes into the gas before it
    float a = .5, s = 0.;
    for (int i = 0; i < 5; ++i) {
        float r = 1. - abs(noise(p) * 2. - 1.);
        s += a * r * r;
        p = p * 2.1 + 9.7;
        a *= .55;
    }
    return s;
}

void main() {
    const float edge = 1.15;
    vec3 d = normalize(vP), ro = -uCentre;
    float b = dot(ro, d), h = edge * edge - dot(ro - d * b, ro - d * b);
    if (h <= 0.) discard;
    float t = max(-b - sqrt(h), 0.), end = -b + sqrt(h);
    float z = texelFetch(uDepths, ivec2(gl_FragCoord.xy), 0).r; // planets inside of the gas hide a part of it
    if (z > 0.) end = min(end, uExtra.x / z / dot(d, uFwd.xyz) / uUnit);
    if (end <= t) discard;
    const int N = 44;
    float ds = (end - t) / float(N), pass = 1.;
    vec3 col = vec3(0);
    t += ds * hash1(vec3(gl_FragCoord.xy, uRes.w)); // a random start hides the steps
    for (int i = 0; i < N && pass > .01; ++i, t += ds) {
        vec3 p = ro + d * t;
        float r = length(p);
        if (r > edge) continue;
        vec3 n = p / max(r, 1e-4);
        float f = fbm(n * 3.1 + uSeed, 4), w = threads(p * 4.2 + uSeed);
        float shell = exp(-pow((r - .70 - .34 * f) / .085, 2.)), core = smoothstep(.95, .1, r);
        float den = shell * (.02 + 5. * pow(w, 5.)) + core * (.012 + .8 * pow(w, 6.)) + uYoung * smoothstep(1.02, .85, r) * 9.;
        // Hydrogen shines red, oxygen shines blue-green. Young gas is white because it is hot.
        vec3 c = mix(vec3(.25, .75, .85), vec3(1., .22, .16), smoothstep(.62, .92, r + (w - .5) * .3));
        c = mix(c, vec3(1., .82, .62), clamp(uYoung * 1.6, 0., 1.));
        c = mix(c, vec3(.9, .95, 1.1) * 2., smoothstep(.5, 1., uYoung));
        col += pass * c * den * ds * uBright;
        pass *= exp(-den * ds * (.25 + 3. * uYoung));
    }
    o = vec4(col, (1. - pass) * smoothstep(0., .4, uYoung + .15));
}
