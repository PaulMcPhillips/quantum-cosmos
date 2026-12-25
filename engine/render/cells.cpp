#include "cells.h"
#include <algorithm>

namespace qc {
Cells::Cells() {
    glCreateBuffers(1, &cellB);
    glCreateBuffers(1, &wallB);
    glCreateVertexArrays(1, &vao); // empty: the vertex shader reads the buffers itself
    glCreateTextures(GL_TEXTURE_2D, 1, &shadowT);
    glTextureStorage2D(shadowT, 1, GL_DEPTH_COMPONENT32F, shadowSize, shadowSize);
    glTextureParameteri(shadowT, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(shadowT, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(shadowT, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(shadowT, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTextureParameteri(shadowT, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTextureParameteri(shadowT, GL_TEXTURE_COMPARE_FUNC, GL_GEQUAL);
    glCreateFramebuffers(1, &shadowF);
    glNamedFramebufferTexture(shadowF, GL_DEPTH_ATTACHMENT, shadowT, 0);
}

// All points on the wall have the same "power" for both balls: distance^2 - radius^2. For equal balls, this
// is the middle between them.
vec4 Cells::wall(vec3 d, float a, float b) {
    const float l = glm::length(d);
    return vec4(d / l, (l * l + a * a - b * b) / (2 * l));
}

// The mean size of a cell on the screen, in pixels, turned into the strength of the melt. A sample of
// about 500 cells is enough: the result only drives a smooth fade, and a few percent of error in the mean
// cannot be seen.
float Cells::meltAt(const View &v, dvec3 origin, const std::vector<CellBody> &cells) {
    if (cells.empty()) return 0;
    const vec3 eye = -v.rel(origin); // the camera, in the same frame as CellBody::pos
    const int n = int(cells.size()), step = std::max(1, n / 512);
    double sum = 0;
    int count = 0;
    for (int i = 0; i < n; i += step) {
        const float d = glm::distance(cells[i].pos, eye);
        if (d < 1e-6f) continue;
        sum += v.pixels(cells[i].radius, d);
        ++count;
    }
    if (!count) return 0;
    return meltStrength(float(sum / count));
}

void Cells::melt(std::vector<CellBody> &cells, const std::vector<uint8_t> &kind, float m) {
    if (m <= 0 || cells.empty()) return;
    constexpr int kinds = 64;
    const bool byKind = kind.size() == cells.size();
    vec3 mean[kinds] = {};
    float weight[kinds] = {};
    if (byKind) { // the mean colour of each group
        for (size_t i = 0; i < cells.size(); ++i) {
            const int k = kind[i] & (kinds - 1);
            mean[k] += vec3(cells[i].colour);
            weight[k] += 1;
        }
        for (int k = 0; k < kinds; ++k)
            if (weight[k] > 0) mean[k] /= weight[k];
    }
    // Each cell grows until it touches its neighbours. The walls cut the parts that overlap, thus the
    // body does not become fat: only the holes between the cells close.
    const float grow = 1 + .65f * m;
    for (size_t i = 0; i < cells.size(); ++i) {
        auto &c = cells[i];
        c.radius *= grow;
        if (byKind) c.colour = vec4(glm::mix(vec3(c.colour), mean[kind[i] & (kinds - 1)], m), c.colour.a);
        // A nucleus of less than one pixel is a speck of noise, not a part of a cell. It fades with the
        // melt, and a full sheet of tissue shows none.
        c.colour.a *= 1 - m;
        c.nucleus.w *= 1 - m;
    }
}

// Copies n elements to a buffer. The buffer only grows.
static void send(GLuint buffer, size_t &room, const void *data, size_t n, size_t size) {
    if (n > room || !room) {
        room = std::max<size_t>(64, n * 3 / 2);
        glNamedBufferData(buffer, room * size, nullptr, GL_STREAM_DRAW);
    }
    if (n) glNamedBufferSubData(buffer, 0, n * size, data);
}

void Cells::draw(const View &v, const std::vector<CellBody> &cells, const std::vector<vec4> &walls,
                 const CellsLook &look, GLuint target, int w, int h) {
    if (cells.empty()) return;
    // The near cells first: they hide most of the other cells, and the graphics card then skips the hidden
    // pixels.
    const vec3 eye = -v.rel(look.origin);
    static std::vector<std::pair<float, uint32_t>> order;
    static std::vector<CellBody> sorted;
    order.clear();
    for (uint32_t i = 0; i < cells.size(); ++i) {
        const vec3 d = cells[i].pos - eye;
        order.push_back({glm::dot(d, d), i});
    }
    std::sort(order.begin(), order.end());
    sorted.clear();
    for (auto &[d, i] : order) sorted.push_back(cells[i]);
    send(cellB, cellRoom, sorted.data(), sorted.size(), sizeof(CellBody));
    send(wallB, wallRoom, walls.data(), walls.size(), sizeof(vec4));
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, cellB);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, wallB);
    glBindVertexArray(vao);
    const vec3 origin = v.rel(look.origin), focus = v.rel(look.focus);
    // The lamp is above the camera, on its right side. The same lamp is in the shader.
    const vec3 z = glm::normalize(v.right * .5f + v.up * .8f - v.fwd * .6f),
               x = glm::normalize(glm::cross(v.up, z)), y = glm::cross(z, x);
    const glm::mat3 axes = glm::transpose(glm::mat3(x, y, z));
    const vec4 box(glm::dot(x, focus), glm::dot(y, focus), glm::dot(z, focus), 1 / look.reach);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(1);
    auto common = [&](Shader &s, int lamp) {
        s.use();
        s.set("uLamp", lamp);
        s.set("uOrigin", origin);
        s.set("uCut", look.cut);
        s.set("uLampAxes", axes);
        s.set("uLampBox", box);
        s.set("uClear", look.clear);
    };
    if (look.shade > 0) {
        glBindFramebuffer(GL_FRAMEBUFFER, shadowF);
        glViewport(0, 0, shadowSize, shadowSize);
        glClear(GL_DEPTH_BUFFER_BIT);
        common(shadow, 1);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, GLsizei(cells.size()));
        glBindFramebuffer(GL_FRAMEBUFFER, target);
        glViewport(0, 0, w, h);
    }
    common(body, 0);
    body.set("uShade", look.shade);
    glBindTextureUnit(1, shadowT);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, GLsizei(cells.size()));
}
} // namespace qc
