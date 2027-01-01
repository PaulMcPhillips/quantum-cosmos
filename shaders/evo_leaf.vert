// The leaves of the oak. Each one is a small square that the fragment shader cuts into the form of a leaf.
#include "evo.glsl"
layout(location = 0) in vec4 aPlace; // x, y (up), depth, size: in units of the landscape, from the foot of the tree
layout(location = 1) in vec4 aLook;  // direction of the light side (x, y), angle, number
out vec2 vAt;
out vec3 vNormal;
flat out vec2 vRandom;
out float vShade;
uniform vec4 uTree; // the foot of the tree (pixels), unit (pixels), strength of the wind

void main() {
    vec2 k = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2. - 1.;
    vAt = k;
    vec2 p = aPlace.xy;
    // The wind: large, slow waves through the crown, and a fast, small one for each leaf
    float t = uRes.w, h = p.y * 4.;
    p.x += uTree.w * (h * h * .0016 * sin(t * .9 + p.x * 9.) + .0007 * sin(t * 3.1 + aLook.w * 40.));
    p.y += uTree.w * .0006 * sin(t * 2.7 + aLook.w * 77.);
    float a = aLook.z + uTree.w * .22 * sin(t * 2.3 + aLook.w * 60.), s = sin(a), c = cos(a);
    vec2 q = vec2(k.x * 1.5, k.y) * aPlace.w;
    vec2 at = vec2(uTree.x + (p.x + c * q.x - s * q.y) * uTree.z, uTree.y - (p.y + s * q.x + c * q.y) * uTree.z);
    vNormal = vec3(aLook.xy, sqrt(max(1. - dot(aLook.xy, aLook.xy), .04)));
    vRandom = vec2(aLook.w, aPlace.z);
    vShade = smoothstep(-1., 1., aPlace.z);
    gl_Position = toScreen(at);
}
