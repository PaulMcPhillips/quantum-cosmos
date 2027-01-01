// One soft curve (a root, a branch of the oak, or the line of a family) as a strip of 32 parts.
// The curve is a cubic Bezier curve: it starts at P0 in the direction of P1 and ends at P3 from the direction of P2.
#include "evo.glsl"
layout(location = 0) in vec4 aP01;
layout(location = 1) in vec4 aP23;
layout(location = 2) in vec4 aWide;   // half width at the start and at the end (pixels), kind, number
layout(location = 3) in vec4 aColour; // linear colour and opacity
layout(location = 4) in vec4 aEnd;    // colour and opacity at the end
out vec2 vAt;       // place along the curve (pixels) and from side to side (-1..1)
out vec4 vColour;
flat out vec2 vKind;
out float vWide;
out vec2 vNormal;
out float vEnd; // 0 at the start of the curve, 1 at its end
uniform vec4 uMove; // for the oak: the middle of the trunk (pixels), strength of the wind, size

void main() {
    float t = float(gl_VertexID >> 1) / 32., side = float(gl_VertexID & 1) * 2. - 1., s = 1. - t;
    vec2 a = aP01.xy, b = aP01.zw, c = aP23.xy, d = aP23.zw;
    vec2 p = s * s * s * a + 3. * s * s * t * b + 3. * s * t * t * c + t * t * t * d;
    vec2 v = 3. * s * s * (b - a) + 6. * s * t * (c - b) + 3. * t * t * (d - c);
    if (uMove.z > 0.) { // a light wind moves the high and thin parts more
        float h = max(uMove.y - p.y, 0.) / uMove.w;
        p.x += uMove.z * h * h * sin(uRes.w * .9 + p.x * .01) * uMove.w * .02;
    }
    v /= max(length(v), 1e-4);
    vec2 n = vec2(-v.y, v.x);
    vWide = mix(aWide.x, aWide.y, t);
    float w = max(vWide, .5) + 1.;
    vAt = vec2(t * (distance(a, b) + distance(b, c) + distance(c, d)) * .9, side * w / max(vWide, .5));
    vColour = mix(aColour, aEnd, t);
    vKind = aWide.zw;
    vEnd = t;
    vNormal = vec2(n.x, -n.y); // y up
    gl_Position = toScreen(p + n * side * w);
}
