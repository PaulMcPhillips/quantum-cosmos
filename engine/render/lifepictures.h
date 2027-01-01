// The pictures of the life-forms in one large texture (an "atlas").
//
// The files hold flat, black outlines. This class makes round bodies of them: it solves the Poisson equation
// inside of each outline, as for a soap film with air below it. The slope of this film is the direction of
// the surface, and the shader uses it for the light. Background threads do this work.
#pragma once
#include "render.h"
#include <atomic>
#include <mutex>
#include <thread>

namespace qc {
class LifePictures {
public:
    struct Entry {
        std::string file; // without ".png"
        bool fill = false;
        vec4 uv{0};       // place in the atlas: x, y, width, height
        float aspect = 1; // width / height
        glm::ivec4 box{0};
    };

    LifePictures(const std::string &folder, std::vector<std::pair<std::string, bool>> files);
    ~LifePictures();
    LifePictures(const LifePictures &) = delete;

    void pump(); // copies the finished pictures to the GPU

    bool complete() const { return shown == int(entries.size()); }

    const Entry *find(const std::string &file) const;
    GLuint texture = 0;

    // A picture with its own colours. 0 = there is no such file
    static GLuint colourPicture(const std::string &file);

private:
    struct Done {
        int index;
        std::vector<uint8_t> pixels;
    };

    std::string folder;
    std::vector<Entry> entries;
    std::map<std::string, int> at;
    std::vector<std::thread> workers;
    std::atomic<int> next{0};
    std::atomic<bool> stop{false};
    std::mutex lock;
    std::vector<Done> done;
    int shown = 0;
    void work();
};
} // namespace qc
