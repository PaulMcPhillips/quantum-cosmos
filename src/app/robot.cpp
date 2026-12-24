#include "robot.h"
#include "../scenes/scene.h"
#include "imgui_internal.h"
#include <chrono>
#include <fstream>
#include <map>
#include <sstream>
#include <thread>

// ---- Dear ImGui calls these functions for each button when "TestEngineHookItems" is true. The library
// defines only their names, thus the program must contain them. They tell the robot where each button is.
struct Seen {
    ImRect box;
    int frame = -1;
};

static std::map<ImGuiID, Seen> boxes;            // position of each item
static std::map<std::string, ImGuiID> itemNames; // name -> item

// Dear ImGui calls this for each item: remember the position of its visible part.
void ImGuiTestEngineHook_ItemAdd(ImGuiContext *c, ImGuiID id, const ImRect &bb, const ImGuiLastItemData *) {
    ImRect b = bb;
    if (c->CurrentWindow) b.ClipWithFull(c->CurrentWindow->ClipRect); // only the visible part
    boxes[id] = {b, c->FrameCount};
}

// Dear ImGui calls this when it knows the name of the item.
void ImGuiTestEngineHook_ItemInfo(ImGuiContext *, ImGuiID id, const char *label, ImGuiItemStatusFlags) {
    if (label) itemNames[label] = id;
}

// The library can write messages here. The robot does not need them.
void ImGuiTestEngineHook_Log(ImGuiContext *, const char *, ...) {}

// The library asks for the name of an item, only for its own debug windows. The robot has no answer.
const char *ImGuiTestEngine_FindItemDebugLabel(ImGuiContext *, ImGuiID) { return nullptr; }

namespace qc {
Robot::~Robot() { ui::record = nullptr; }

// Cuts the text into steps. A step is a verb and its text or numbers.
void Robot::load(const std::string &source) {
    std::string text = source;
    if (std::ifstream f(source); f) {
        std::stringstream s;
        s << f.rdbuf();
        text = s.str();
    }
    // One step for each line, or for each part between two semicolons. "#" starts a comment.
    std::string line;
    auto add = [&] {
        size_t a = line.find_first_not_of(" \t\r"), b = line.find_last_not_of(" \t\r");
        if (a != std::string::npos && line[a] != '#') {
            line = line.substr(a, b - a + 1);
            Step s;
            size_t gap = line.find(' ');
            s.verb = line.substr(0, gap);
            if (gap != std::string::npos) s.text = line.substr(gap + 1);
            if (s.verb == "set") { // the last word is the value
                size_t last = s.text.find_last_of(' ');
                if (last != std::string::npos) {
                    s.x = atof(s.text.c_str() + last);
                    s.text = s.text.substr(0, last);
                }
            } else
                sscanf(s.text.c_str(), "%lf %lf", &s.x, &s.y);
            steps.push_back(s);
        }
        line.clear();
    };
    bool comment = false;
    for (char c : text) {
        if (c == '\n' || (c == ';' && !comment)) {
            add();
            comment = false;
        } else {
            if (c == '#' && line.find_first_not_of(" \t") == std::string::npos) comment = true;
            line += c;
        }
    }
    add();
    count = int(steps.size());
    running = true;
    ImGui::GetCurrentContext()->TestEngineHookItems = true;
    ui::record = &rows;
}

// Counts and prints an error. The robot then continues with the next step.
void Robot::fail(const Step &s, const char *why) {
    ++errors;
    printf("Robot: \"%s %s\": %s\n", s.verb.c_str(), s.text.c_str(), why);
}

// Finds a visible item. The names in the program can have more text after "##", which is not visible.
static const Seen *findItem(const std::string &name) {
    int now = ImGui::GetCurrentContext()->FrameCount;
    const Seen *best = nullptr;
    auto visible = [&](const Seen &s) {
        return s.frame >= now - 1 && s.box.GetHeight() >= 6 && s.box.GetWidth() >= 6;
    };
    // The library does not report the names of list boxes. But their number is a hash of the name and the
    // window, thus the robot can calculate it.
    if (auto *panel = ImGui::FindWindowByName("panel"))
        for (auto &n : {name, "##" + name})
            if (auto b = boxes.find(panel->GetID(n.c_str())); b != boxes.end() && visible(b->second))
                return &b->second;
    // On a page of a tab bar, the hash starts with the number of the tab.
    for (auto &[label, id] : itemNames)
        for (auto &n : {name, "##" + name})
            if (auto b = boxes.find(ImHashStr(n.c_str(), 0, id)); b != boxes.end() && visible(b->second))
                return &b->second;
    for (auto &[label, id] : itemNames) {
        auto b = boxes.find(id);
        if (b == boxes.end() || !visible(b->second)) continue;
        std::string shown = label.substr(0, label.find("##"));
        if (label == name || shown == name) return &b->second;
        if (label.compare(0, name.size(), name) == 0 || label == "##" + name) best = &b->second;
    }
    return best;
}

// Does one step. Many steps need some frames, because the program reads a press and a release in different
// frames.
bool Robot::act(Step &s, bool busy) {
    ImGuiIO &io = ImGui::GetIO();
    const int now = phase++;
    // Moves the mouse to an item. If the item is not visible, it turns the wheel above the menu.
    // The result: 1 = found, 0 = not yet, -1 = this item does not exist.
    auto reach = [&]() -> int {
        if (auto *i = findItem(s.text)) {
            auto c = i->box.GetCenter();
            io.AddMousePosEvent(c.x, c.y);
            return 1;
        }
        auto *panel = ImGui::FindWindowByName("panel");
        if (!panel || now > 150) return -1;
        if (now % 3 == 0) {
            io.AddMousePosEvent(panel->Pos.x + 6, panel->Pos.y + panel->Size.y * .5f);
            // First go up to the start of the menu, then go down
            io.AddMouseWheelEvent(0, now < 6 ? 100.f : -3.f);
        }
        return 0;
    };
    if (s.verb == "click" || s.verb == "set") {
        // The phases after the item is found are negative: -10, -9, ...
        if (now >= 0) {
            int r = reach();
            if (r < 0) return fail(s, "no visible item has this name"), true;
            if (r > 0) phase = -10;
            return false;
        }
        if (now == -10) reach(); // the item can move while the menu scrolls: use its last place
        if (now == -9) {
            if (s.verb == "set") io.AddKeyEvent(ImGuiMod_Ctrl, true); // Ctrl + click = type a value
            io.AddMouseButtonEvent(0, true);
            io.AddMouseButtonEvent(0, false);
            if (s.verb == "set") io.AddKeyEvent(ImGuiMod_Ctrl, false);
        }
        if (s.verb == "set" && now == -5) {
            char b[40];
            snprintf(b, 40, "%.9g", s.x);
            io.AddInputCharactersUTF8(b);
        }
        if (s.verb == "set" && now == -3) {
            io.AddKeyEvent(ImGuiKey_Enter, true);
            io.AddKeyEvent(ImGuiKey_Enter, false);
        }
        return now == -1 || (s.verb == "click" && now == -5);
    }
    if (s.verb == "see") {
        if (!findItem(s.text) && now < 3) return false;
        if (!findItem(s.text)) fail(s, "no visible item has this name");
        return true;
    }
    if (s.verb == "at" || s.verb == "press" || s.verb == "move") {
        if (now == 0) io.AddMousePosEvent(float(s.x), float(s.y));
        if (now == 1 && s.verb != "move") io.AddMouseButtonEvent(0, true);
        if (now == 3 && s.verb == "at") io.AddMouseButtonEvent(0, false);
        return now >= 5;
    }
    if (s.verb == "release") {
        if (now == 0) io.AddMouseButtonEvent(0, false);
        return now >= 2;
    }
    if (s.verb == "wheel") {
        io.AddMouseWheelEvent(0, float(s.x));
        return true;
    }
    if (s.verb == "hold" || s.verb == "free") {
        io.AddKeyEvent(s.text == "Ctrl" ? ImGuiMod_Ctrl : ImGuiMod_Shift, s.verb == "hold");
        return true;
    }
    if (s.verb == "key") {
        // "Ctrl+Z": press Ctrl first, then the other key
        const bool ctrl = s.text.rfind("Ctrl+", 0) == 0;
        const std::string name = ctrl ? s.text.substr(5) : s.text;
        if (now == 0 && ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, true);
        if (now == 1)
            for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k)
                if (name == ImGui::GetKeyName(ImGuiKey(k))) {
                    io.AddKeyEvent(ImGuiKey(k), true);
                    io.AddKeyEvent(ImGuiKey(k), false);
                    return false;
                }
        if (now == 1) fail(s, "this key does not exist");
        if (now == 3 && ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, false);
        return now >= 4;
    }
    if (s.verb == "wait") return now >= int(s.x);
    if (s.verb == "ready") {
        if (busy) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        if (now > 6000) return fail(s, "the scene did not become ready"), true;
        return !busy && now > 2;
    }
    if (s.verb == "print") {
        printf("%s\n", status ? status().c_str() : "");
        for (auto &[k, v] : rows) printf("    %s: %s\n", k.c_str(), v.c_str());
        return true;
    }
    if (s.verb == "shot") {
        picture = s.text;
        return true;
    }
    fail(s, "unknown step");
    return true;
}

// Starts the next step when the present one is complete.
bool Robot::update(bool busy) {
    picture.clear();
    if (running && steps.empty()) {
        running = false;
        printf("Robot: %d steps, %d errors\n", count, errors);
    }
    if (!running) return false;
    if (act(steps.front(), busy)) {
        steps.pop_front();
        phase = 0;
    }
    rows.clear(); // the next picture of the menu fills the list again
    return true;
}
} // namespace qc
