// The picture of the lamp has only the distance of the nearest surface.
void main() {
    vec2 q = gl_PointCoord * 2. - 1.;
    if (dot(q, q) > 1.) discard;
}
