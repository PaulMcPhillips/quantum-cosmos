#include "wikitext.h"
#include "util.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

namespace qc::wiki {
namespace {

std::vector<Article> list;
bool loaded = false;

// Removes the spaces at both ends of a text.
std::string trim(const std::string &s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    const size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Cuts a text at each comma and gives the parts without spaces.
std::vector<std::string> parts(const std::string &s) {
    std::vector<std::string> v;
    std::stringstream in(s);
    std::string one;
    while (std::getline(in, one, ','))
        if (!trim(one).empty()) v.push_back(trim(one));
    return v;
}

// A table cell writes a bar inside a link as "\\|". Here it becomes a normal bar again.
std::string unescape(std::string s) {
    for (size_t i = s.find("\\|"); i != std::string::npos; i = s.find("\\|", i)) s.erase(i, 1);
    return s;
}

std::string lower(std::string s) {
    for (char &c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

// Reads one file. The head holds "key: value" lines, and an empty line ends it.
Article read(const std::filesystem::path &file) {
    Article a;
    a.id = file.stem().string();
    std::ifstream in(file);
    std::string line, body;
    bool head = true;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!head) {
            body += line + "\n";
            continue;
        }
        if (trim(line).empty()) { // the empty line ends the head
            head = false;
            continue;
        }
        const size_t colon = line.find(':');
        if (colon == std::string::npos) { // a line without a key: the body starts here
            head = false;
            body += line + "\n";
            continue;
        }
        const std::string key = trim(line.substr(0, colon)), value = trim(line.substr(colon + 1));
        if (key == "title")
            a.title = value;
        else if (key == "section")
            a.section = value;
        else if (key == "summary")
            a.summary = value;
        else if (key == "see")
            a.see = parts(value);
        else if (key == "tags")
            a.tags = parts(value);
        else if (key == "order")
            a.order = std::atoi(value.c_str());
        else { // an unknown key belongs to the body
            head = false;
            body += line + "\n";
        }
    }
    a.body = body;
    if (a.title.empty()) a.title = a.id;
    if (a.section.empty()) a.section = "Other";
    return a;
}

// The order of the sections in the list. A section that is not here comes at the end.
int sectionOrder(const std::string &s) {
    static const char *order[] = {"Start", "The game", "The editor",        "Scenes",
                                  "Maths", "Life",     "Inside the engine", "Data"};
    for (int i = 0; i < int(std::size(order)); ++i)
        if (s == order[i]) return i;
    return 50;
}

} // namespace

void loadFrom(const std::string &folder) {
    namespace fs = std::filesystem;
    std::error_code ec;
    loaded = true;
    list.clear();
    const fs::path dir(folder);
    if (!fs::is_directory(dir, ec)) return;
    for (const fs::directory_entry &e : fs::directory_iterator(dir, ec))
        if (e.path().extension() == ".md") list.push_back(read(e.path()));
    std::sort(list.begin(), list.end(), [](const Article &a, const Article &b) {
        const int sa = sectionOrder(a.section), sb = sectionOrder(b.section);
        if (sa != sb) return sa < sb;
        if (a.section != b.section) return a.section < b.section;
        if (a.order != b.order) return a.order < b.order;
        return a.title < b.title;
    });
}

void load() {
    if (loaded) return;
    loadFrom(findPath("wiki"));
}

const std::vector<Article> &all() {
    load();
    return list;
}

const Article *find(const std::string &id) {
    load();
    for (const Article &a : list)
        if (a.id == id) return &a;
    return nullptr;
}

std::string articleOf(const std::string &type) {
    // The game and the editor use different names for some spaces. The left name is theirs, the right one
    // belongs to the article.
    static const std::pair<const char *, const char *> same[] = {
        {"merger", "galaxies"}, {"rocks", "formation"}, {"disc", "formation"},
        {"membrane", "life"},   {"plates", "universe"}, {"sandbox", "build"}};
    std::string id = type;
    for (const auto &[from, to] : same)
        if (id == from) id = to;
    return "scene-" + id;
}

std::vector<Span> spansOf(const std::string &line) {
    std::vector<Span> out;
    Span now;
    auto push = [&] {
        if (!now.text.empty()) out.push_back(now);
        now.text.clear();
        now.link.clear();
    };
    for (size_t i = 0; i < line.size();) {
        if (line.compare(i, 2, "**") == 0) {
            push();
            now.style = now.style == 1 ? 0 : 1;
            i += 2;
        } else if (line[i] == '`') {
            push();
            now.style = now.style == 2 ? 0 : 2;
            ++i;
        } else if (line.compare(i, 2, "[[") == 0) {
            const size_t end = line.find("]]", i);
            if (end == std::string::npos) {
                now.text += line[i++];
                continue;
            }
            push();
            const std::string inside = unescape(line.substr(i + 2, end - i - 2));
            const size_t bar = inside.find('|');
            Span s;
            s.link = bar == std::string::npos ? inside : inside.substr(0, bar);
            s.text = bar == std::string::npos ? inside : inside.substr(bar + 1);
            if (bar == std::string::npos)
                if (const Article *a = find(s.link)) s.text = a->title;
            s.style = now.style;
            out.push_back(s);
            i = end + 2;
        } else
            now.text += line[i++];
    }
    push();
    return out;
}

std::vector<std::string> linksOf(const Article &a) {
    std::vector<std::string> ids = a.see;
    for (size_t i = a.body.find("[["); i != std::string::npos; i = a.body.find("[[", i + 2)) {
        const size_t end = a.body.find("]]", i);
        if (end == std::string::npos) break;
        std::string one = unescape(a.body.substr(i + 2, end - i - 2));
        const size_t bar = one.find('|');
        if (bar != std::string::npos) one = one.substr(0, bar);
        ids.push_back(one);
    }
    return ids;
}

int brokenLinks(std::vector<std::string> *out) {
    load();
    int n = 0;
    for (const Article &a : list)
        for (const std::string &id : linksOf(a))
            if (!find(id)) {
                ++n;
                if (out) out->push_back(a.id + " -> " + id);
            }
    return n;
}

bool matches(const Article &a, const std::string &query) {
    if (query.empty()) return true;
    const std::string need = lower(query);
    if (lower(a.title).find(need) != std::string::npos) return true;
    if (lower(a.summary).find(need) != std::string::npos) return true;
    if (lower(a.id).find(need) != std::string::npos) return true;
    for (const std::string &t : a.tags)
        if (lower(t).find(need) != std::string::npos) return true;
    return lower(a.body).find(need) != std::string::npos;
}

} // namespace qc::wiki
