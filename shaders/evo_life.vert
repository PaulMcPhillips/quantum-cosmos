// The picture of one life-form.
#include "evo.glsl"
layout(location = 0) in vec4 aBox;    // the middle and the half size, pixels
layout(location = 1) in vec4 aUv;     // the place in the atlas: x, y, width, height
layout(location = 2) in vec4 aKind;   // kind, pattern, direction (-1 = mirror), movement
layout(location = 3) in vec4 aBack;   // colour of the back and the opacity
layout(location = 4) in vec4 aBelly;  // colour of the belly and the haze of the air
layout(location = 5) in vec4 aMarks;  // colour of the marks and a random number
out vec2 vAt; // -1..1, and a little more at the edge
flat out vec4 vUvBox, vKind, vBack, vBelly, vMarks;
flat out vec2 vSize;

void main() {
    vec2 k = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2. - 1.;
    vec2 room = 1. + 7. / max(aBox.zw, vec2(1.)) + .06; // room for the shadow
    vAt = k * room;
    vUvBox = aUv, vKind = aKind, vBack = aBack, vBelly = aBelly, vMarks = aMarks;
    vSize = aBox.zw;
    gl_Position = toScreen(aBox.xy + vAt * aBox.zw);
}
