#include "common.glsl"
layout(location = 0) in vec4 aPos;
layout(location = 1) in vec4 aCol;
layout(location = 2) in vec2 aMat;
flat out vec4 vPos;
flat out vec4 vCol;
flat out vec2 vMat;
out vec3 vP;

void main() { // A flat square that always looks at the camera. The fragment shader makes an exact sphere from
              // it.
    vec2 c = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2. - 1.;
    float d = length(aPos.xyz), r = aPos.w;
    vec3 z = aPos.xyz / d, x = normalize(cross(z, abs(z.z) < .9 ? vec3(0, 0, 1) : vec3(1, 0, 0))),
         y = cross(z, x);
    float s = d > r * 1.001 ? r * d / sqrt(d * d - r * r) : r * 40.;
    vP = aPos.xyz + (x * c.x + y * c.y) * s * 1.02;
    vPos = aPos;
    vCol = aCol;
    vMat = aMat;
    gl_Position = uViewProj * vec4(vP, 1.);
}
