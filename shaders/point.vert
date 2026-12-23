#include "common.glsl"
layout(location = 0) in vec4 aPos;
layout(location = 1) in vec4 aCol;
out vec2 vC;
flat out vec4 vCol;

void main() {
    vC = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2. - 1.;
    vec4 p = uViewProj * vec4(aPos.xyz, 1.);
    float s = max(aPos.w, 3.6);
    p.xy += vC * s / uRes.xy * p.w;
    vCol = aCol;
    vCol.a *= aPos.w * aPos.w / (s * s);
    gl_Position = p.w <= 0. ? vec4(2, 2, 2, 1) : p;
}
