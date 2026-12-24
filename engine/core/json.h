// A small reader and writer for JSON, the file format of the worlds.
//
// The engine uses no library for this. A JSON value is a number, a text, a switch, a list, or a table of
// names and values. The class below holds one value of any of these kinds.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace qc {
class Json {
public:
    enum Kind { Null, Bool, Number, Text, List, Table };

    Json() = default;

    Json(bool v) : kind(Bool), number(v) {}

    Json(double v) : kind(Number), number(v) {}

    Json(int v) : kind(Number), number(v) {}

    Json(const char *v) : kind(Text), text(v) {}

    Json(std::string v) : kind(Text), text(std::move(v)) {}

    static Json list() {
        Json j;
        j.kind = List;
        return j;
    }

    static Json table() {
        Json j;
        j.kind = Table;
        return j;
    }

    Kind kind = Null;
    double number = 0;
    std::string text;
    std::vector<Json> items;                          // List
    std::vector<std::pair<std::string, Json>> fields; // Table, in the order of writing

    bool is(Kind k) const { return kind == k; }

    // Reads a field of a table. The result is an empty value if the field does not exist.
    const Json &operator[](const std::string &name) const;
    Json &operator[](const std::string &name); // makes the field if it is missing

    bool has(const std::string &name) const;

    void add(Json v) { items.push_back(std::move(v)); } // to a list

    double asNumber(double usual = 0) const {
        return kind == Number ? number : kind == Bool ? number : usual;
    }

    bool asBool(bool usual = false) const { return kind == Bool || kind == Number ? number != 0 : usual; }

    std::string asText(const std::string &usual = "") const { return kind == Text ? text : usual; }

    std::string write(int indent = 0) const;
    // Reads a text. `error` gets a message if the text is not correct JSON.
    static Json read(const std::string &text, std::string *error = nullptr);

private:
    static Json empty;
};
} // namespace qc
