in vec2 vC;
flat in vec4 vCol;
out vec4 o;

void main() {
    float r = dot(vC, vC);
    if (r > 1.) discard;
    float g = exp(-r * 5.) * (1. - r);
    o = vec4(vCol.rgb * vCol.a * g, 0.);
}
