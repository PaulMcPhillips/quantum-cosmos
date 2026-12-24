#include "crowd.h"
#include <algorithm>

namespace qc {
Crowd::Crowd() {
    for (GLuint *b :
         {&ballB, &lookB, &recordB, &commandB, &kindB, &bodyB, &nodeB, &letterB, &ringB[0], &ringB[1]})
        glCreateBuffers(1, b);
    glCreateVertexArrays(1, &vao); // empty: the vertex shader reads all data from the buffers itself
    // The picture of the lamp: only a depth map. "Compare" gives a soft mean of 4 tests for each read.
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
    glCreateTextures(GL_TEXTURE_2D, 2, fullT);
    std::vector<uint8_t> none(fullW * fullH, 0);
    for (int i = 0; i < 2; ++i) {
        glTextureStorage2D(fullT[i], 1, GL_R8, fullW, fullH);
        glTextureParameteri(fullT[i], GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTextureParameteri(fullT[i], GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTextureParameteri(fullT[i], GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTextureParameteri(fullT[i], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        full(i, none);
    }
}

int Crowd::add(const Biomolecule &m, vec3 colour, vec3 nucleic, float start, float from, int room) {
    KindInfo k{};
    k.shape = {m.radius, start, from, 0};
    k.a = vec4(colour, 1);
    k.b = vec4(nucleic, 1);
    for (int l = 0; l < Biomolecule::levels; ++l) {
        firstBall.push_back(int(ball.size()));
        for (auto &b : m.beads[l]) {
            ball.push_back(vec4(b.pos, b.radius));
            look_.push_back(uint32_t(b.element) | uint32_t(b.chain) << 8 | uint32_t(b.kind) << 16 |
                            uint32_t(b.shade) << 24);
        }
        k.level[l][1] = uint32_t(m.beads[l].size());
        k.level[l][2] = uint32_t(room);
    }
    kinds.push_back(k);
    return int(kinds.size()) - 1;
}

void Crowd::clear() {
    kinds.clear();
    ball.clear();
    look_.clear();
    firstBall.clear();
    skins.clear();
    bodyCount = nodeCount = 0;
}

void Crowd::ready() {
    // Only few molecules are near enough for the exact levels. Thus these lists can be shorter, but a list
    // that is too short makes molecules disappear. The numbers are the largest number of molecules that can
    // have this size in a picture at the same time.
    uint32_t first = 0;
    for (auto &k : kinds) {
        const uint32_t most[5] = {24000, 60000, 400000, 1500000, 3000000};
        for (int l = 0; l < 5; ++l) {
            k.level[l][2] = std::min(k.level[l][2], most[l]);
            k.level[l][0] = first;
            first += k.level[l][2];
        }
    }
    glNamedBufferData(ballB, ball.size() * sizeof(vec4), ball.data(), GL_STATIC_DRAW);
    glNamedBufferData(lookB, look_.size() * 4, look_.data(), GL_STATIC_DRAW);
    glNamedBufferData(kindB, kinds.size() * sizeof(KindInfo), kinds.data(), GL_STATIC_DRAW);
    glNamedBufferData(recordB, size_t(first) * 32, nullptr, GL_DYNAMIC_COPY);
    glNamedBufferData(commandB, kinds.size() * 5 * 16, nullptr, GL_DYNAMIC_COPY);
}

// Copies n elements to a buffer. The buffer only grows.
static void send(GLuint buffer, size_t &room, const void *data, size_t n, size_t size) {
    if (!n) return;
    if (n > room) {
        room = n * 5 / 4;
        glNamedBufferData(buffer, room * size, nullptr, GL_STREAM_DRAW);
    }
    glNamedBufferSubData(buffer, 0, n * size, data);
}

void Crowd::bodies(const std::vector<CrowdBody> &b) {
    bodyCount = b.size();
    send(bodyB, bodyRoom, b.data(), b.size(), sizeof(CrowdBody));
}

void Crowd::dna(const std::vector<CrowdNode> &n, int firstPair, int piece) {
    if (!letterCount) { // the genome does not change
        auto &g = smallestGenome();
        letterCount = int(g.letter.size());
        std::vector<uint32_t> bits((g.letter.size() + 15) / 16, 0);
        for (size_t i = 0; i < g.letter.size(); ++i) bits[i >> 4] |= uint32_t(g.letter[i]) << (2 * (i & 15));
        glNamedBufferData(letterB, bits.size() * 4, bits.data(), GL_STATIC_DRAW);
    }
    pairKind = firstPair;
    pieceKind = piece;
    nodeCount = n.size();
    send(nodeB, nodeRoom, n.data(), n.size(), sizeof(CrowdNode));
}

void Crowd::membrane(const std::vector<CrowdMembrane> &m, int firstFat) {
    skins = m;
    fatKind = firstFat;
    for (size_t i = 0; i < skins.size() && i < 2; ++i)
        glNamedBufferData(ringB[i], skins[i].ring.size() * sizeof(vec4), skins[i].ring.data(),
                          GL_STREAM_DRAW);
}

void Crowd::full(int layer, const std::vector<uint8_t> &places) {
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTextureSubImage2D(fullT[layer], 0, 0, 0, fullW, fullH, GL_RED, GL_UNSIGNED_BYTE, places.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

// Runs the compute shaders. The lists then have all molecules that the "eye" sees. The eye is the camera or
// the lamp.
void Crowd::collect(const CrowdLook &look, vec3 x, vec3 y, vec3 z, vec2 tan, vec2 mid, bool lamp,
                    float pixels, float detail, vec3 origin) {
    std::vector<uint32_t> empty; // number of vertices, number of instances, first vertex, first instance
    for (size_t i = 0; i < kinds.size() * 5; ++i) empty.insert(empty.end(), {0, 1, 0, 0});
    glNamedBufferSubData(commandB, 0, empty.size() * 4, empty.data());
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, recordB);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, commandB);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 5, kindB);
    auto common = [&](Shader &s) {
        s.use();
        s.set("uX", x);
        s.set("uY", y);
        s.set("uZ", z);
        s.set("uTan", tan);
        s.set("uMid", mid);
        s.set("uLamp", int(lamp));
        s.set("uPixels", pixels);
        s.set("uDetail", detail);
        s.set("uOrigin", origin);
        s.set("uCut", look.cut);
        s.set("uBuild", look.build);
    };
    if (bodyCount) {
        common(bodyC);
        bodyC.set("uCount", int(bodyCount));
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, bodyB);
        glDispatchCompute(GLuint(bodyCount + 127) / 128, 1, 1);
    }
    if (nodeCount) {
        common(dnaC);
        dnaC.set("uCount", int(nodeCount));
        dnaC.set("uLetters", letterCount);
        dnaC.set("uPair", pairKind);
        dnaC.set("uPiece", pieceKind);
        dnaC.set("uMark", glm::ivec2(look.markFirst, look.markLast));
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, nodeB);
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 7, letterB);
        glDispatchCompute(GLuint(nodeCount + 63) / 64, 1, 1);
    }
    if (look.closed > 0)
        for (size_t i = 0; i < skins.size() && i < 2; ++i) {
            common(fatC);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 6, ringB[i]);
            glBindTextureUnit(0, fullT[i]);
            fatC.set("uFirst", fatKind);
            fatC.set("uMoment", look.moment);
            fatC.set("uClosed", look.closed);
            fatC.set("uShift", vec3(skins[i].shift));
            for (int side = 0; side < 2; ++side) {
                double n = side ? skins[i].inner : skins[i].outer;
                fatC.set("uFats", float(n));
                fatC.set("uTotal", float(n));
                fatC.set("uSide", side ? -1.f : 1.f);
                GLuint groups = GLuint(n + 127) / 128;
                glDispatchCompute(std::min(groups, 65535u), groups / 65535 + 1, 1);
            }
        }
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_COMMAND_BARRIER_BIT);
}

// Draws all lists with one shader.
void Crowd::pass(Shader &s, const CrowdLook &look) {
    s.set("uSlice", look.slice);
    glBindVertexArray(vao);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, ballB);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, lookB);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, commandB);
    for (size_t k = 0; k < kinds.size(); ++k)
        for (int l = 0; l < 5; ++l) {
            auto *q = kinds[k].level[l];
            if (!q[1]) continue;
            s.set("uRecord", int(q[0]));
            s.set("uRecords", int(q[2]));
            s.set("uBall", firstBall[k * 5 + l]);
            s.set("uBalls", int(q[1]));
            s.set("uColourA", kinds[k].a);
            s.set("uColourB", kinds[k].b);
            glDrawArraysIndirect(GL_POINTS, (const void *)((k * 5 + l) * 16));
        }
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
}

void Crowd::draw(const View &v, const CrowdLook &look, GLuint target, int w, int h) {
    vec3 origin = v.rel(look.origin), focus = v.rel(look.focus);
    // The lamp is above the camera, on its right side. Its axes: z points to the lamp.
    vec3 z = glm::normalize(v.right * .55f + v.up * .8f - v.fwd * .55f),
         x = glm::normalize(glm::cross(v.up, z)), y = glm::cross(z, x);
    glm::mat3 axes = glm::transpose(glm::mat3(x, y, z)); // GLM and GLSL store columns, but we need rows
    vec4 box(glm::dot(x, focus), glm::dot(y, focus), glm::dot(z, focus), 1 / look.reach);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(1);
    if (look.shade > 0) {
        float pixels = shadowSize * .5f / look.reach;
        collect(look, x, y, z, vec2(look.reach), vec2(box), true, pixels, 1.5f, origin);
        glBindFramebuffer(GL_FRAMEBUFFER, shadowF);
        glViewport(0, 0, shadowSize, shadowSize);
        glClear(GL_DEPTH_BUFFER_BIT);
        shadowS.use();
        shadowS.set("uLamp", 1);
        shadowS.set("uPixels", pixels);
        shadowS.set("uLampAxes", axes);
        shadowS.set("uLampBox", box);
        shadowS.set("uOrigin", origin);
        pass(shadowS, look);
        glBindFramebuffer(GL_FRAMEBUFFER, target);
        glViewport(0, 0, w, h);
    }
    float pixels = h * .5f / v.tanHalf;
    collect(look, v.right, v.up, v.fwd, vec2(v.tanHalf * v.aspect(), v.tanHalf), vec2(0), false, pixels,
            look.detail, origin);
    drawS.use();
    drawS.set("uLamp", 0);
    drawS.set("uPixels", pixels);
    drawS.set("uElements", look.elements);
    drawS.set("uLampAxes", axes);
    drawS.set("uLampBox", box);
    drawS.set("uOrigin", origin);
    drawS.set("uShade", look.shade);
    drawS.set("uFog", look.fog);
    drawS.set("uFogStart", look.fogStart);
    glBindTextureUnit(1, shadowT);
    pass(drawS, look);
}
} // namespace qc
