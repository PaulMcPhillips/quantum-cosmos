#include "quality.h"
#include "widgets.h"
#include <cstdio>

namespace qc::ui {

// The names of the five levels, in the order the user sees them.
static const std::vector<std::string> kNames = {"Lowest", "Low", "Medium", "High", "Highest"};

bool qualityPanel(Quality &q, double fps) {
    bool changed = false;
    heading("Picture quality");
    // What the program is doing now. The frame rate is the number that matters, thus it comes first.
    field("Frames each second", (std::to_string(int(fps + .5))).c_str(),
          fps < q.floorFps ? col::warn : col::text);
    field("Level", kNames[std::clamp(q.level, 0, 4)].c_str());
    if (q.lowered)
        field("Lowered", (std::to_string(q.lowered) + (q.lowered == 1 ? " time" : " times")).c_str(),
              col::soft);

    // The automatic part. Off by choice, for a person who would rather hold one level and see what
    // the machine does with it.
    changed |= toggle("Choose for me", &q.automatic,
                      "Lowers the quality when the frames come too slowly, and raises it again when "
                      "there is room. Turn it off to hold one level.",
                      "quality");
    if (q.automatic) {
        changed |= sliderInt("Highest allowed", &q.most, 0, 4,
                             "The automatic part never goes above this level.");
        changed |= slider("Lower below", &q.floorFps, 10, 60, "%.0f fps",
                          "The level falls when the frame rate stays under this.");
        changed |= slider("Raise above", &q.easeFps, 20, 144, "%.0f fps",
                          "The level rises again when the frame rate stays over this.");
        if (q.easeFps < q.floorFps + 5) q.easeFps = q.floorFps + 5; // they must not cross
    } else {
        ImGui::TextUnformatted("Hold this level");
        help("The levels below High draw the picture with fewer pixels and make the weather of a planet less "
             "fine. High and Highest look the same. The weather runs on when you change the level.",
             "quality");
        int level = q.level;
        if (segmented("##Hold this level", &level, kNames)) {
            q.level = level;
            changed = true;
        }
    }
    return changed;
}

std::string qualityLine(const Quality &q, double fps) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%s, %d fps", kNames[std::clamp(q.level, 0, 4)].c_str(),
                  int(fps + .5));
    return buf;
}

} // namespace qc::ui
