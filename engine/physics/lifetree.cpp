#include "lifetree.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <functional>
#include <map>
#include <numeric>

namespace qc {
// Cuts a line at each "|".
static std::vector<std::string> cut(const std::string &line) {
    std::vector<std::string> out(1);
    for (char c : line)
        if (c == '|')
            out.emplace_back();
        else if (c != '\r')
            out.back() += c;
    return out;
}

// All lines of a file that hold data. Lines with "#" are comments.
static std::vector<std::string> linesIn(const std::string &file) {
    std::ifstream f(file);
    std::vector<std::string> out;
    for (std::string l; std::getline(f, l);) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        // "80 000" must stay on one line, thus the space in a large number becomes a space that cannot break.
        for (size_t i = 1; i + 3 < l.size(); ++i)
            if (l[i] == ' ' && std::isdigit(uint8_t(l[i - 1])) && std::isdigit(uint8_t(l[i + 1])) &&
                std::isdigit(uint8_t(l[i + 2])) && std::isdigit(uint8_t(l[i + 3])) &&
                (i + 4 == l.size() || !std::isxdigit(uint8_t(l[i + 4]))) &&
                (i < 4 || !std::isxdigit(uint8_t(l[i - 4]))))
                l.replace(i, 1, "\u00A0");
        if (!l.empty() && l[0] != '#') out.push_back(l);
    }
    return out;
}

// Reads a paint, for example "f2 a87c50 e0ccb0 4a3424": kind, pattern and three colours.
static bool paint(const std::string &text, char &kind, int &pattern, uint32_t *to) {
    unsigned c[3] = {};
    if (sscanf(text.c_str(), "%c%d %x %x %x", &kind, &pattern, &c[0], &c[1], &c[2]) != 5) return false;
    for (int i = 0; i < 3; ++i) to[i] = c[i];
    return true;
}

// The size of a PNG picture stands at a fixed place at the start of the file, thus there is no need to unpack
// it.
static bool pngSize(const std::string &file, int &w, int &h) {
    unsigned char b[24] = {};
    std::ifstream f(file, std::ios::binary);
    if (!f.read(reinterpret_cast<char *>(b), 24) || b[1] != 'P' || b[2] != 'N') return false;
    w = b[16] << 24 | b[17] << 16 | b[18] << 8 | b[19];
    h = b[20] << 24 | b[21] << 16 | b[22] << 8 | b[23];
    return w > 0 && h > 0;
}

int LifeTree::find(const std::string &id) const {
    for (size_t i = 0; i < forms.size(); ++i)
        if (forms[i].id == id) return int(i);
    return -1;
}

const LifePicture *LifeTree::picture(const std::string &file) const {
    for (auto &p : pictures)
        if (p.file == file) return &p;
    return nullptr;
}

std::vector<int> LifeTree::line(int form) const {
    std::vector<int> out;
    for (int i = form; i >= 0; i = forms[i].parent) out.push_back(i);
    std::reverse(out.begin(), out.end());
    return out;
}

int LifeTree::linesOf(const std::string &text, float width, float size) {
    // A letter is about half as wide as the font is high. The words fill the line as in a text program.
    const int room = std::max(4, int(width / (size * .455f)));
    int lines = 1, used = 0;
    size_t at = 0;
    while (at < text.size()) {
        if (text[at] == '\n') { // a new line by command
            ++lines, ++at;
            used = 0;
            continue;
        }
        size_t end = text.find_first_of(" \n", at);
        if (end == std::string::npos) end = text.size();
        const int word = int(end - at);
        if (used && used + 1 + word > room) {
            ++lines;
            used = 0;
        }
        used += word + (used ? 1 : 0);
        at = end + (end < text.size() && text[end] == ' ');
    }
    return lines;
}

bool LifeTree::load(const std::string &folder) {
    *this = {};
    auto wrong = [&](const std::string &why) {
        fault = why;
        return false;
    };
    // ---- the forms
    std::map<std::string, int> known;
    for (auto &l : linesIn(folder + "/tree.txt")) {
        auto f = cut(l);
        if (f.size() != 8) return wrong("tree.txt: this line needs 8 parts: " + l);
        LifeForm q;
        q.id = f[0], q.name = f[3], q.latin = f[4], q.news = f[5], q.picture = f[7];
        if (known.count(q.id)) return wrong("tree.txt: two forms have the id " + q.id);
        // the parents: "a", "a?" or "a+b"
        std::string up = f[1];
        if (!up.empty() && up.back() == '?') {
            q.unsure = true;
            up.pop_back();
        }
        if (auto plus = up.find('+'); plus != std::string::npos) {
            const auto g = known.find(up.substr(plus + 1));
            if (g == known.end()) return wrong("tree.txt: " + q.id + " has an unknown guest");
            q.guest = g->second;
            up.resize(plus);
        }
        if (!up.empty()) {
            const auto p = known.find(up);
            if (p == known.end()) return wrong("tree.txt: the parent of " + q.id + " must stand above it");
            q.parent = p->second;
        } else if (!forms.empty())
            return wrong("tree.txt: " + q.id + " has no parent");
        std::string age = f[2];
        if (!age.empty() && age[0] == '~') {
            q.about = true;
            age.erase(0, 1);
        }
        q.age = std::atof(age.c_str());
        if (!paint(f[6], q.kind, q.pattern, q.colour))
            return wrong("tree.txt: the paint of " + q.id + " is not complete");
        known[q.id] = int(forms.size());
        forms.push_back(q);
    }
    if (forms.empty()) return wrong("There is no file tree.txt in " + folder);
    // ---- the bands
    for (auto &l : linesIn(folder + "/periods.txt")) {
        auto f = cut(l);
        LifeBand b;
        b.event = l[0] == '!';
        if (f.size() != (b.event ? 3u : 5u)) return wrong("periods.txt: this line is not complete: " + l);
        b.name = f[0].substr(b.event);
        b.from = std::atof(f[1].c_str());
        b.to = b.event ? b.from : std::atof(f[2].c_str());
        b.text = f[b.event ? 2 : 3];
        if (!b.event) b.colour = uint32_t(std::strtoul(f[4].c_str(), nullptr, 16));
        bands.push_back(b);
    }
    for (auto &l : linesIn(folder + "/pictures.txt")) {
        auto f = cut(l);
        if (f.size() != 6) return wrong("pictures.txt: this line needs 6 parts: " + l);
        pictures.push_back({f[0], f[1], f[2], f[3], f[4], f[5] == "fill"});
    }
    for (auto &l : linesIn(folder + "/end.txt")) {
        auto f = cut(l);
        if (f.size() != 2) return wrong("end.txt: this line needs 2 parts: " + l);
        LifeNote q{f[0], ""};
        for (size_t i = 0; i < f[1].size(); ++i) // "*" starts a new line with a point
            if (f[1][i] == '*')
                q.text += q.text.empty() ? "\u2022" : "\n\u2022";
            else
                q.text += f[1][i];
        ending.push_back(q);
    }
    // ---- the landscape
    for (auto &l : linesIn(folder + "/landscape.txt")) {
        auto f = cut(l);
        auto num = [&](size_t i) { return float(std::atof(f[i].c_str())); };
        if (f[0] == "land" && f.size() == 5) {
            land.push_back({num(1), num(2), num(3), num(4)});
            continue;
        }
        LifeScenery q;
        if (f.size() != 8 || f[2].empty() || !paint(f[7], q.kind, q.pattern, q.colour))
            return wrong("landscape.txt: this line is not complete: " + l);
        q.picture = f[0], q.x = num(1), q.size = num(3), q.mirror = num(4) < 0, q.air = num(5);
        q.stands = f[2][0] == 'g';
        q.y = float(std::atof(f[2].c_str() + q.stands));
        q.motion = f[6] == "sway" ? 'w' : f[6] == "swim" ? 'm' : f[6] == "fly" ? 'f' : 's';
        scenery.push_back(q);
    }
    if (land.size() < 2) return wrong("landscape.txt: there is no land");
    // ---- the size of each card comes from the form of its picture
    for (auto &q : forms) {
        int w = 1, h = 1;
        if (!pngSize(folder + "/pictures/" + q.picture + ".png", w, h))
            return wrong("The picture " + q.picture + ".png is missing");
        // All pictures get about the same area. A limit keeps a long snake or a high tree inside of its card.
        const float a = float(w) / h, side = .088f;
        q.w = side * std::sqrt(a), q.h = side / std::sqrt(a);
        const float fit = std::min({1.f, .142f / q.w, .125f / q.h});
        q.w *= fit, q.h *= fit;
        q.cardW = std::max(q.w, .150f) + .006f;
        const float room = q.cardW * fill;
        const int text = linesOf(q.name, room, letters * 1.2f) + 1 + linesOf(q.news, room, letters) +
                         (q.unsure && !q.alive());
        q.cardH = q.h + letters * 1.24f * (text + 1.1f);
    }
    place();
    placeEnding();
    return true;
}

// Finds a place for each card.
void LifeTree::place() {
    const int n = int(forms.size());
    // ---- 1. The order of the family. Each living form gets its own lane, and the others stand above the middle of
    // their children. A parent stands before its children in the list, thus one pass from the end is
    // sufficient.
    std::vector<std::vector<int>> children(n);
    for (int i = 0; i < n; ++i)
        if (forms[i].parent >= 0) children[forms[i].parent].push_back(i);
    int lanes = 0;
    std::function<void(int)> walk = [&](int i) { // children from left to right
        auto &q = forms[i];
        if (children[i].empty()) {
            q.lane = float(lanes++);
            q.leaves = q.alive();
            return;
        }
        float sum = 0;
        for (int c : children[i]) {
            walk(c);
            sum += forms[c].lane;
            q.leaves += forms[c].leaves;
        }
        q.lane = sum / children[i].size();
    };
    walk(0);
    for (auto &q : forms) q.lane = (q.lane + .5f) / lanes;

    // ---- 2. The bands from top to bottom. In each band the forms come in the order of their age.
    std::vector<int> order(n);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return forms[a].age > forms[b].age; });
    std::stable_sort(bands.begin(), bands.end(),
                     [](auto &a, auto &b) { return a.from != b.from ? a.from > b.from : a.event > b.event; });
    float top = 0; // the free height below everything that has a place
    size_t next = 0;
    const float left = .035f, right = .995f; // the time axis stands at the left edge
    std::vector<int> set;                    // the cards of this band and the band before it
    for (size_t b = 0; b < bands.size(); ++b) {
        auto &band = bands[b];
        if (band.event) continue; // its period places it
        band.y = top;
        clock.push_back({top, band.from});
        // The events of this period. One at its end comes after the last card.
        std::vector<LifeBand *> events;
        for (auto &e : bands)
            if (e.event && (e.from < band.from && e.from >= band.to - .5)) {
                bool taken = false; // the period before already has it
                for (auto &o : bands)
                    if (&o != &band && !o.event && o.from > band.from && e.from >= o.to - .5) taken = true;
                if (!taken) events.push_back(&e);
            }
        std::vector<int> here;
        const bool today = band.from <= 0;
        while (next < order.size() &&
               (today || forms[order[next]].age > band.to || (band.to <= 0 && !forms[order[next]].alive())))
            here.push_back(order[next++]);
        // Few lanes are in use in the early bands. Thus each form stands between its lane and an even place.
        std::vector<int> side = here;
        std::stable_sort(side.begin(), side.end(),
                         [&](int a, int c) { return forms[a].lane < forms[c].lane; });
        for (size_t i = 0; i < side.size(); ++i) {
            auto &q = forms[side[i]];
            const float even = (i + .5f) / side.size();
            q.x = today ? even : q.lane * .45f + even * .55f;
        }
        if (today) { // the living forms stand in diagonal rows, thus neighbours in the family stay neighbours
            int rows = std::max(1, int(std::ceil(side.size() * .160f / (right - left))));
            // No common divisor would give the same place twice, and the last row then is shorter.
            std::vector<std::vector<int>> table(rows);
            for (size_t i = 0; i < side.size(); ++i) table[i % rows].push_back(side[i]);
            float y = top + title;
            for (auto &row : table) {
                float high = 0;
                for (int i : row) {
                    auto &q = forms[i];
                    q.x = std::clamp(left + q.x * (right - left), left + q.cardW / 2, right - q.cardW / 2);
                    high = std::max(high, q.cardH);
                }
                // push neighbours apart that are too near at the edges
                for (size_t i = 1; i < row.size(); ++i)
                    forms[row[i]].x =
                        std::max(forms[row[i]].x,
                                 forms[row[i - 1]].x + (forms[row[i]].cardW + forms[row[i - 1]].cardW) / 2);
                float over = forms[row.back()].x + forms[row.back()].cardW / 2 - right;
                for (size_t i = row.size(); i-- > 0 && over > 0;) {
                    forms[row[i]].x -= over;
                    if (i)
                        over = (forms[row[i]].cardW + forms[row[i - 1]].cardW) / 2 -
                               (forms[row[i]].x - forms[row[i - 1]].x);
                }
                for (int i : row) forms[i].y = y + high - forms[i].cardH;
                y += high + .014f;
            }
            clock.push_back({top + .001f, 0});
            top = y + .02f;
            band.h = top - band.y;
            continue;
        }
        set.clear();
        float floor = top + title; // no younger card may stand higher than this
        float deep = floor;        // the lowest edge of all cards
        auto event = [&](LifeBand *e) {
            e->y = deep + .012f;
            e->h = title * .8f;
            clock.push_back({e->y, e->from});
            floor = deep = e->y + e->h + .01f;
            set.clear();
        };
        size_t done = 0;
        for (int i : here) {
            auto &q = forms[i];
            while (done < events.size() && events[done]->from > q.age) event(events[done++]);
            // Try places near its own one. A place further up is better, a place far from its lane is worse.
            const float home = left + q.x * (right - left);
            float best = 1e9f, bx = home, by = floor;
            for (int k = 0; k < 61; ++k) {
                const float move = (k % 2 ? 1 : -1) * ((k + 1) / 2) * .012f;
                const float x = std::clamp(home + move, left + q.cardW / 2, right - q.cardW / 2);
                float y = floor;
                if (q.parent >= 0) y = std::max(y, forms[q.parent].y + forms[q.parent].cardH + .02f);
                // Move down until no card is in the way. The cards are few, thus a simple search is
                // sufficient.
                for (bool again = true; again;) {
                    again = false;
                    for (int o : set) {
                        auto &p = forms[o];
                        if (std::abs(p.x - x) < (p.cardW + q.cardW) / 2 && y < p.y + p.cardH + .014f &&
                            y + q.cardH + .014f > p.y) {
                            y = p.y + p.cardH + .014f;
                            again = true;
                        }
                    }
                }
                const float cost = y + std::abs(x - home) * .38f;
                if (cost < best - 1e-5f) best = cost, bx = x, by = y;
            }
            q.x = bx, q.y = by;
            floor = std::max(floor, by);
            deep = std::max(deep, by + q.cardH);
            set.push_back(i);
            clock.push_back({by, q.age});
        }
        while (done < events.size()) event(events[done++]);
        top = deep + .03f;
        band.h = top - band.y;
        clock.push_back({top, band.to});
    }
    length = top;
    std::stable_sort(clock.begin(), clock.end(), [](auto &a, auto &b) { return a.first < b.first; });
    // The ages must never grow on the way down. A small error of an event at the edge of a period would do
    // this.
    for (size_t i = 1; i < clock.size(); ++i)
        clock[i].second = std::min(clock[i].second, clock[i - 1].second);
}

// The text at the end: one wide part, and the others in two columns.
void LifeTree::placeEnding() {
    float y[2] = {length + .46f, length + .46f}; // the arrow ends above it
    for (size_t i = 0; i < ending.size(); ++i) {
        auto &q = ending[i];
        const bool wide = i == 0;
        const int side = y[1] < y[0] - 1e-4f; // the shorter column gets the next part
        q.w = wide ? .74f : .44f;
        q.x = wide ? .13f : side ? .53f : .03f;
        q.y = y[side];
        q.h = large * 1.24f * (linesOf(q.text, q.w, large) + 2.2f);
        y[side] = q.y + q.h + .03f;
        if (wide) y[0] = y[1] = q.y + q.h + .03f;
    }
    end = std::max(y[0], y[1]) + .08f;
}

LifeLand LifeTree::landAt(float x) const {
    if (x <= land.front().x) return land.front();
    for (size_t i = 1; i < land.size(); ++i)
        if (x < land[i].x) {
            const auto &a = land[i - 1], &b = land[i];
            float t = (x - a.x) / (b.x - a.x);
            t = t * t * (3 - 2 * t); // the shader of the page uses the same curve
            return {x, a.back + (b.back - a.back) * t, a.front + (b.front - a.front) * t,
                    a.ground + (b.ground - a.ground) * t};
        }
    return land.back();
}

double LifeTree::ageAt(float y) const {
    if (clock.empty()) return 0;
    if (y <= clock.front().first) return clock.front().second;
    for (size_t i = 1; i < clock.size(); ++i)
        if (y < clock[i].first) {
            const auto &[y0, a0] = clock[i - 1];
            const auto &[y1, a1] = clock[i];
            return y1 > y0 ? a0 + (a1 - a0) * (y - y0) / (y1 - y0) : a1;
        }
    return clock.back().second;
}

float LifeTree::heightOf(double age) const {
    for (size_t i = 1; i < clock.size(); ++i)
        if (age >= clock[i].second) {
            const auto &[y0, a0] = clock[i - 1];
            const auto &[y1, a1] = clock[i];
            return a0 > a1 ? float(y0 + (y1 - y0) * std::clamp((a0 - age) / (a0 - a1), 0., 1.)) : y0;
        }
    return length;
}

const LifeBand *LifeTree::bandAt(float y) const {
    const LifeBand *out = nullptr;
    for (auto &b : bands)
        if (!b.event && y >= b.y) out = &b;
    return out;
}

std::string lifeAge(double age, bool about) {
    if (age <= 0) return "today";
    char b[80];
    const char *near = about ? "about " : "";
    if (age >= 1000)
        snprintf(b, sizeof b, "%s%.4g billion years ago", near, std::round(age / 10) / 100);
    else if (age >= 1)
        snprintf(b, sizeof b, "%s%.3g million years ago", near, age);
    else
        snprintf(b, sizeof b, "%s%.0f 000 years ago", near, age * 1000);
    return b;
}
} // namespace qc
