// Real stars. The brightness follows from the absolute magnitude and the distance.
#include "common.glsl"
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aVel;
layout(location = 2) in vec2 aMag; // pc, pc/year, (absolute magnitude, B-V)
uniform vec3 uEye;
uniform float uYears, uBright, uFade;
out vec3 vCol;

void main() {
    vec3 p = aPos + aVel * uYears - uEye;
    float d = max(length(p), 1e-7), m = aMag.x + 5. * log2(d) / 3.321928 - 5.,
          f = pow(10., -.4 * m) * uBright; // Pogson's law
    float T = 4600. * (1. / (.92 * aMag.y + 1.7) + 1. / (.92 * aMag.y + .62));
    vec3 c = mix(vec3(1), blackbody(T), .85);
    vec4 q = uViewProj * vec4(p / d, 1.);
    q.z = 0.;
    gl_Position = q;
    float scale = uRes.y / 1080., size = clamp(2.6 + 1.1 * pow(f, .33), 2.6, 15.) * scale;
    gl_PointSize = max(size, 1.6);
    float e = f * 5.5 / max(size * size / (scale * scale) * .25, .6);
    vCol = c * min(e, 30.) * uFade;
    if (e * uFade < .002) gl_Position = vec4(2, 2, 2, 1);
}
