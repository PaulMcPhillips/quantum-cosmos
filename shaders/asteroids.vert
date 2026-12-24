// 17 000 real asteroids. The shader solves Kepler's equation for each of them in each frame. If the player makes
// the gravity weaker, an asteroid can leave the Sun: its orbit is then a hyperbola with a < 0 and e > 1.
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
    if (aP.w > 0.) M -= 6.2831853 * round(M / 6.2831853); // only an ellipse has a period
    // Newton's method finds the angle E. Its start value must not be smaller than the result, else the first step
    // is too large when e is near to 1. Two limits are always correct: |M / (1 - e)| and the cube root of 6 |M|.
    float m = abs(M), near = min(m / max(abs(1. - e), 1e-9), pow(6. * m, 1. / 3.) * 1.1), E, up;
    vec3 p;
    if (aP.w > 0.) { // M = E - e sin(E)
        E = min(near, m + e);
        for (int i = 0; i < 6; ++i) E -= (E - e * sin(E) - m) / max(1. - e * cos(E), 1e-6);
        E *= sign(M);
        p = aP.w * ((cos(E) - e) * aP.xyz + sqrt(max(1. - e * e, 0.)) * sin(E) * aQ.xyz);
    } else { // M = e sinh(E) - E
        E = near < 2.2 ? near : asinh(m / (e - .5));
        for (int i = 0; i < 6; ++i) E -= (e * sinh(E) - E - m) / max(e * cosh(E) - 1., 1e-6);
        E *= sign(M);
        p = aP.w * ((cosh(E) - e) * aP.xyz - sqrt(max(e * e - 1., 0.)) * sinh(E) * aQ.xyz);
    }
    p += uSunRel;
    vec4 q = uViewProj * vec4(p, 1.);
    q.z = min(q.z, q.w);
    gl_Position = q;
    float s = clamp((13.5 - aM.z) * .28 + .9, 1., 4.) * uSize * uRes.y / 1080.;
    gl_PointSize = max(s, 1.3);
    vec3 c[4] = vec3[](vec3(.62, .55, .46), vec3(.95, .42, .3), vec3(.4, .72, .5), vec3(.45, .6, .95));
    vCol = c[int(aM.w)] * uBright * clamp(s * .5, .4, 1.3);
}
