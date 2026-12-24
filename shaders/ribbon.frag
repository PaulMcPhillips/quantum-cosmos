#include "common.glsl"
#include "light.glsl"
in vec3 vP, vN;
in vec4 vCol;
out vec4 o;

void main() {
    vec3 v = -normalize(vP), n = normalize(vN);
    if (dot(n, v) < 0.) n = -n;
    float rim = pow(1. - max(dot(n, v), 0.), 3.);
    o = vec4(shade(n, v, vCol.rgb, 0., .36) + vCol.rgb * vCol.a * (1. + rim), 1.);
}
