in vec2 vUv;
out vec4 o;
layout(binding = 0) uniform sampler2D uTex;

void main() { o = texture(uTex, vUv); }
