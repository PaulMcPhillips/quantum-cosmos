in vec4 vCol;
in float vSide;
flat in float vW;
out vec4 o;

void main() {
    float a = clamp(vW - abs(vSide), 0., 1.) * vCol.a;
    o = vec4(vCol.rgb * a, a);
}
