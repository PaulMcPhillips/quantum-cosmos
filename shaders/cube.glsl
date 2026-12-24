// The six faces of a cube map, with the axes that OpenGL defines: right, up, forward.
const vec3 faceR[6] = vec3[6](vec3(0, 0, -1), vec3(0, 0, 1), vec3(1, 0, 0), vec3(1, 0, 0), vec3(1, 0, 0), vec3(-1, 0, 0));
const vec3 faceU[6] = vec3[6](vec3(0, -1, 0), vec3(0, -1, 0), vec3(0, 0, 1), vec3(0, 0, -1), vec3(0, -1, 0), vec3(0, -1, 0));
const vec3 faceF[6] = vec3[6](vec3(1, 0, 0), vec3(-1, 0, 0), vec3(0, 1, 0), vec3(0, -1, 0), vec3(0, 0, 1), vec3(0, 0, -1));

// Position on the screen for a direction p. The camera is in the centre of the cube and looks at one face.
// On this projection, great circles are straight lines. Thus the borders of the triangles are exact.
vec4 onFace(vec3 p, int face) { return vec4(dot(p, faceR[face]), dot(p, faceU[face]), 0., dot(p, faceF[face])); }

// The inverse function: the direction for a place on the face, x and y = -1 to 1.
vec3 faceRay(int face, vec2 xy) { return normalize(faceF[face] + faceR[face] * xy.x + faceU[face] * xy.y); }
