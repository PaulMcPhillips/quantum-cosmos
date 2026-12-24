#include "json.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace qc {
Json Json::empty;

const Json &Json::operator[](const std::string &name) const {
    for (auto &f : fields)
        if (f.first == name) return f.second;
    return empty;
}

Json &Json::operator[](const std::string &name) {
    kind = Table;
    for (auto &f : fields)
        if (f.first == name) return f.second;
    fields.push_back({name, Json()});
    return fields.back().second;
}

bool Json::has(const std::string &name) const {
    for (auto &f : fields)
        if (f.first == name) return true;
    return false;
}

// ---------------------------------------------------------------- writing
static void writeText(std::string &out, const std::string &s) {
    out += '"';
    for (char c : s) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\t':
            out += "\\t";
            break;
        case '\r':
            break;
        default:
            if (uint8_t(c) < 0x20) {
                char b[8];
                snprintf(b, sizeof b, "\\u%04x", c);
                out += b;
            } else
                out += c;
        }
    }
    out += '"';
}

static void writeValue(const Json &j, std::string &out, int indent, int depth) {
    const std::string pad(indent ? size_t(indent) * (depth + 1) : 0, ' ');
    const std::string padEnd(indent ? size_t(indent) * depth : 0, ' ');
    const char *nl = indent ? "\n" : "";
    switch (j.kind) {
    case Json::Null:
        out += "null";
        break;
    case Json::Bool:
        out += j.number != 0 ? "true" : "false";
        break;
    case Json::Number: {
        char b[40];
        // A whole number has no decimal point. Other numbers keep 17 digits, thus they do not change.
        if (j.number == std::floor(j.number) && std::abs(j.number) < 1e15)
            snprintf(b, sizeof b, "%.0f", j.number);
        else
            snprintf(b, sizeof b, "%.17g", j.number);
        out += b;
        break;
    }
    case Json::Text:
        writeText(out, j.text);
        break;
    case Json::List:
        if (j.items.empty()) {
            out += "[]";
            break;
        }
        out += "[";
        out += nl;
        for (size_t i = 0; i < j.items.size(); ++i) {
            out += pad;
            writeValue(j.items[i], out, indent, depth + 1);
            if (i + 1 < j.items.size()) out += ",";
            out += nl;
        }
        out += padEnd + "]";
        break;
    case Json::Table:
        if (j.fields.empty()) {
            out += "{}";
            break;
        }
        out += "{";
        out += nl;
        for (size_t i = 0; i < j.fields.size(); ++i) {
            out += pad;
            writeText(out, j.fields[i].first);
            out += indent ? ": " : ":";
            writeValue(j.fields[i].second, out, indent, depth + 1);
            if (i + 1 < j.fields.size()) out += ",";
            out += nl;
        }
        out += padEnd + "}";
        break;
    }
}

std::string Json::write(int indent) const {
    std::string out;
    writeValue(*this, out, indent, 0);
    return out;
}

// ---------------------------------------------------------------- reading
namespace {
struct Reader {
    const char *p, *end;
    std::string error;

    void space() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    }

    bool word(const char *w) {
        const size_t n = strlen(w);
        if (size_t(end - p) < n || strncmp(p, w, n)) return false;
        p += n;
        return true;
    }

    // Reads a text in quotation marks. A missing second quotation mark is an error.
    std::string text() {
        std::string s;
        ++p; // the first "
        while (p < end && *p != '"') {
            if (*p == '\\' && p + 1 < end) {
                ++p;
                switch (*p) {
                case 'n':
                    s += '\n';
                    break;
                case 't':
                    s += '\t';
                    break;
                case 'r':
                    break;
                case 'u': {
                    // Only characters below 128 come from this program.
                    char b[5] = {};
                    for (int i = 0; i < 4 && p + 1 < end; ++i) b[i] = *++p;
                    const long v = strtol(b, nullptr, 16);
                    if (v < 128) s += char(v);
                    break;
                }
                default:
                    s += *p;
                }
                ++p;
            } else
                s += *p++;
        }
        if (p < end)
            ++p; // the second "
        else if (error.empty())
            error = "a text has no end";
        return s;
    }

    Json value() {
        space();
        if (p >= end) {
            if (error.empty()) error = "the text ends too early";
            return Json();
        }
        if (*p == '{') {
            Json j = Json::table();
            ++p;
            space();
            if (p < end && *p == '}') return ++p, j;
            bool closed = false;
            while (p < end) {
                space();
                if (*p != '"') {
                    error = "a name must stand in quotation marks";
                    return j;
                }
                std::string name = text();
                space();
                if (p < end && *p == ':')
                    ++p;
                else {
                    error = "the name \"" + name + "\" has no colon";
                    return j;
                }
                j.fields.push_back({name, value()});
                if (!error.empty()) return j;
                space();
                if (p < end && *p == ',') {
                    ++p;
                    continue;
                }
                if (p < end && *p == '}')
                    ++p, closed = true;
                else
                    error = "the table does not end with }";
                break;
            }
            if (!closed && error.empty()) error = "the table does not end with }";
            return j;
        }
        if (*p == '[') {
            Json j = Json::list();
            ++p;
            space();
            if (p < end && *p == ']') return ++p, j;
            bool closed = false;
            while (p < end) {
                j.items.push_back(value());
                if (!error.empty()) return j;
                space();
                if (p < end && *p == ',') {
                    ++p;
                    continue;
                }
                if (p < end && *p == ']')
                    ++p, closed = true;
                else
                    error = "the list does not end with ]";
                break;
            }
            if (!closed && error.empty()) error = "the list does not end with ]";
            return j;
        }
        if (*p == '"') return Json(text());
        if (word("true")) return Json(true);
        if (word("false")) return Json(false);
        if (word("null")) return Json();
        char *after = nullptr;
        const double v = strtod(p, &after);
        if (after == p) {
            error = "this is not a value: " + std::string(p, std::min<size_t>(12, size_t(end - p)));
            p = end;
            return Json();
        }
        p = after;
        return Json(v);
    }
};
} // namespace

Json Json::read(const std::string &text, std::string *error) {
    Reader r{text.c_str(), text.c_str() + text.size(), ""};
    Json j = r.value();
    r.space();
    // Nothing may stand after the value. Thus a file with two halves gives an error.
    if (r.error.empty() && r.p < r.end)
        r.error = "text after the end: " + std::string(r.p, std::min<size_t>(12, size_t(r.end - r.p)));
    if (error) *error = r.error;
    return j;
}
} // namespace qc
