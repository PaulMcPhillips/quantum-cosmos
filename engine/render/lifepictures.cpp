#include "lifepictures.h"
#include "stb_image.h"
#include <numeric>

namespace qc {
constexpr int kLongest = 300; // longest side of a picture in the atlas
constexpr int kWide = 4096;   // width of the atlas
constexpr int kGap = 8;       // free pixels between two pictures. The smaller levels of the texture need them

LifePictures::LifePictures(const std::string &dir, std::vector<std::pair<std::string, bool>> files)
    : folder(dir) {
    for (auto &[file, fill] : files) {
        int w = 0, h = 0, n = 0;
        if (at.count(file) || !stbi_info((folder + "/" + file + ".png").c_str(), &w, &h, &n)) continue;
        const float s = float(kLongest) / std::max(w, h);
        Entry e;
        e.file = file, e.fill = fill, e.aspect = float(w) / h;
        e.box = {0, 0, std::max(1, int(w * s)), std::max(1, int(h * s))};
        at[file] = int(entries.size());
        entries.push_back(e);
    }
    // ---- a place for each picture: in rows, the highest ones first
    std::vector<int> order(entries.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return entries[a].box.w > entries[b].box.w; });
    int x = kGap, y = kGap, row = 0;
    for (int i : order) {
        auto &b = entries[i].box;
        if (x + b.z + kGap > kWide) x = kGap, y += row + kGap, row = 0;
        b.x = x, b.y = y;
        x += b.z + kGap;
        row = std::max(row, b.w);
    }
    const int high = (y + row + kGap + 63) / 64 * 64;
    for (auto &e : entries)
        e.uv = vec4(float(e.box.x) / kWide, float(e.box.y) / high, float(e.box.z) / kWide,
                    float(e.box.w) / high);
    glCreateTextures(GL_TEXTURE_2D, 1, &texture);
    glTextureStorage2D(texture, 6, GL_RGBA8, kWide, high);
    const uint8_t none[4] = {128, 128, 0, 0};
    for (int l = 0; l < 6; ++l) glClearTexImage(texture, l, GL_RGBA, GL_UNSIGNED_BYTE, none);
    glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    const int n = std::clamp(int(std::thread::hardware_concurrency()) / 2, 1, 6);
    for (int i = 0; i < n; ++i) workers.emplace_back([this] { work(); });
}

LifePictures::~LifePictures() {
    stop = true;
    for (auto &w : workers) w.join();
    glDeleteTextures(1, &texture);
}

const LifePictures::Entry *LifePictures::find(const std::string &file) const {
    const auto i = at.find(file);
    return i == at.end() ? nullptr : &entries[i->second];
}

// Solves "the sum of the second slopes = -1" inside of the outline, with 0 outside. First on a coarse grid,
// then on finer ones: the coarse result is a good start, thus each grid needs only a few rounds.
static std::vector<float> inflate(const std::vector<float> &mask, int w, int h) {
    if (w < 12 || h < 12) {
        std::vector<float> u(size_t(w) * h, 0.f);
        for (int round = 0; round < 60; ++round)
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    if (mask[size_t(y) * w + x] < .5f) continue;
                    auto at = [&](int i, int j) {
                        return i < 0 || j < 0 || i >= w || j >= h ? 0.f : u[size_t(j) * w + i];
                    };
                    u[size_t(y) * w + x] =
                        .25f * (at(x - 1, y) + at(x + 1, y) + at(x, y - 1) + at(x, y + 1) + 1);
                }
        return u;
    }
    const int W = (w + 1) / 2, H = (h + 1) / 2;
    std::vector<float> small(size_t(W) * H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const int a = std::min(2 * x + 1, w - 1), b = std::min(2 * y + 1, h - 1);
            small[size_t(y) * W + x] = .25f * (mask[size_t(2 * y) * w + 2 * x] + mask[size_t(2 * y) * w + a] +
                                               mask[size_t(b) * w + 2 * x] + mask[size_t(b) * w + a]);
        }
    const auto coarse = inflate(small, W, H);
    std::vector<float> u(size_t(w) * h, 0.f);
    for (int y = 0; y < h; ++y)
        // One step is now half as long, thus the height in steps is 4 times as large
        for (int x = 0; x < w; ++x)
            if (mask[size_t(y) * w + x] >= .5f) u[size_t(y) * w + x] = 4 * coarse[size_t(y / 2) * W + x / 2];
    for (int round = 0; round < 14; ++round)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const size_t i = size_t(y) * w + x;
                if (mask[i] < .5f) continue;
                const float s = (x ? u[i - 1] : 0) + (x + 1 < w ? u[i + 1] : 0) + (y ? u[i - w] : 0) +
                                (y + 1 < h ? u[i + w] : 0);
                u[i] = .25f * (s + 1);
            }
    return u;
}

void LifePictures::work() {
    for (int index; !stop && (index = next++) < int(entries.size());) {
        const Entry &e = entries[index];
        const int w = e.box.z, h = e.box.w;
        int W = 0, H = 0, n = 0;
        uint8_t *px = stbi_load((folder + "/" + e.file + ".png").c_str(), &W, &H, &n, 2); // grey and opacity
        std::vector<float> mask(size_t(w) * h), ink(size_t(w) * h);
        if (px) {
            // Make it smaller: the mean of all pixels below the new one
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    const int x0 = x * W / w, x1 = std::max(x0 + 1, (x + 1) * W / w), y0 = y * H / h,
                              y1 = std::max(y0 + 1, (y + 1) * H / h);
                    float a = 0, g = 0;
                    for (int j = y0; j < y1; ++j)
                        for (int i = x0; i < x1; ++i) {
                            const uint8_t *p = px + 2 * (size_t(j) * W + i);
                            a += p[1];
                            g += float(p[0]) * p[1] / 255;
                        }
                    const float all = 255.f * (x1 - x0) * (y1 - y0);
                    mask[size_t(y) * w + x] = a / all;
                    ink[size_t(y) * w + x] = a > 0 ? g / a : 0;
                }
            stbi_image_free(px);
        }
        if (e.fill) {
            // Holes that have no way to the border belong to the body. They become light marks.
            std::vector<uint8_t> outside(size_t(w) * h, 0);
            std::vector<int> open;
            auto visit = [&](int x, int y) {
                if (x < 0 || y < 0 || x >= w || y >= h) return;
                const int i = y * w + x;
                if (outside[i] || mask[i] > .5f) return;
                outside[i] = 1;
                open.push_back(i);
            };
            for (int x = 0; x < w; ++x) visit(x, 0), visit(x, h - 1);
            for (int y = 0; y < h; ++y) visit(0, y), visit(w - 1, y);
            while (!open.empty()) {
                const int i = open.back();
                open.pop_back();
                visit(i % w - 1, i / w), visit(i % w + 1, i / w), visit(i % w, i / w - 1),
                    visit(i % w, i / w + 1);
            }
            for (int i = 0; i < w * h; ++i) {
                bool edge = outside[i]; // the soft edge of the outline stays as it is
                if (!edge)
                    for (int d : {-1, 1, -w, w})
                        if (i + d >= 0 && i + d < w * h && outside[i + d]) edge = true;
                if (!edge) ink[i] = std::max(ink[i], .55f * (1 - mask[i])), mask[i] = 1;
            }
        }
        const auto u = inflate(mask, w, h);
        Done d{index, std::vector<uint8_t>(size_t(w) * h * 4)};
        auto high = [&](int x, int y) { // the height of the body at this place
            x = std::clamp(x, 0, w - 1), y = std::clamp(y, 0, h - 1);
            return std::sqrt(4 * u[size_t(y) * w + x]);
        };
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const size_t i = size_t(y) * w + x;
                vec3 q(high(x - 1, y) - high(x + 1, y), high(x, y + 1) - high(x, y - 1), 2.6f);
                q = glm::normalize(q);
                d.pixels[4 * i] = uint8_t(q.x * 127 + 128);
                d.pixels[4 * i + 1] = uint8_t(q.y * 127 + 128);
                d.pixels[4 * i + 2] = uint8_t(std::min(mask[i], 1.f) * 255);
                d.pixels[4 * i + 3] = uint8_t(std::min(ink[i], 1.f) * 255 * std::min(1.f, mask[i] * 2));
            }
        std::lock_guard g(lock);
        done.push_back(std::move(d));
    }
}

GLuint LifePictures::colourPicture(const std::string &file) {
    int w = 0, h = 0, n = 0;
    uint8_t *px = stbi_load(file.c_str(), &w, &h, &n, 4);
    if (!px) return 0;
    GLuint t = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &t);
    glTextureStorage2D(t, 6, GL_RGBA8, w, h);
    glTextureSubImage2D(t, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    stbi_image_free(px);
    glGenerateTextureMipmap(t);
    glTextureParameteri(t, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTextureParameteri(t, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    for (GLenum side : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTextureParameteri(t, side, GL_CLAMP_TO_EDGE);
    return t;
}

void LifePictures::pump() {
    if (complete()) return;
    std::vector<Done> now;
    {
        std::lock_guard g(lock);
        now.swap(done);
    }
    if (now.empty()) return;
    for (auto &d : now) {
        const auto &b = entries[d.index].box;
        glTextureSubImage2D(texture, 0, b.x, b.y, b.z, b.w, GL_RGBA, GL_UNSIGNED_BYTE, d.pixels.data());
    }
    shown += int(now.size());
    glGenerateTextureMipmap(texture);
}
} // namespace qc
