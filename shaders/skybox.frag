// Shows the sky that is stored in a cube map.
#include "common.glsl"
in vec2 vUv;
out vec4 o;
layout(binding = 0) uniform samplerCube uSky;
uniform float uBright;

void main() { o = vec4(texture(uSky, pixelRay(vUv * 2. - 1.)).rgb * uBright, 0.); }
