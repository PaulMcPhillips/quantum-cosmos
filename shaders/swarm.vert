// The rocks of a young planetary system. One instance is a swarm: a group of rocks with almost the same orbit.
// Each vertex is one rock, and OpenGL draws it as one small square ("point"). The shader calculates the place of
// each rock, thus the program sends only one table with the data of the rings in each frame.
#include "common.glsl"
#include "heat.glsl"
layout(location = 0) in vec4 aSwarm; // number of its ring, angle at the start, place in the ring, random number

struct Ring {
    vec4 place; // distance from the star (au), angle now, rocks now / rocks at the start, part of ice
    vec4 orbit; // eccentricity and inclination of the rocks, temperature (K), width of the ring (au)
};
layout(std430, binding = 4) readonly buffer Rings { Ring rings[]; };

uniform vec3 uStar;      // place of the star relative to the camera, au
uniform vec3 uSunColour; // colour of its light
uniform float uSize;     // size of the rocks
uniform int uWarm;       // 1: the colour shows the temperature
flat out vec4 vLook;     // colour, opacity
flat out vec4 vRock;     // direction to the star in the axes of the camera, random number
flat out float vPixels;  // radius in pixels

void main() {
    Ring ring = rings[int(aSwarm.x)];
    vec3 one = hash3(vec3(gl_VertexID * 1.7, aSwarm.w * 913., 3.)),
         two = hash3(vec3(gl_VertexID * 2.3, aSwarm.w * 757., 11.)),
         three = hash3(vec3(gl_VertexID * 3.1, aSwarm.w * 619., 29.));
    gl_PointSize = 1.;
    gl_Position = vec4(2, 2, 2, 1); // outside of the picture
    // The planets eat the rocks one by one. The ring can also get more rocks than at the start.
    if (one.x > .5 * ring.place.z) return;

    // The middle of the small ellipse on which this rock moves
    float a = ring.place.x * (1. + (two.x - .5) * .022) + aSwarm.z * ring.orbit.w, turn = aSwarm.y + ring.place.y,
          angle = turn + (two.y - .5) * .05;
    // The orbit of a rock is an ellipse with the star in one focus. Seen from the swarm, the rock then moves on a
    // small ellipse that is two times longer in the direction of the orbit. Lengths: Rayleigh distribution.
    float spread = sqrt(-log(max(1. - two.z, 1e-4))), e = min(ring.orbit.x * spread, .7),
          tilt = min(ring.orbit.y * sqrt(-log(max(1. - one.z, 1e-4))), .7), M = turn + three.x * 2. * PI;
    float r = a * (1. - e * cos(M)), f = angle + 2. * e * sin(M),
          z = a * (tilt * sin(M + three.y * 2. * PI) + (three.z - .5) * .004);
    vec3 fromStar = vec3(r * cos(f), r * sin(f), z), p = uStar + fromStar;
    float away = length(p), front = dot(p, uFwd.xyz);
    if (front < uExtra.x * 2.) return;

    float size = uSize * sqrt(a) * (.35 + 2.2 * pow(one.y, 6.)), // au. Large rocks are rare
        pixels = size / front / uRes.z * uRes.y * .5, least = .55 * uRes.y / 1080.;
    vPixels = clamp(pixels, least, 48.);
    float clear = clamp(pixels / vPixels, .45, 1.) * smoothstep(0., 1., 60. / pixels - .2);
    // Rock from the inside of the system is brown and grey. Ice from the outside is almost white.
    vec3 rock = mix(vec3(.46, .27, .15), vec3(.36, .30, .25), three.x), ice = mix(vec3(.36, .42, .48), vec3(.56, .56, .55), three.y);
    vec3 c = mix(rock, ice, step(three.z, ring.place.w * 1.25)) * (.22 + .75 * one.y * one.y) / (1. + .06 * a);
    if (uWarm == 1) c = heat(warmth(ring.orbit.z)) * .8;
    // Light: a rock between the camera and the star shows its night side
    vec3 sun = -normalize(fromStar), view = -p / away;
    float lit = .5 + .5 * dot(sun, view);
    vLook = vec4(c * uSunColour * mix(1., mix(.22, 1.15, lit), 1. - smoothstep(2.5, 5., vPixels)), clear);
    vRock = vec4(dot(sun, uRight.xyz), dot(sun, uUp.xyz), -dot(sun, uFwd.xyz), one.y * 60. + three.x * 7.);
    gl_PointSize = vPixels * 2. + 1.;
    gl_Position = uViewProj * vec4(p, 1.);
}
