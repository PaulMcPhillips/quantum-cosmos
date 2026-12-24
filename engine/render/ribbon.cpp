#include "ribbon.h"
#include <algorithm>

namespace qc {
void Ribbon::add(const std::vector<Node> &chain, const View &v, double dt) {
    const int n = int(chain.size());
    if (n < 4) return;
    // ---- The size of the ribbon at each amino acid. A strand ends with an arrow head.
    if (int(size.size()) != n) {
        size.resize(n, vec2(.055f));
        dt = 1; // a new chain gets its size at once
    }
    const float part = float(1 - std::exp(-dt * 7));
    for (int i = 0; i < n; ++i) {
        vec2 want(.058f, .058f);
        if (chain[i].shape == 1) want = {.27f, .055f};
        if (chain[i].shape == 2) {
            want = {.23f, .055f};
            const bool last = i + 1 >= n || chain[i + 1].shape != 2, before = i + 2 >= n || chain[i + 2].shape != 2;
            if (last)
                want = {.06f, .05f};
            else if (before)
                want = {.42f, .055f};
        }
        size[i] += (want - size[i]) * part;
    }
    // ---- Smooth points and directions
    std::vector<vec3> p(n), side(n);
    for (int i = 0; i < n; ++i) {
        const vec3 a = chain[std::max(0, i - 1)].pos, b = chain[i].pos, c = chain[std::min(n - 1, i + 1)].pos;
        // The amino acids of a strand go up and down like a saw. The ribbon goes through the middle.
        p[i] = chain[i].shape == 2 ? (a + 2.f * b + c) * .25f : b;
        side[i] = chain[i].side;
        if (i && glm::dot(side[i], side[i - 1]) < 0) side[i] = -side[i]; // the shortest turn
    }
    for (int k = 0; k < 2; ++k) // two passes of a soft mean remove small jumps
        for (int i = 1; i + 1 < n; ++i) side[i] = glm::normalize(side[i - 1] + 2.f * side[i] + side[i + 1] + vec3(1e-6f));
    // ---- The surface: rings of points along a smooth curve
    const int steps = 7, round = 14;
    struct Ring {
        vec3 mid, w, h; // the half axes of the ellipse
        vec4 colour;
    };

    std::vector<Ring> ring;
    for (int i = 0; i + 1 < n; ++i) {
        const vec3 p0 = p[std::max(0, i - 1)], p1 = p[i], p2 = p[i + 1], p3 = p[std::min(n - 1, i + 2)];
        for (int k = 0; k < steps + (i + 2 == n); ++k) {
            const float t = float(k) / steps, t2 = t * t, t3 = t2 * t;
            // Catmull-Rom curve: it goes exactly through all points
            const vec3 q = .5f * (2.f * p1 + (p2 - p0) * t + (2.f * p0 - 5.f * p1 + 4.f * p2 - p3) * t2 +
                                  (3.f * p1 - p0 - 3.f * p2 + p3) * t3);
            vec3 d = .5f * ((p2 - p0) + 2.f * t * (2.f * p0 - 5.f * p1 + 4.f * p2 - p3) +
                            3.f * t2 * (3.f * p1 - p0 - 3.f * p2 + p3));
            d = glm::normalize(d + vec3(1e-7f));
            vec3 w = side[i] + (side[i + 1] - side[i]) * t;
            w -= d * glm::dot(w, d);
            const float l = glm::length(w);
            w = l > 1e-4f ? w / l : glm::normalize(glm::cross(d, vec3(.31f, .52f, .79f)));
            const vec2 z = size[i] + (size[i + 1] - size[i]) * t;
            const vec3 c = chain[i].colour + (chain[i + 1].colour - chain[i].colour) * t;
            ring.push_back({v.rel(dvec3(q)), w * z.x, glm::cross(d, w) * z.y,
                            vec4(c, chain[i].glow + (chain[i + 1].glow - chain[i].glow) * t)});
        }
    }
    auto corner = [&](const Ring &r, int k) {
        const float a = float(k) / round * 6.2831853f, c = std::cos(a), s = std::sin(a);
        const float W = glm::length(r.w), H = glm::length(r.h);
        // The normal of an ellipse is not parallel to the direction from its middle.
        const vec3 m = glm::normalize(r.w / W * (c / W) + r.h / H * (s / H));
        return Vertex{r.mid + r.w * c + r.h * s, m, r.colour};
    };
    // One strip of triangles for each pair of rings. Two equal points at the start and at the end join the strips.
    std::vector<Vertex> a(round + 1), b(round + 1);
    for (int k = 0; k <= round; ++k) a[k] = corner(ring[0], k);
    for (size_t i = 1; i < ring.size(); ++i) {
        for (int k = 0; k <= round; ++k) b[k] = corner(ring[i], k);
        list.push_back(a[0]);
        for (int k = 0; k <= round; ++k) {
            list.push_back(a[k]);
            list.push_back(b[k]);
        }
        list.push_back(b[round]);
        a.swap(b);
    }
}

void Ribbon::draw() {
    if (list.empty()) return;
    mesh.upload(list.data(), list.size());
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(1);
    glDisable(GL_CULL_FACE);
    shader.use();
    mesh.draw(GL_TRIANGLE_STRIP);
    list.clear();
}
} // namespace qc
