#include "common.glsl"
#include "light.glsl"
uniform int uBlend;
flat in vec4 vPos;
flat in vec4 vCol;
flat in vec2 vMat;
in vec3 vP;
out vec4 o;

void main() {
    vec3 d = normalize(vP);
    float b = dot(d, vPos.xyz);
    vec3 q = vPos.xyz - d * b;
    float h = vPos.w * vPos.w - dot(q, q);
    if (h < 0.) discard;
    float t = b - sqrt(h);
    if (t < 0.) discard;
    vec3 p = d * t, n = normalize(p - vPos.xyz);
    float rim = pow(1. - max(dot(n, -d), 0.), 3.);
    vec3 c = shade(n, -d, vCol.rgb, vMat.y, mix(.32, .22, vMat.y));
    c += vCol.rgb * vMat.x * (1. + rim);
    float a = uBlend == 1 ? mix(vCol.a, 1., rim * .8) : 1.;
    o = vec4(c * a, a);
    gl_FragDepth = depthOf(p);
}
