// A thin ring of small bodies. The program measures the debris around a planet and makes a map of its density.
// The corners come from planet.vert. Unit: radius of the planet.
#include "common.glsl"
in vec3 vP;
out vec4 o;
uniform vec3 uCentre, uSun, uSunColour;
uniform mat3 uRot;  // the x and y axes are in the plane of the ring
uniform vec2 uEdge; // inner and outer radius
uniform float uUnit;
layout(binding = 0) uniform sampler2D uMap; // colour and density for each distance

void main() {
    mat3 inv = transpose(uRot);
    vec3 d = normalize(vP), ro = inv * -uCentre, rd = inv * d, sun = inv * uSun;
    if (abs(rd.z) < 1e-5) discard;
    float t = -ro.z / rd.z;
    vec3 p = ro + rd * t;
    float r = length(p.xy);
    if (t <= 0. || r < uEdge.x || r > uEdge.y) discard;
    vec4 m = texture(uMap, vec2((r - uEdge.x) / (uEdge.y - uEdge.x), .5));
    // Many narrow gaps, as in the rings of Saturn. Small moonlets make them.
    float a = min(m.a * (.62 + .75 * noise(vec3(r * 70., 3., 0.)) * (.6 + .8 * noise(vec3(r * 260., 8., 0.)))), .97);
    float thin = a;
    a = 1. - pow(1. - a, min(.45 / max(abs(rd.z), .02), 12.)); // a slanted ray goes a longer way (Beer-Lambert)
    // Shadow of the planet. The face without sunlight shows only the light that comes through.
    float along = dot(p, sun), miss = length(p - sun * along), sh = along < 0. ? smoothstep(-.006, .006, miss - 1.) : 1.;
    float back = max(-dot(rd, sun), 0.);
    float face = rd.z * sun.z < 0. ? .62 + .3 * pow(back, 12.) : .30 * thin * (1. - thin * .85) * 2.2;
    o = vec4(m.rgb * uSunColour * face * sh * 1.5 * a, a);
    gl_FragDepth = uExtra.x / max(dot(d * t * uUnit, uFwd.xyz), uExtra.x);
}
