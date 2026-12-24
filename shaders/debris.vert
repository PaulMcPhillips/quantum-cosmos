// Pieces of debris. Each one is a small flat square that looks at the camera.
#include "common.glsl"
layout(location = 0) in vec4 aPos;  // place relative to the camera, and the radius
layout(location = 1) in vec4 aLook; // colour, temperature in K
layout(location = 2) in vec4 aMore; // number for its random shape, smallest size in pixels, opacity
out vec2 vC;
flat out vec4 vPos;
flat out vec4 vLook;
flat out vec3 vMore; // random number, size in pixels, opacity
flat out vec3 vX, vY, vZ;

void main() {
    vC = (vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2. - 1.) * 1.12;
    float dist = length(aPos.xyz), pixel = dist * uRes.z * 2. / uRes.y; // size of one pixel at this distance
    float r = max(aPos.w, aMore.y * pixel);
    vZ = aPos.xyz / dist;
    vX = normalize(cross(vZ, abs(vZ.z) < .9 ? vec3(0, 0, 1) : vec3(1, 0, 0)));
    vY = cross(vZ, vX);
    vPos = vec4(aPos.xyz, r);
    vLook = aLook;
    vMore = vec3(aMore.x, r / pixel, aMore.z);
    gl_Position = uViewProj * vec4(aPos.xyz + (vX * vC.x + vY * vC.y) * r, 1.);
}
