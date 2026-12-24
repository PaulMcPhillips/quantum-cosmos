// Draws the pieces of the crust into one face of a cube map. Each piece turns with its plate.
#include "cube.glsl"
// For each crust number: the rotation back to the place of today, the drift and the colour
layout(std430, binding = 3) readonly buffer Turns { vec4 uTurn[]; };
layout(location = 0) in vec3 aPos;  // place of today on the unit sphere
layout(location = 1) in vec3 aInfo; // number of the plate, start time of the crust (Ma ago), 1 = continent
uniform int uFace;
uniform float uAge; // million years before today
flat out uint vPlate;
flat out vec2 vCrust; // start time, continent

vec3 turn(vec4 q, vec3 v) { return v + 2. * cross(q.xyz, cross(q.xyz, v) + q.w * v); } // rotation

void main() {
    int n = int(aInfo.x);
    // The table holds the way from the old place to the place of today. The inverse rotation (x, y and z of
    // the quaternion with the opposite sign) goes to the old place.
    gl_Position = onFace(turn(uTurn[n * 3] * vec4(-1, -1, -1, 1), aPos), uFace);
    if (aInfo.y < uAge) gl_Position = vec4(2, 2, 2, 1); // this crust did not exist yet: move it off the screen
    vPlate = uint(n);
    vCrust = aInfo.yz;
}
