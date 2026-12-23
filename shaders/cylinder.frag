#include "common.glsl"
#include "light.glsl"
flat in vec4 vA, vB, vCa, vCb;
in vec3 vP;
out vec4 o;

void main() { // exact intersection of the ray and the cylinder
    vec3 d = normalize(vP), ax = vB.xyz - vA.xyz;
    float L = length(ax);
    ax /= L;
    vec3 dp = d - ax * dot(d, ax), ap = -vA.xyz - ax * dot(-vA.xyz, ax);
    float a = dot(dp, dp), b = dot(dp, ap), c = dot(ap, ap) - vA.w * vA.w, h = b * b - a * c;
    if (h < 0.) discard;
    float t = (-b - sqrt(h)) / a;
    vec3 p = d * t;
    float s = dot(p - vA.xyz, ax);
    if (t < 0. || s < 0. || s > L) discard;
    vec3 n = normalize(p - vA.xyz - ax * s);
    vec4 col = s < L * .5 ? vCa : vCb;
    if (col.a < .999 && hash1(vec3(gl_FragCoord.xy, 7.)) > col.a) discard;
    o = vec4(shade(n, -d, col.rgb, 0., .4) + col.rgb * vB.w, 1.);
    gl_FragDepth = depthOf(p);
}
