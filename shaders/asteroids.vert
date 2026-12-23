// 17 000 real asteroids. The shader solves Kepler's equation for each of them in each frame.
#include "common.glsl"
layout(location = 0) in vec4 aP;
layout(location = 1) in vec4 aQ;
layout(location =
           2) in vec4 aM; // p axis + a; q axis + e; mean anomaly at the base time, rate (rad/day), H, class
uniform vec3 uSunRel;
uniform float uDays, uSize, uBright;
out vec3 vCol;

void main() {
    float e = aQ.w, M = aM.x + aM.y * uDays;
    M -= 6.2831853 * round(M / 6.2831853);
    float E = M + e * sin(M);
    for (int i = 0; i < 5; ++i) E -= (E - e * sin(E) - M) / (1. - e * cos(E));
    vec3 p = uSunRel + aP.w * ((cos(E) - e) * aP.xyz + sqrt(1. - e * e) * sin(E) * aQ.xyz);
    vec4 q = uViewProj * vec4(p, 1.);
    q.z = min(q.z, q.w);
    gl_Position = q;
    float s = clamp((13.5 - aM.z) * .28 + .9, 1., 4.) * uSize * uRes.y / 1080.;
    gl_PointSize = max(s, 1.3);
    vec3 c[4] = vec3[](vec3(.62, .55, .46), vec3(.95, .42, .3), vec3(.4, .72, .5), vec3(.45, .6, .95));
    vCol = c[int(aM.w)] * uBright * clamp(s * .5, .4, 1.3);
}
