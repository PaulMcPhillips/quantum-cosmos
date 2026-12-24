// Each vertex is one ball (an atom or a group of atoms) of one molecule. The GPU draws it as a point, and the
// fragment shader makes an exact sphere from the point.
#include "common.glsl"
struct Record {
    vec4 pos, turn;
};
layout(std430, binding = 1) readonly buffer Balls { vec4 ball[]; };  // position in the molecule, radius
layout(std430, binding = 2) readonly buffer Looks { uint look[]; };  // element, chain, kind of chain, brightness
layout(std430, binding = 3) readonly buffer Visible { Record visible[]; };
uniform int uRecord, uBall, uBalls, uRecords; // first record, first ball, number of balls, number of records
uniform vec4 uColourA, uColourB;
uniform float uPixels, uElements; // uElements 0 to 1: show the colours of the chemical elements
uniform mat3 uLampAxes;
uniform vec4 uLampBox; // position of the camera in the picture of the lamp, and 1 / its half size
uniform int uLamp;
uniform vec4 uSlice;  // the balls on the front side of this plane are away
uniform vec3 uOrigin; // origin of the scene, relative to the camera
flat out vec4 vBall;
flat out vec3 vColour;
flat out float vGlow;

vec3 turned(vec4 q, vec3 v) { return v + 2. * cross(q.xyz, cross(q.xyz, v) + q.w * v); }

vec3 elementColour(uint e) { // the usual colours of chemistry (CPK)
    return e == 6u ? vec3(.30, .32, .35) : e == 7u ? vec3(.09, .2, .85) : e == 8u ? vec3(.8, .06, .05)
         : e == 15u ? vec3(.95, .4, .03) : e == 16u ? vec3(.9, .75, .08) : e == 26u ? vec3(.75, .22, .05)
         : e == 12u ? vec3(.1, .6, .12) : vec3(.5, .4, .6);
}

void main() {
    int i = gl_VertexID / uBalls, b = gl_VertexID - i * uBalls;
    if (i >= uRecords) {
        gl_Position = vec4(3, 3, 3, 1);
        return;
    }
    Record r = visible[uRecord + i];
    vec4 q = ball[uBall + b];
    uint l = look[uBall + b], element = l & 255u, chain = l >> 8 & 255u, kind = l >> 16 & 255u;
    int info = int(r.pos.w);
    float tint = float(info & 63) / 63., here = float(info >> 6 & 63) / 63.;
    vec3 p = r.pos.xyz + turned(r.turn, q.xyz);
    if (here < .99) { // the build-up: the atoms come together while the molecule arrives
        vec3 h = hash3(vec3(float(b) * .37 + 1., float(i % 977) * .11, float(b % 613) * .71)) - .5;
        p += h * 14. * (1. - here) * (1. - here);
        q.w *= smoothstep(0., .25, here);
    }
    if (dot(p - uOrigin, uSlice.xyz) > uSlice.w) {
        gl_Position = vec4(3, 3, 3, 1);
        return;
    }
    // Nucleic acids have the second colour. The chains and the balls have small differences in brightness.
    vec3 c = kind == 1u || kind == 2u ? uColourB.rgb : uColourA.rgb;
    float vary = fract(float(chain) * .381966);
    c *= (.72 + .5 * vary) * (.86 + .28 * float(l >> 24) / 255.) * (.8 + .4 * tint);
    c = mix(c, c.gbr, .12 * vary);
    if (element > 0u) c = mix(c, elementColour(element), uElements);
    vGlow = (info & 4096) != 0 ? .5 : 0.;
    vColour = c;
    vBall = vec4(p, q.w);
    if (uLamp == 1) { // the picture of the lamp: only the depth is important
        vec3 s = uLampAxes * p; // the rows of the matrix are the axes of the lamp
        gl_Position = vec4((s.xy - uLampBox.xy) * uLampBox.w, .5 + (s.z - uLampBox.z) * uLampBox.w * .25, 1.);
        gl_PointSize = max(2. * q.w * uPixels, 1.5);
        return;
    }
    float d = length(p), z = dot(p, uFwd.xyz);
    if (z < uExtra.x + q.w * .2) {
        gl_Position = vec4(3, 3, 3, 1);
        return;
    }
    // The point has the depth of the nearest place of the sphere. Then the GPU can reject hidden points early.
    gl_Position = uViewProj * vec4(p, 1.);
    gl_Position.z = uExtra.x / max(z - q.w, uExtra.x) * gl_Position.w;
    // Far from the middle of the picture, a sphere looks like an ellipse. The factor d / z covers it.
    gl_PointSize = max(2. * q.w * uPixels / z * (d / z) + 1., 1.6);
}
