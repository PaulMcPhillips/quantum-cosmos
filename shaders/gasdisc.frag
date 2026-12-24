// The gas and the fine dust of a young planetary system, in the light of the star. The shader goes along each
// view ray through the disc and adds the light of all places on its way ("ray marching"). Unit: au.
#include "common.glsl"
#include "heat.glsl"
in vec2 vUv;
out vec4 o;
uniform vec3 uEye;       // place of the camera, the star is at 0
uniform vec3 uSunColour; // colour of the starlight
uniform vec2 uEdge;      // inner and outer edge of the disc
uniform vec4 uWake[6];   // planets that make spiral waves: distance, angle, strength, thickness of the gas / distance
uniform int uWakes;
uniform vec4 uFlow;      // two clocks for the motion of the clouds (s) and two random numbers
uniform float uTurn;     // angular speed at 1 au in the picture, radians per s
uniform float uLife;     // time between two restarts of the clouds, s
uniform float uThin;     // part of the gas that the picture shows. From near, less gas makes the planets clearer
uniform int uWarm;       // 1: the colour shows the temperature
// For each distance from the star. First line: density, thickness and shadow of the gas, temperature.
// Second line: density of the layer of rocks, part of ice, temperature
layout(binding = 0) uniform sampler2D uRings;
layout(binding = 1) uniform sampler2D uNoise; // random clouds, the same at opposite edges
layout(binding = 2) uniform sampler2D uDepth; // depth of the picture without gas

float across(float r) { return log(r / uEdge.x) / log(uEdge.y / uEdge.x); }

// Clouds that turn with the gas. The inner gas is faster than the outer gas, thus each cloud becomes a long thread.
// After some seconds the threads would be too thin. Thus there are two layers: while one layer restarts, the picture
// shows the other one.
float clouds(float r, float angle, float pixel, float fine) { // pixel = size of one pixel at this place, au
    float speed = uTurn / (r * sqrt(r)), v = log(r) * fine, level = log2(max(pixel / r * fine * 256., 1.));
    float n1 = textureLod(uNoise, vec2((angle - speed * uFlow.x) / PI, v + uFlow.z), level).r,
          n2 = textureLod(uNoise, vec2((angle - speed * uFlow.y) / PI, v + uFlow.w), level).r;
    return mix(n1, n2, abs(2. * uFlow.x / uLife - 1.));
}

// A planet pushes the gas. The push travels as a sound wave while the disc turns below it, and this makes a spiral.
// Its angle is the integral of (angular speed of the gas - that of the planet) / speed of sound.
float waves(float r, float angle) {
    float sum = 0.;
    for (int i = 0; i < uWakes; ++i) {
        vec4 w = uWake[i];
        float x = r / w.x, q = sqrt(sqrt(x)), side = x > 1. ? 1. : -1.,
              at = w.y + side / w.w * (4.8 - 4. / q - .8 * x * q),
              off = angle - at;
        off -= 2. * PI * round(off / (2. * PI));
        float wide = .45 * abs(1. - x * sqrt(x)) + w.w; // the wave is about as wide as the disc is thick
        sum += w.z * exp(-off * off / (wide * wide)) * exp(-1.1 * abs(log(x))) * smoothstep(1.4, .5, wide);
    }
    return sum;
}

void main() {
    vec3 rd = pixelRay(vUv * 2. - 1.), ro = uEye;
    // Where does the ray go through the cylinder that holds the disc?
    float zMax = 3.4 * textureLod(uRings, vec2(1, .25), 0.).y, t0 = 0., t1 = 1e6;
    if (abs(rd.z) > 1e-6) {
        vec2 s = (vec2(-zMax, zMax) - ro.z) / rd.z;
        t0 = max(t0, min(s.x, s.y));
        t1 = min(t1, max(s.x, s.y));
    } else if (abs(ro.z) > zMax) {
        discard;
    }
    float A = max(dot(rd.xy, rd.xy), 1e-9), B = dot(ro.xy, rd.xy), C = dot(ro.xy, ro.xy) - uEdge.y * uEdge.y, h = B * B - A * C;
    if (h < 0.) discard;
    h = sqrt(h);
    t0 = max(t0, (-B - h) / A);
    t1 = min(t1, (-B + h) / A);
    // A planet or a rock hides the gas behind it.
    float d = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).r;
    if (d > 0.) t1 = min(t1, uExtra.x / d / dot(rd, uFwd.xyz));
    if (t1 <= t0) discard;

    vec3 col = vec3(0);
    float clear = 1., t = t0, pixel = uRes.z * 2. / uRes.y;
    float middle = abs(rd.z) > 1e-4 ? -ro.z / rd.z : -1.; // here the ray goes through the layer of rocks
    for (int i = 0; i < 110 && t < t1; ++i) {
        vec3 p = ro + rd * t;
        float r = max(length(p.xy), uEdge.x * .5);
        vec4 ring = textureLod(uRings, vec2(across(r), .25), 0.);
        float z = abs(p.z) / ring.y;
        // One step is not longer than 0.7 of the thickness, and not longer than 12 % of the distance from the star.
        float way = min(.7 * ring.y / max(abs(rd.z), 1e-4), .12 * r + .004);
        if (z > 3.4) { // above the gas: the next place that can have gas is not nearer than this
            t += max(way, (z - 3.2) * ring.y / (abs(rd.z) + .35));
            continue;
        }
        way = min(way, t1 - t);
        if (middle >= t && middle < t + way) {
            vec3 q = ro + rd * middle;
            float R = length(q.xy);
            if (R > uEdge.x) {
                vec4 rocks = textureLod(uRings, vec2(across(R), .75), 0.);
                float angle = atan(q.y, q.x), n = clouds(R, angle, middle * pixel, 3.),
                      part = 1. - exp(-rocks.x * (.15 + 1.7 * n * n) * (1. + waves(R, angle)) / max(abs(rd.z), .12)),
                      c = dot(q, -rd) / R;
                vec3 stone = mix(vec3(.62, .35, .18), vec3(.46, .45, .46), rocks.y);
                if (uWarm == 1) stone = heat(warmth(rocks.z));
                col += clear * part * stone * uSunColour * (.75 + .3 * c) * 1.1 / pow(1. + .16 * R, 1.2);
                clear *= 1. - part;
            }
        }
        float bell = exp(-.5 * z * z), density = uThin * ring.x / (2.5066 * ring.y) * bell;
        if (density * way > 1e-5) {
            float angle = atan(p.y, p.x), n = clouds(r, angle, t * pixel, .55);
            density *= (.45 + 1.1 * n) * (1. + waves(r, angle));
            float part = 1. - exp(-density * way);
            // The gas near the star puts a shadow on the gas behind it. Above the middle plane there is less gas, thus
            // the two faces of the disc are bright and its middle is dark.
            float light = exp(-ring.z * bell);
            // Dust sends more light forward than back.
            float c = dot(p, -rd) / max(length(p), 1e-6), phase = .91 / pow(1.09 - .6 * c, 1.5);
            vec3 dust = mix(vec3(1., .66, .36), vec3(.60, .33, .22), smoothstep(.8, 9., r));
            if (uWarm == 1) dust = heat(warmth(ring.w));
            vec3 s = dust * uSunColour * (light * phase * .95 + .02) * 1.35 / pow(1. + .22 * r, 1.25);
            col += clear * part * s;
            clear *= 1. - part;
            if (clear < .02) break;
        }
        t += way;
    }
    if (clear > .999) discard;
    o = vec4(col, 1. - clear);
}
