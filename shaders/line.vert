#include "common.glsl"
layout(location = 0) in vec4 aA;
layout(location = 1) in vec4 aB;
layout(location = 2) in vec4 aCa;
layout(location = 3) in vec4 aCb;
out vec4 vCol;
out float vSide;
flat out float vW;

void main() { // make a thin rectangle with a constant width in pixels
    vec4 a = uViewProj * vec4(aA.xyz, 1.), b = uViewProj * vec4(aB.xyz, 1.);
    float n = uExtra.x * 1.01;
    if (a.w < n && b.w < n) {
        gl_Position = vec4(2, 2, 2, 1);
        return;
    }
    if (a.w < n) a = mix(a, b, (n - a.w) / (b.w - a.w));
    if (b.w < n) b = mix(b, a, (n - b.w) / (a.w - b.w));
    vec2 r = uRes.xy * .5, pa = a.xy / a.w * r, pb = b.xy / b.w * r, d = pb - pa;
    float l = length(d);
    d = l > 1e-4 ? d / l : vec2(1, 0);
    vec2 s = vec2(-d.y, d.x);
    float side = float(gl_VertexID & 1) * 2. - 1.;
    bool e = gl_VertexID > 1;
    vec4 p = e ? b : a;
    vW = max(aA.w, 1.) * .5 + 1.;
    p.xy += s * side * vW / r * p.w;
    vSide = side * vW;
    vCol = e ? aCb : aCa;
    gl_Position = p;
}
