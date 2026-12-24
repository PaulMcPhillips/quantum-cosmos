// One flat square for each cell. The fragment shader calculates the exact surface.
#include "common.glsl"
struct Cell {
    vec4 pos;     // place, radius
    vec4 colour;  // a: how much of the nucleus you can see
    vec4 nucleus; // colour, relative radius
    uint first, count;
    float glow, flat_;
};
layout(std430, binding = 1) readonly buffer CellList { Cell cell[]; };
uniform vec3 uOrigin;
uniform vec4 uCut;
uniform int uLamp; // 1: this is the picture of the lamp for the shadows
uniform mat3 uLampAxes;
uniform vec4 uLampBox;
flat out int vCell;
flat out vec3 vMid;
out vec3 vP;
out vec2 vAt;

void main() {
    Cell c = cell[gl_InstanceID];
    vec2 q = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2. - 1.;
    vCell = gl_InstanceID;
    vMid = uOrigin + c.pos.xyz;
    vAt = q;
    vP = vec3(0);
    if (dot(c.pos.xyz, uCut.xyz) > uCut.w) {
        gl_Position = vec4(3, 3, 3, 1);
        return;
    }
    float r = c.pos.w;
    if (uLamp == 1) { // parallel light
        vec3 s = uLampAxes * vMid;
        gl_Position = vec4((s.xy + q * r - uLampBox.xy) * uLampBox.w, .5 + (s.z - uLampBox.z) * uLampBox.w * .25, 1.);
        return;
    }
    float d = length(vMid);
    vec3 z = vMid / d, x = normalize(cross(z, abs(z.z) < .9 ? vec3(0, 0, 1) : vec3(1, 0, 0))), y = cross(z, x);
    float s = d > r * 1.001 ? r * d / sqrt(d * d - r * r) : r * 40.;
    // The square touches the front side of the ball. See depth_less in cells.frag.
    float front = max(d - r, uExtra.x * 2.);
    vP = (vMid + (x * q.x + y * q.y) * s * 1.02) * (front / d);
    gl_Position = uViewProj * vec4(vP, 1.);
}
