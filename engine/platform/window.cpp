#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include "window.h"
#include "processor.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cstdio>
#include <vector>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../../third_party/stb_image_write.h"
#ifdef _WIN32 // laptops with two GPUs: ask the driver for the fast one
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

namespace qc {
void messageBox(const char *title, const char *text) {
    printf("%s\n", text);
#ifdef _WIN32
    MessageBoxA(nullptr, text, title, MB_ICONERROR);
#endif
}

bool Window::open(const Options &o) {
    // processor.cpp has looked at the processor already, before main(). This line only makes sure that the
    // linker takes that file into the program.
    if (!processorFits()) return false;
    // After a double click, Windows closes the command window together with the program. Thus the reason must
    // stand in a window of its own. A test has no user, and it only prints the reason.
    auto fail = [&](const char *why) {
        o.hidden ? void(printf("%s\n", why)) : messageBox(o.title, why);
        return false;
    };
    if (!glfwInit()) return fail("This program cannot open a window. GLFW did not start.");
    hidden = o.hidden;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_VISIBLE, !hidden);
    if (!hidden) glfwWindowHint(GLFW_MAXIMIZED, 1);
    if (hidden) glfwWindowHint(GLFW_DECORATED, 0);
    win = glfwCreateWindow(o.w, o.h, o.title, nullptr, nullptr);
    if (!win)
        return fail("This program needs a graphics card with OpenGL 4.5. Most cards since 2014 have it.\n\n"
                    "Update the graphics driver. When this does not help, the card is too old.");
    glfwMakeContextCurrent(win);
    glfwSwapInterval(hidden ? 0 : 1);
    if (!loadGl([](const char *n) { return reinterpret_cast<void *>(glfwGetProcAddress(n)); }))
        return fail("The graphics driver does not have all functions of OpenGL 4.5. Update the driver.");
    printf("GPU: %s\n", reinterpret_cast<const char *>(glGetString(GL_RENDERER)));
    glEnable(GL_DEBUG_OUTPUT);
    glDebugMessageCallback(
        [](GLenum, GLenum type, GLuint, GLenum severity, GLsizei, const GLchar *m, const void *user) {
            if (type != GL_DEBUG_TYPE_ERROR && severity != GL_DEBUG_SEVERITY_HIGH) return;
            int &n = *static_cast<int *>(const_cast<void *>(user));
            if (n++ < 12) printf("OpenGL: %s\n", m);
        },
        &errors);
    float sx = 1, sy = 1;
    glfwGetWindowContentScale(win, &sx, &sy);
    scale = o.scale > 0 ? float(std::clamp(o.scale, .5, 4.)) : hidden ? 1 : sx;

    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr; // the program decides what it saves
    // Files from the Explorer. Dear ImGui keeps this function when it installs its own functions.
    glfwSetWindowUserPointer(win, this);
    glfwSetDropCallback(win, [](GLFWwindow *q, int n, const char **files) {
        auto *me = static_cast<Window *>(glfwGetWindowUserPointer(q));
        for (int i = 0; i < n; ++i) me->dropped.push_back(files[i]);
    });
    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init("#version 450");
    menus = true;
    if (hidden) {
        w = o.w;
        h = o.h;
        glCreateFramebuffers(1, &target);
        glCreateTextures(GL_TEXTURE_2D, 1, &texture);
        glTextureStorage2D(texture, 1, GL_RGBA8, w, h);
        glNamedFramebufferTexture(target, GL_COLOR_ATTACHMENT0, texture, 0);
    } else
        glfwGetFramebufferSize(win, &w, &h);
    last = glfwGetTime();
    return true;
}

Window::~Window() {
    if (menus) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
    }
    glfwTerminate();
}

bool Window::closing() const { return glfwWindowShouldClose(win); }

void Window::close(bool yes) { glfwSetWindowShouldClose(win, yes); }

void Window::title(const std::string &text) { glfwSetWindowTitle(win, text.c_str()); }

bool Window::beginFrame() {
    dropped.clear();
    glfwPollEvents();
    const double now = glfwGetTime();
    took = std::max(now - last, 1e-4);
    dt = hidden ? 1 / 60. : std::min(took, .1); // a test must give the same result each time
    last = now;
    fps += ((hidden ? 60 : 1 / took) - fps) * .05;
    if (hidden) return true;
    glfwGetFramebufferSize(win, &w, &h);
    if (w >= 8 && h >= 8) return true;
    glfwWaitEventsTimeout(.1);
    return false;
}

void Window::beginMenus() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    if (hidden) {
        ImGui::GetIO().DisplaySize = {float(w), float(h)};
        ImGui::GetIO().DeltaTime = 1 / 60.f;
    }
}

void Window::endFrame() {
    ImGui::Render();
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, w, h);
    glDisable(GL_DEPTH_TEST);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glDisable(GL_SCISSOR_TEST);
    if (!hidden)
        glfwSwapBuffers(win);
    else
        glFinish(); // without a monitor, nothing else stops the program from sending too many frames
}

// The monitor that shows the largest part of the window. GLFW has no function for this. The result is nullptr
// when the PC has no monitor, for example during a remote session.
static GLFWmonitor *monitorOf(GLFWwindow *win) {
    int x, y, w, h, n = 0, most = 0;
    glfwGetWindowPos(win, &x, &y);
    glfwGetWindowSize(win, &w, &h);
    GLFWmonitor **all = glfwGetMonitors(&n), *best = n ? all[0] : nullptr;
    for (int i = 0; i < n; ++i) {
        const GLFWvidmode *m = glfwGetVideoMode(all[i]);
        if (!m) continue;
        int left, top;
        glfwGetMonitorPos(all[i], &left, &top);
        // the size of the area that the window and the monitor have in common
        int a = std::min(x + w, left + m->width) - std::max(x, left);
        int b = std::min(y + h, top + m->height) - std::max(y, top);
        if (a > 0 && b > 0 && a * b > most) most = a * b, best = all[i];
    }
    return best;
}

bool Window::isFull() const { return glfwGetWindowMonitor(win) != nullptr; }

void Window::fullScreen() {
    if (isFull()) { // the window gets its old place again
        glfwSetWindowMonitor(win, nullptr, x, y, oldW, oldH, 0);
        return;
    }
    GLFWmonitor *m = monitorOf(win);
    const GLFWvidmode *mode = m ? glfwGetVideoMode(m) : nullptr;
    if (!mode) return;
    glfwGetWindowPos(win, &x, &y);
    glfwGetWindowSize(win, &oldW, &oldH);
    glfwSetWindowMonitor(win, m, 0, 0, mode->width, mode->height, mode->refreshRate);
}

void Window::message(const std::string &title, const char *text) {
    if (!hidden) glfwGetFramebufferSize(win, &w, &h);
    if (hidden || w < 8 || h < 8) return;
    beginMenus();
    ImGui::NewFrame();
    auto *d = ImGui::GetForegroundDrawList();
    ImVec2 a = ImGui::CalcTextSize(title.c_str()), b = ImGui::CalcTextSize(text);
    d->AddText({(w - a.x) / 2, h / 2.f - a.y * 1.3f}, IM_COL32(235, 240, 250, 255), title.c_str());
    d->AddText({(w - b.x) / 2, h / 2.f + b.y * .3f}, IM_COL32(150, 165, 190, 255), text);
    const float black[4] = {.02f, .025f, .035f, 1};
    glClearNamedFramebufferfv(target, GL_COLOR, 0, black);
    endFrame();
}

bool Window::save(const std::string &file) const {
    std::vector<unsigned char> px(size_t(w) * h * 3);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    stbi_flip_vertically_on_write(1); // OpenGL starts at the bottom, PNG starts at the top
    if (stbi_write_png(file.c_str(), w, h, 3, px.data(), w * 3)) return true;
    printf("Cannot write %s\n", file.c_str());
    return false;
}

double Window::brightness(int x0, int y0, int bw, int bh) const {
    x0 = std::clamp(x0, 0, w - 1), y0 = std::clamp(y0, 0, h - 1);
    bw = std::clamp(bw, 1, w - x0), bh = std::clamp(bh, 1, h - y0);
    std::vector<unsigned char> px(size_t(bw) * bh * 3);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(x0, h - y0 - bh, bw, bh, GL_RGB, GL_UNSIGNED_BYTE, px.data()); // OpenGL: y goes up
    double sum = 0;
    for (auto c : px) sum += c;
    return sum / px.size() / 255;
}
} // namespace qc
