// The ribbon of a protein. The CPU calculates the surface, because the chain moves all the time.
#include "common.glsl"
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aCol; // a: glow
out vec3 vP, vN;
out vec4 vCol;

void main() {
    vP = aPos;
    vN = aNormal;
    vCol = aCol;
    gl_Position = uViewProj * vec4(aPos, 1.);
}
