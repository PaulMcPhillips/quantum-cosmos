#include "common.glsl"
uniform vec3 uCentre;
uniform float uOuter, uUnit; // in planet radii, relative to the camera
out vec3 vP;

void main() {
    vec2 c = vec2(gl_VertexID & 1, gl_VertexID >> 1) * 2. - 1.;
    float d = length(uCentre);
    if (d < uOuter * 1.15) {
        vP = pixelRay(c);
        vP /= dot(vP, uFwd.xyz);
        gl_Position = vec4(c, 1., 1.);
        return;
    } // the camera is near: use the full screen
    vec3 z = uCentre / d, x = normalize(cross(z, abs(z.z) < .9 ? vec3(0, 0, 1) : vec3(1, 0, 0))),
         y = cross(z, x);
    float s = uOuter * d / sqrt(d * d - uOuter * uOuter);
    vP = uCentre + (x * c.x + y * c.y) * s;
    gl_Position = uViewProj * vec4(vP * uUnit, 1.);
}
