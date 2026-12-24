#include "properties.h"
#include "../core/text.h"
#include <algorithm>
#include <cmath>

namespace qc {
double asNumber(const Value &v) {
    if (auto *d = std::get_if<double>(&v)) return *d;
    if (auto *b = std::get_if<bool>(&v)) return *b;
    if (auto *s = std::get_if<std::string>(&v)) return toNumber(*s);
    return glm::length(std::get<dvec3>(v));
}

bool asSwitch(const Value &v) {
    if (auto *b = std::get_if<bool>(&v)) return *b;
    if (auto *s = std::get_if<std::string>(&v)) return *s == "true" || *s == "yes" || toNumber(*s) != 0;
    return asNumber(v) != 0;
}

std::string asText(const Value &v) {
    if (auto *s = std::get_if<std::string>(&v)) return *s;
    if (auto *b = std::get_if<bool>(&v)) return *b ? "yes" : "no";
    if (auto *d = std::get_if<double>(&v)) return number(*d, 4);
    auto &p = std::get<dvec3>(v);
    return number(p.x) + ", " + number(p.y) + ", " + number(p.z);
}

dvec3 asPoint(const Value &v) {
    if (auto *p = std::get_if<dvec3>(&v)) return *p;
    return dvec3(asNumber(v));
}

double Properties::Item::number() const { return get ? asNumber(get()) : 0; }

std::string Properties::Item::text() const {
    if (!get) return "";
    std::string s = kind == Choice
                        ? choices[std::clamp(size_t(asNumber(get())), size_t(0), choices.size() - 1)]
                        : asText(get());
    return *about.unit ? s + " " + about.unit : s;
}

Properties::Item &Properties::add(Kind k, const char *id, const char *name, const About &a) {
    items.push_back({k, id, name, now, a, {}, {}, {}, {}});
    return items.back();
}

// Keeps a number inside of its limits. A value that is not a number becomes the lower limit.
static double inside(double x, const About &a) {
    if (std::isnan(x)) return a.least > -1e299 ? a.least : 0;
    return std::clamp(x, a.least, a.most);
}

void Properties::number(const char *id, const char *name, double &v, About a) {
    auto &i = add(Number, id, name, a);
    i.get = [&v] { return Value(v); };
    i.set = [&v, a](const Value &x) { v = inside(asNumber(x), a); };
}

void Properties::number(const char *id, const char *name, float &v, About a) {
    auto &i = add(Number, id, name, a);
    i.get = [&v] { return Value(double(v)); };
    i.set = [&v, a](const Value &x) { v = float(inside(asNumber(x), a)); };
}

void Properties::whole(const char *id, const char *name, int &v, About a) {
    a.format = "%.0f";
    auto &i = add(Whole, id, name, a);
    i.get = [&v] { return Value(double(v)); };
    i.set = [&v, a](const Value &x) { v = int(std::clamp(std::round(inside(asNumber(x), a)), -2e9, 2e9)); };
}

void Properties::toggle(const char *id, const char *name, bool &v, About a) {
    auto &i = add(Switch, id, name, a);
    i.get = [&v] { return Value(v); };
    i.set = [&v](const Value &x) { v = asSwitch(x); };
}

void Properties::choice(const char *id, const char *name, int &v, std::vector<std::string> names, About a) {
    a.least = 0;
    a.most = double(names.size()) - 1;
    auto &i = add(Choice, id, name, a);
    i.get = [&v] { return Value(double(v)); };
    // A file can have the number of the choice or its text.
    i.set = [&v, a, names](const Value &x) {
        if (auto *s = std::get_if<std::string>(&x)) {
            auto at = std::find(names.begin(), names.end(), *s);
            if (at != names.end()) {
                v = int(at - names.begin());
                return;
            }
        }
        v = int(inside(asNumber(x), a));
    };
    i.choices = std::move(names);
}

void Properties::text(const char *id, const char *name, std::string &v, About a) {
    auto &i = add(Text, id, name, a);
    i.get = [&v] { return Value(v); };
    i.set = [&v](const Value &x) { v = asText(x); };
}

void Properties::point(const char *id, const char *name, dvec3 &v, About a) {
    auto &i = add(Point, id, name, a);
    i.get = [&v] { return Value(v); };
    i.set = [&v, a](const Value &x) {
        dvec3 p = asPoint(x);
        for (int k = 0; k < 3; ++k) v[k] = inside(p[k], a);
    };
}

void Properties::colour(const char *id, const char *name, dvec3 &v, About a) {
    a.least = 0;
    a.most = 1;
    point(id, name, v, a);
    items.back().kind = Colour;
}

void Properties::number(const char *id, const char *name, std::function<double()> get,
                        std::function<void(double)> set, About a) {
    auto &i = add(Number, id, name, a);
    i.get = [get] { return Value(get()); };
    i.set = [set, a](const Value &x) { set(inside(asNumber(x), a)); };
}

void Properties::measure(const char *id, const char *name, std::function<double()> get, About a) {
    add(Measure, id, name, a).get = [get] { return Value(get()); };
}

void Properties::fact(const char *id, const char *name, std::function<std::string()> get) {
    add(Fact, id, name, {}).get = [get] { return Value(get()); };
}

void Properties::action(const char *id, const char *name, std::function<void()> run, const char *help) {
    add(Action, id, name, {.help = help}).run = std::move(run);
}

Properties::Item *Properties::find(const std::string &id) {
    for (auto &i : items)
        if (i.id == id) return &i;
    return nullptr;
}
} // namespace qc
