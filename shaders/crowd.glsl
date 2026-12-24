// The compute shaders of the molecule crowd share this file. They examine each molecule of the scene, remove the
// molecules that are not in the picture, and select the level of detail. The result is a list for each kind of
// molecule and each level. The GPU then draws these lists without help from the CPU ("GPU-driven rendering").
struct Record { // one molecule that is in the picture
    vec4 pos;   // relative to the camera, nm. w: see info() below
    vec4 turn;  // quaternion
};

struct Command { // the format of glDrawArraysIndirect
    uint vertices, instances, first, base;
};

struct Kind {
    vec4 shape; // radius, start of its arrival in the build-up (0 to 1), how far it comes from (nm), not used
    vec4 colourA, colourB;
    uvec4 level[5]; // first record, number of balls, number of records, not used
};

layout(std430, binding = 3) writeonly buffer Visible { Record visible[]; };
layout(std430, binding = 4) buffer Commands { Command command[]; };
layout(std430, binding = 5) readonly buffer Kinds { Kind kind[]; };

uniform vec3 uX, uY, uZ;  // the axes of the eye. The eye is the camera or the lamp
uniform vec2 uTan;        // size of the picture at a distance of 1 (the camera), or its half size (the lamp)
uniform vec2 uMid;        // middle of the picture of the lamp. 0 for the camera
uniform int uLamp;        // 1: parallel light, thus the size of an object does not change with the distance
uniform float uPixels;    // pixels for 1 nm at a distance of 1 nm (the camera), or for 1 nm (the lamp)
uniform float uDetail;    // the radius of a ball in the picture, in pixels
uniform vec3 uOrigin;     // origin of the scene, relative to the eye
uniform vec4 uCut;        // all molecules on the front side of this plane are away: normal, distance
uniform float uBuild;     // 0 to 1: how many molecules have arrived. 2: all

const float ballRadius[5] = float[](.17, .35, .64, 1.2, 2.3); // mean radius of the balls of each level, nm

float hashU(uint n) { // a random number from 0 to 1 for a whole number
    n = (n ^ 61u) ^ (n >> 16);
    n *= 9u;
    n ^= n >> 4;
    n *= 0x27d4eb2du;
    n ^= n >> 15;
    return float(n) / 4294967295.;
}

vec3 hashDirection(uint n) {
    float z = hashU(n) * 2. - 1., a = hashU(n + 7919u) * 6.2831853, q = sqrt(max(0., 1. - z * z));
    return vec3(q * cos(a), q * sin(a), z);
}

vec4 turnTimes(vec4 a, vec4 b) { // product of two quaternions: first b, then a
    return vec4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz));
}

// Puts one molecule in the list. p: position in the scene. id: a number that is different for each molecule.
// tint 0 to 1: brightness of this molecule. mark: 1 = the selected molecule.
void emit(vec3 p, vec4 turn, int k, uint id, float tint, float mark) {
    // The build-up: each molecule comes from a random direction and arrives at its own time.
    float here = 1.;
    if (uBuild < 2.) {
        here = clamp((uBuild - kind[k].shape.y - .1 * hashU(id * 3u + 1u)) / .1, 0., 1.);
        if (here <= 0.) return;
        here = here * here * (3. - 2. * here);
        p += hashDirection(id) * (1. - here) * kind[k].shape.z;
    }
    float R = kind[k].shape.x;
    vec3 rel = uOrigin + p;
    float z = dot(rel, uZ), near = max(z - R * .6, .3);
    vec2 side = abs(vec2(dot(rel, uX), dot(rel, uY)) - uMid);
    if (uLamp == 0) {
        if (z < -R || any(greaterThan(side, uTan * z + R * sqrt(1. + uTan * uTan)))) return;
    } else if (any(greaterThan(side, uTan + R)))
        return;
    float px = uLamp == 0 ? uPixels / near : uPixels;
    int l = 0;
    while (l < 4 && ballRadius[l + 1] * px < uDetail) ++l;
    uvec4 q = kind[k].level[l];
    // Each vertex is one ball. The old value of the counter shows how many molecules are already in the list.
    uint slot = atomicAdd(command[k * 5 + l].vertices, q.y) / q.y;
    if (slot >= q.z) return;
    float info = floor(tint * 63.) + 64. * floor(here * 63.) + 4096. * mark;
    visible[q.x + slot].pos = vec4(rel, info);
    visible[q.x + slot].turn = turn;
}

bool cutAway(vec3 p) { return dot(p, uCut.xyz) > uCut.w; }
