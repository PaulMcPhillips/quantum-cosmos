#include "common.glsl"
layout(location = 0) in vec4 aA;
layout(location = 1) in vec4 aB;
layout(location = 2) in vec4 aCa;
layout(location = 3) in vec4 aCb;
flat out vec4 vA, vB, vCa, vCb;
out vec3 vP;

void main() {
    vec2 c = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    vec3 ax = aB.xyz - aA.xyz, m = mix(aA.xyz, aB.xyz, c.y), s = normalize(cross(ax, m)) * aA.w * 1.3,
         f = -normalize(m) * aA.w;
    vP = m + s * (c.x * 2. - 1.) + f + normalize(ax) * aA.w * (c.y * 2. - 1.);
    vA = aA;
    vB = aB;
    vCa = aCa;
    vCb = aCb;
    gl_Position = uViewProj * vec4(vP, 1.);
}
