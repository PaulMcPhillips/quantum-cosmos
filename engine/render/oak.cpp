#include "oak.h"

namespace qc {
Oak::Oak(uint64_t seed) : rng{seed} {
    // ---- The trunk: short and very thick, as in an old oak that stands alone
    const vec4 bark(.115f, .088f, .062f, 1);
    const vec2 fork(-.004f, .082f);
    wood.push_back({{0, -.010f}, {.003f, .02f}, {-.006f, .05f}, fork, .0250f, .0165f, 1, .3f, bark, bark});
    for (float s : {-1.f, -.55f, .5f, 1.f}) // the feet of the roots
        wood.push_back({{s * .010f, .030f},
                        {s * .017f, .012f},
                        {s * .027f, .002f},
                        {s * .050f, -.007f},
                        .0115f,
                        .0016f,
                        1,
                        s,
                        bark * vec4(.9f, .9f, .9f, 1),
                        bark});
    // ---- Five main branches. They start nearly level: an oak is wide because it gets much light.
    const float angle[] = {2.72f, 2.18f, 1.62f, 1.05f, .46f}, length[] = {.088f, .082f, .078f, .084f, .090f};
    for (int i = 0; i < 5; ++i)
        grow(fork + vec2((2 - i) * -.0035f, -.004f * std::abs(i - 2)),
             {std::cos(angle[i]), std::sin(angle[i])}, length[i], i == 2 ? .0105f : .0120f,
             float(rng.range(-.5, .5)), 0);
    std::reverse(wood.begin(), wood.end());
    // ---- The leaves. Each cluster is a small ball, and the clusters together make the crown.
    for (const vec4 &e : ends) {
        const int n = int(46 * e.w / .018f);
        for (int i = 0; i < n; ++i) {
            const vec3 d = vec3(rng.direction()) * float(std::cbrt(rng.uniform()));
            OakLeaf q;
            q.place = vec4(e.x + d.x * e.w * 1.25f, e.y + d.y * e.w * .8f,
                           glm::clamp(e.z * .55f + d.z * .55f, -1.f, 1.f), float(rng.range(.0017, .0028)));
            // The light side: partly of the small ball, partly of the whole crown
            const vec2 crown((q.place.x) / .19f, (q.place.y - .17f) / .12f);
            vec2 n2 = vec2(d.x, d.y) * 1.0f + crown * .34f;
            if (glm::length(n2) > .95f) n2 *= .95f / glm::length(n2);
            q.look = vec4(n2, float(rng.range(-3.14, 3.14)), float(rng.uniform()));
            leaves.push_back(q);
        }
    }
    std::sort(leaves.begin(), leaves.end(), [](auto &a, auto &b) { return a.place.z < b.place.z; });
    while (behind < leaves.size() && leaves[behind].place.z < -.12f) ++behind;
}

// One branch with all that grows on it.
void Oak::grow(vec2 at, vec2 dir, float length, float wide, float depth, int level) {
    const vec2 side(-dir.y, dir.x);
    const float bend = float(rng.range(-.34, .34)); // oak wood is full of turns
    vec2 end = at + dir * length + side * (bend * length * .5f) + vec2(0, .05f * length);
    const vec4 bark = vec4(vec3(.120f, .094f, .066f) * float(rng.range(.8, 1.1)), 1);
    const float thin = wide * (level < 2 ? .62f : .5f);
    wood.push_back({at, at + dir * (length * .35f) - side * (bend * length * .35f),
                    at + dir * (length * .7f) + side * (bend * length * .55f), end, wide, thin, 1,
                    float(rng.uniform()), bark, bark});
    if (level >= 2) ends.push_back(vec4(end, depth, float(rng.range(.013, .021))));
    if (level >= 5) return;
    vec2 on = glm::normalize(end - (at + dir * (length * .7f) + side * (bend * length * .55f)));
    const int n = level < 1 ? 3 : 2 + (rng.uniform() < .55);
    for (int i = 0; i < n; ++i) {
        const float a = ((i + .5f) / n - .5f) * 1.75f + float(rng.range(-.22, .22));
        vec2 d(on.x * std::cos(a) - on.y * std::sin(a), on.x * std::sin(a) + on.y * std::cos(a));
        d.y += d.y < 0 ? .22f : .08f; // it grows to the light
        grow(end, glm::normalize(d), length * float(rng.range(.62, .82)), thin * (i == n / 2 ? .85f : .68f),
             glm::clamp(depth + float(rng.range(-.5, .5)), -1.f, 1.f), level + 1);
    }
    // a small branch in the middle fills the inside of the crown
    if (level >= 1 && rng.uniform() < .7) {
        const float a = rng.uniform() < .5 ? .9f : -.9f;
        vec2 d(dir.x * std::cos(a) - dir.y * std::sin(a), dir.x * std::sin(a) + dir.y * std::cos(a));
        d.y += .1f;
        grow(at + dir * (length * .55f), glm::normalize(d), length * .5f, thin * .5f,
             glm::clamp(depth + float(rng.range(-.7, .7)), -1.f, 1.f), std::max(level + 2, 3));
    }
}
} // namespace qc
