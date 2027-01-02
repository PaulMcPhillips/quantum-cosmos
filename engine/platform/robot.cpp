#include "robot.h"
#include "../world/space.h"
#include "../ui/menu.h"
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
static std::map<ImGuiID, int> namedIn;           // the last frame in which each item gave its name
static std::set<std::string> twins;              // names that two items use in the same frame

// Dear ImGui calls this for each item: remember the position of its visible part.
void ImGuiTestEngineHook_ItemAdd(ImGuiContext *c, ImGuiID id, const ImRect &bb, const ImGuiLastItemData *) {
    ImRect b = bb;
    if (c->CurrentWindow) b.ClipWithFull(c->CurrentWindow->ClipRect); // only the visible part
    boxes[id] = {b, c->FrameCount};
}

// Dear ImGui calls this when it knows the name of the item. The library makes the number of an item from its
// name. Two items with the same name in one window get the same number, and then a click can go to the wrong
// one. Thus the robot looks for such pairs.
void ImGuiTestEngineHook_ItemInfo(ImGuiContext *c, ImGuiID id, const char *label, ImGuiItemStatusFlags) {
    if (!label) return;
    itemNames[label] = id;
    int &last = namedIn[id];
    if (last == c->FrameCount) twins.insert(label);
    last = c->FrameCount;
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
                    s.typed = s.text.substr(last + 1);
                    s.text = s.text.substr(0, last);
                }
            } else if (s.verb == "type") { // the text after the first " = "
                size_t is = s.text.find(" = ");
                if (is != std::string::npos) {
                    s.typed = s.text.substr(is + 3);
                    s.text = s.text.substr(0, is);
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
        // The first words of a name are enough, but not a part of a word: "Earth" must not find "Earthquakes".
        const bool word =
            label.size() > name.size() && !isalpha(static_cast<unsigned char>(label[name.size()]));
        if ((word && label.compare(0, name.size(), name) == 0) || label == "##" + name) best = &b->second;
    }
    return best;
}

// Does one step. Many steps need some frames, because the program reads a press and a release in different
// frames.
bool Robot::act(Step &s, bool busy, bool growing) {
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
        if (!panel) return now > 60 ? -1 : 0; // the first picture has no menu
        if (now > 150) return -1;
        if (now % 3 == 0) {
            io.AddMousePosEvent(panel->Pos.x + 6, panel->Pos.y + panel->Size.y * .5f);
            // First go up to the start of the menu, then go down
            io.AddMouseWheelEvent(0, now < 6 ? 100.f : -3.f);
        }
        return 0;
    };
    if (s.verb == "click" || s.verb == "set" || s.verb == "type") {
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
        if (s.verb == "type" && now == -7) { // Ctrl+A selects the old text, thus the new text replaces it
            io.AddKeyEvent(ImGuiMod_Ctrl, true);
            io.AddKeyEvent(ImGuiKey_A, true);
            io.AddKeyEvent(ImGuiKey_A, false);
            io.AddKeyEvent(ImGuiMod_Ctrl, false);
        }
        if (s.verb != "click" && now == -4) io.AddInputCharactersUTF8(s.typed.c_str());
        if (s.verb != "click" && now == -3) {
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
    if (s.verb == "unseen") {
        if (now < 3) return false; // the menu needs some frames after the last step
        if (findItem(s.text)) fail(s, "this item is visible");
        return true;
    }
    if (s.verb == "until") {
        if (findItem(s.text)) return true;
        if (now > 15000) return fail(s, "no item with this name appeared"), true;
        return false;
    }
    if (s.verb == "expect" || s.verb == "above" || s.verb == "below") {
        if (now < 2) return false; // the menu needs one frame after the last step
        const size_t gap = s.text.find(": ");
        const std::string row = s.text.substr(0, gap),
                          want = gap < s.text.size() ? s.text.substr(gap + 2) : "";
        std::string value;
        bool found = row == "status" && status;
        if (found) value = status();
        for (auto &[k, v] : rows)
            if (k == row && !found) value = v, found = true;
        const double a = atof(value.c_str()), b = atof(want.c_str());
        const bool ok = s.verb == "expect"  ? value.find(want) != std::string::npos
                        : s.verb == "above" ? a > b
                                            : a < b;
        if (!found)
            fail(s, "no line of the menu has this name");
        else if (!ok)
            fail(s, ("the value is \"" + value + "\"").c_str());
        return true;
    }
    if (s.verb == "light" || s.verb == "dark") {
        int x = 0, y = 0, w = 0, h = 0;
        double want = 0;
        if (sscanf(s.text.c_str(), "%d %d %d %d: %lf", &x, &y, &w, &h, &want) != 5 || !brightness)
            return fail(s, "write it like this: light 700 350 200 200: 0.1"), true;
        const double b = brightness(x, y, w, h);
        if (s.verb == "light" ? b < want : b > want)
            fail(s, ("the brightness is " + std::to_string(b)).c_str());
        return true;
    }
    if (s.verb == "names") {
        const int frame = ImGui::GetCurrentContext()->FrameCount;
        for (auto &[label, id] : itemNames)
            if (auto b = boxes.find(id); b != boxes.end() && b->second.frame >= frame - 1)
                printf("    [%s]\n", label.c_str());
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
    if (s.verb == "ready" || s.verb == "settle") {
        const bool wait = busy || (growing && s.verb == "settle");
        if (wait) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        if (now > 6000) return fail(s, "the scene did not become ready"), true;
        return !wait && now > 2;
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
bool Robot::update(bool busy, bool growing) {
    picture.clear();
    if (running && steps.empty()) {
        running = false;
        printf("Robot: %d steps, %d errors\n", count, errors);
    }
    if (!running) return false;
    // A value that is not a number is always an error, in each menu and at each time.
    for (auto &[k, v] : rows) {
        std::stringstream words(v);
        for (std::string w; words >> w;)
            if ((w == "nan" || w == "-nan" || w == "inf" || w == "-inf" || w == "-nan(ind)") &&
                bad.insert(k).second)
                fail(steps.front(), ("the menu line \"" + k + "\" shows " + v).c_str());
    }
    for (auto &name : twins)
        if (bad.insert("two items: " + name).second)
            fail(steps.front(), ("two items of the menu have the same name \"" + name + "\"").c_str());
    if (act(steps.front(), busy, growing)) {
        steps.pop_front();
        phase = 0;
    }
    rows.clear(); // the next picture of the menu fills the list again
    return true;
}
} // namespace qc
