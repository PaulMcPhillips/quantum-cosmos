// Adds young mountains and volcanoes beside the trenches of the past. Each trench is a long, narrow strip.
#include "cube.glsl"
layout(location = 0) in vec3 aPos;  // place at that time on the unit sphere
layout(location = 1) in vec2 aInfo; // 0 = trench, 1 = inner side of the strip; strength
uniform int uFace;
out vec2 vInfo;

void main() {
    gl_Position = onFace(aPos, uFace);
    vInfo = aInfo;
}
