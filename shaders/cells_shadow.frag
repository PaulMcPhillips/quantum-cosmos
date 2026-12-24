#include "common.glsl"
struct Cell {
    vec4 pos, colour, nucleus;
    uint first, count;
    float glow, flat_;
};
layout(std430, binding = 1) readonly buffer CellList { Cell cell[]; };
uniform vec4 uLampBox;
flat in int vCell;
in vec2 vAt;

void main() { // the depth of a ball, a little smaller than the cell
    float h = 1. - dot(vAt, vAt) * 1.06;
    if (h < 0.) discard;
    gl_FragDepth = gl_FragCoord.z + sqrt(h) * cell[vCell].pos.w * uLampBox.w * .25;
}
