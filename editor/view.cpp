// The 3D view of the editor: the picture of the space, the camera, the selection and the handles.
#include "engine/ui/labels.h"
#include "editor.h"
#include <algorithm>

namespace qc {
// Makes the texture for the picture. The view draws into it, and Dear ImGui shows it in the panel.
static void resizeTarget(GLuint &tex, GLuint &fbo, int &w, int &h, int want, int wantH) {
    if (w == want && h == wantH && tex) return;
    if (tex) glDeleteTextures(1, &tex);
    if (fbo) glDeleteFramebuffers(1, &fbo);
    w = std::max(16, want);
    h = std::max(16, wantH);
    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, 1, GL_RGBA8, w, h);
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, tex, 0);
}

void Editor::viewport() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::Begin("View");
    ImGui::PopStyleVar();
    Space *s = space();
    const ImVec2 size = ImGui::GetContentRegionAvail();
    if (!s || size.x < 8 || size.y < 8) {
        ImGui::End();
        return;
    }
    // The pixels of the picture for each pixel of the panel. A low level of the quality draws fewer pixels,
    // and Dear ImGui then makes the picture as large as the panel.
    const float dpi = engine.r.renderScale = float(engine.quality.sharpness());
    resizeTarget(viewTex, viewFbo, viewW, viewH, int(size.x * dpi), int(size.y * dpi));
    // ---- draw the space into the texture
    Renderer &r = engine.r;
    r.resize(viewW, viewH);
    View v = makeView(s->cam, viewW, viewH, s->nearPlane(), float(engine.wall));
    r.vignette = .25f;
    r.contrast = r.saturation = 1;
    r.begin(v, s->background());
    s->draw(v);
    if (showGrid && !s->flat()) {
        // A grid in the plane z = 0. Its width follows the camera, thus it always has about ten lines.
        const double step = std::pow(10., std::floor(std::log10(s->cam.dist * .4)));
        const dvec3 c = s->cam.target;
        const double x0 = std::floor(c.x / step) * step, y0 = std::floor(c.y / step) * step;
        for (int i = -6; i <= 6; ++i) {
            const double x = x0 + i * step, y = y0 + i * step;
            const float fade = .07f * (1 - std::abs(i) / 7.f);
            r.line(v.rel({x, y0 - 6 * step, 0}), v.rel({x, y0 + 6 * step, 0}), {.4f, .6f, 1, fade},
                   {.4f, .6f, 1, fade}, 1.f);
            r.line(v.rel({x0 - 6 * step, y, 0}), v.rel({x0 + 6 * step, y, 0}), {.4f, .6f, 1, fade},
                   {.4f, .6f, 1, fade}, 1.f);
        }
    }
    if (showHandles) drawHandles(v);
    r.flush();
    r.finish(viewW, viewH, viewFbo);
    // ---- show the texture
    const ImVec2 at = ImGui::GetCursorScreenPos();
    viewPos = at;
    viewSize = size;
    ImGui::Image(ImTextureRef(ImTextureID(uintptr_t(viewTex))), size, {0, 1}, {1, 0});
    viewHovered = ImGui::IsItemHovered();
    ImGuiIO &io = ImGui::GetIO();
    viewMouse = vec2((io.MousePos.x - at.x) * dpi, (io.MousePos.y - at.y) * dpi);
    // ---- the names of the objects, above the picture
    ImDrawList *d = ImGui::GetWindowDrawList();
    d->PushClipRect(at, {at.x + size.x, at.y + size.y}, true);
    ui::drawTexts(d, engine.texts, at, 1 / dpi); // the texts of a page, for example of the tree of life
    d->PopClipRect();
    for (auto &l : engine.labels) {
        const ImVec2 p(at.x + l.at.x / dpi, at.y + l.at.y / dpi + l.dy);
        if (p.x < at.x || p.x > at.x + size.x || p.y < at.y || p.y > at.y + size.y) continue;
        d->AddText({p.x + 7 * ui::unit(), p.y - 7 * ui::unit()}, l.colour, l.text.c_str());
    }
    // ---- the mouse
    if (viewHovered) {
        if (io.MouseWheel != 0 && !s->wheel(v, viewMouse, io.MouseWheel, io.KeyCtrl))
            s->cam.wantDist =
                std::clamp(s->cam.wantDist * std::exp(-io.MouseWheel * .17), s->cam.minDist, s->cam.maxDist);
        if (ImGui::IsMouseClicked(0)) {
            // A handle has the first right to the mouse. Else the click selects an object.
            if (dragAxis < 0) {
                const uint32_t hit = s->pick(v, viewMouse);
                if (hit || !io.KeyShift) object = hit;
                if (!hit) s->click(v, viewMouse);
            }
        }
        if (ImGui::IsMouseDoubleClicked(0)) focusOnSelection();
    }
    if (ImGui::IsMouseDragging(1) && (viewHovered || ImGui::IsItemActive())) {
        s->cam.yaw -= io.MouseDelta.x * .005;
        s->cam.pitch = std::clamp(s->cam.pitch + io.MouseDelta.y * .005, -1.55, 1.55);
    }
    // The middle button moves the camera sideways.
    if (ImGui::IsMouseDragging(2) && viewHovered) {
        const double k = s->cam.dist * .0016;
        s->cam.target -= dvec3(v.right) * (io.MouseDelta.x * k) - dvec3(v.up) * (io.MouseDelta.y * k);
    }
    // ---- the information in the corner
    const std::string text = std::string(s->name()) + "   " + s->timeText(s->now());
    d->AddText({at.x + 12 * ui::unit(), at.y + 10 * ui::unit()}, ui::col::soft, text.c_str());
    if (!s->flat()) {
        const std::string ruler = lengthText(s->cam.dist * s->metre());
        d->AddText({at.x + 12 * ui::unit(), at.y + size.y - 24 * ui::unit()}, ui::col::faint,
                   ("width of the view: " + ruler).c_str());
    }
    if (s->busy())
        d->AddText({at.x + size.x - 110 * ui::unit(), at.y + 10 * ui::unit()}, ui::col::warn,
                   "calculating...");
    ImGui::End();
}

// The handles of the selected object: three arrows for the place, and one arrow for the speed.
void Editor::drawHandles(const View &v) {
    Space *s = space();
    if (!s || !object) {
        if (dragAxis >= 0) dragAxis = -1;
        return;
    }
    Spot spot;
    if (!s->spot(object, spot)) return;
    Object *o = s->plan.find(object);
    if (!o) return;
    Renderer &r = engine.r;
    ImGuiIO &io = ImGui::GetIO();
    const double size = glm::distance(v.eye, spot.place) * .085; // the handle keeps its size on the screen
    const dvec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const vec4 colour[3] = {{1, .32f, .3f, 1}, {.35f, .95f, .45f, 1}, {.35f, .6f, 1, 1}};
    // Which handle is under the mouse? The nearest line to the mouse ray wins.
    int over = -1;
    if (viewHovered && dragAxis < 0) {
        float best = 14 * r.renderScale; // pixels of the picture
        for (int i = 0; i < 4; ++i) {
            const dvec3 end = i < 3 ? spot.place + axes[i] * size
                                    : spot.place + glm::normalize(spot.speed + dvec3(1e-12)) * size * 1.5;
            vec2 a, b;
            if (!v.project(spot.place, a) || !v.project(end, b)) continue;
            // Distance from the mouse to the line a-b on the screen
            const vec2 d = b - a;
            const float len = std::max(1e-4f, glm::length(d));
            const float t = std::clamp(glm::dot(viewMouse - a, d) / (len * len), 0.f, 1.f);
            const float gap = glm::distance(viewMouse, a + d * t);
            if (gap < best && (i < 3 || spot.moves)) {
                best = gap;
                over = i;
            }
        }
    }
    if (over >= 0 && ImGui::IsMouseClicked(0)) {
        dragAxis = over;
        dragStart = over < 3 ? o->point("place", dvec3(0)) : o->point("speed", dvec3(0));
        world.mark(over < 3 ? "Move an object" : "Change a speed");
    }
    if (dragAxis >= 0) {
        if (!ImGui::IsMouseDown(0))
            dragAxis = -1;
        else if (io.MouseDelta.x || io.MouseDelta.y) {
            // The mouse moves along the axis on the screen. One pixel is this many units:
            const int i = std::min(dragAxis, 2);
            vec2 a, b;
            if (v.project(spot.place, a) && v.project(spot.place + axes[i] * size, b)) {
                const vec2 d = b - a;
                const float len2 = std::max(1e-6f, glm::dot(d, d));
                const double move =
                    glm::dot(vec2(io.MouseDelta.x, io.MouseDelta.y) * r.renderScale, d) / len2 * size;
                if (dragAxis < 3) {
                    o->point("place", dvec3(0)) += axes[i] * move;
                    record("place", o->point("place", dvec3(0)), object);
                } else {
                    const dvec3 way = glm::normalize(spot.speed + dvec3(1e-12));
                    o->point("speed", dvec3(0)) += way * (move / size * glm::length(spot.speed) * .6);
                    record("speed", o->point("speed", dvec3(0)), object);
                }
                if (s->now() <= s->tMin() + 1e-12) s->start();
                world.dirty = true;
            }
        }
    }
    // Draw the arrows
    for (int i = 0; i < 3; ++i) {
        const bool hot = over == i || dragAxis == i;
        const dvec3 end = spot.place + axes[i] * size;
        r.line(v.rel(spot.place), v.rel(end), colour[i] * (hot ? 1.f : .72f), colour[i] * (hot ? 1.f : .72f),
               hot ? 4.f : 2.6f);
        r.spheres.push_back({v.rel(end), float(size * .045), colour[i], hot ? .8f : .3f});
    }
    if (spot.moves && glm::length(spot.speed) > 0) { // the speed
        const bool hot = over == 3 || dragAxis == 3;
        const dvec3 end = spot.place + glm::normalize(spot.speed) * size * 1.5;
        const vec4 c(1, .85f, .25f, 1);
        r.line(v.rel(spot.place), v.rel(end), c * (hot ? 1.f : .7f), c * (hot ? 1.f : .7f), hot ? 4.f : 2.4f);
        r.spheres.push_back({v.rel(end), float(size * .05), c, hot ? .9f : .35f});
        engine.label(v, end, number(glm::length(spot.speed), 4) + " km/s", ink(255, 215, 90, 220));
    }
}
} // namespace qc
