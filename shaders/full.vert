// One triangle that covers the full screen.
out vec2 vUv;

void main() {
    vUv = vec2(gl_VertexID == 1 ? 2. : 0., gl_VertexID == 2 ? 2. : 0.);
    gl_Position = vec4(vUv * 2. - 1., 0., 1.);
}
