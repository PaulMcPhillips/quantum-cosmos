// Makes a surface of 255 x 255 squares without a vertex buffer: the number of the vertex gives its place.
#include "common.glsl"
#include "wave.glsl"
uniform vec3 uEye;
out vec3 vP;
out vec2 vUv;
out float vH;

// The centre of a texel on the map.
vec2 at(ivec2 c) { return (vec2(c) + .5) / 256.; }

void main() {
    const int N = 255;
    int q = gl_VertexID / 6, k = gl_VertexID % 6;
    ivec2 cell = ivec2(q % N, q / N);
    // Each square becomes two triangles. The cut goes along the higher diagonal. Otherwise a ridge that
    // crosses the squares diagonally gets teeth like a saw.
    const ivec2 rise[6] = ivec2[](ivec2(0, 0), ivec2(1, 0), ivec2(1, 1), ivec2(0, 0), ivec2(1, 1), ivec2(0, 1)),
                fall[6] = ivec2[](ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(1, 0), ivec2(1, 1), ivec2(0, 1));
    float a = height(at(cell)) + height(at(cell + 1)),
          b = height(at(cell + ivec2(1, 0))) + height(at(cell + ivec2(0, 1)));
    vUv = at(cell + (a > b ? rise[k] : fall[k]));
    vH = height(vUv);
    vP = vec3((vUv - .5) * uL, vH) - uEye;
    gl_Position = uViewProj * vec4(vP, 1.);
}
