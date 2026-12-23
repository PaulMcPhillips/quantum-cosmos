in vec3 vCol;
out vec4 o;

void main() {
    vec2 c = gl_PointCoord * 2. - 1.;
    float r = dot(c, c);
    o = vec4(vCol * exp(-r * 3.5) * max(1. - r, 0.), 0.);
}
