#include "common.glsl"
layout(binding = 0) uniform sampler2D uPsi;
layout(binding = 1) uniform sampler2D uPot;
uniform vec3 uEye;
uniform float uL, uGain, uPotGain;
uniform int uWhat;
out vec3 vP;
out vec2 vUv;
out float vH;

float H(vec2 u) {
    if (uWhat == 1) return textureLod(uPot, u, 0.).r * uPotGain;
    vec2 p = textureLod(uPsi, u, 0.).rg;
    return dot(p, p) * uGain;
}

void main() {
    const int N = 255;
    int q = gl_VertexID / 6, k = gl_VertexID % 6;
    ivec2 c = ivec2(q % N, q / N) +
              ivec2[](ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(1, 0), ivec2(1, 1), ivec2(0, 1))[k];
    vUv = (vec2(c) + .5) / 256.;
    vH = H(vUv);
    vP = vec3((vUv - .5) * uL, vH) - uEye;
    gl_Position = uViewProj * vec4(vP, 1.);
}
