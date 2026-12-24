// The description of an object: its settings, its measurements and its actions.
//
// This is a simple form of "reflection". Each class writes one function describe(), which connects a name to
// each variable. After that, other code can use the variables without knowledge of the class:
//   - the editor makes the controls of the inspector
//   - the world saves and loads the settings
//   - events on the time line change a setting at a certain time
//   - formulas and charts read the measurements
#pragma once
#include "../core/util.h"
#include <map>
#include <optional>
#include <variant>

namespace qc {
// One value of a setting: a number, a switch, a text, or a place in space.
using Value = std::variant<double, bool, std::string, dvec3>;
using Values = std::map<std::string, Value>;

// Limits and explanations. C++20 lets you write only the parts that you need: {.unit = "K", .least = 0}
struct About {
    const char *unit = "";
    double least = -1e300, most = 1e300; // limits
    bool log = false;                    // a slider with a logarithmic scale
    const char *help = "";
    // The id of an article of the wiki (see engine/ui/wiki.h). The "(?)" then shows the summary of the
    // article, and one click opens the whole article.
    const char *wiki = "";
    const char *format = "%.4g";
    // The setting belongs to the start of the simulation. After a change, the space starts again at time
    // zero.
    bool start = false;
};

class Properties {
public:
    enum Kind { Number, Whole, Switch, Choice, Text, Point, Colour, Measure, Fact, Action };

    struct Item {
        Kind kind;
        std::string id;    // the name in files and in formulas. It must not change
        std::string name;  // the name on the screen
        std::string group; // the headline in the inspector
        About about;
        std::vector<std::string> choices;       // for Choice
        std::function<Value()> get;             // for all kinds except Action
        std::function<void(const Value &)> set; // empty: the user can only read the value
        std::function<void()> run;              // for Action

        bool setting() const { return bool(set); }

        double number() const;    // the value as a number. A switch gives 0 or 1, and a text gives 0
        std::string text() const; // the value with its unit
    };

    std::vector<Item> items;

    // All items after this call belong to this group.
    void group(const char *name) { now = name; }

    void number(const char *id, const char *name, double &v, About a = {});
    void number(const char *id, const char *name, float &v, About a = {});
    void whole(const char *id, const char *name, int &v, About a = {});
    void toggle(const char *id, const char *name, bool &v, About a = {});
    void choice(const char *id, const char *name, int &v, std::vector<std::string> names, About a = {});
    void text(const char *id, const char *name, std::string &v, About a = {});
    void point(const char *id, const char *name, dvec3 &v, About a = {});
    void colour(const char *id, const char *name, dvec3 &v, About a = {});
    // A setting without a variable of its own: two functions read and write it.
    void number(const char *id, const char *name, std::function<double()> get,
                std::function<void(double)> set, About a = {});

    void measure(const char *id, const char *name, std::function<double()> get,
                 About a = {});                                                    // a number to read
    void fact(const char *id, const char *name, std::function<std::string()> get); // a text to read
    void action(const char *id, const char *name, std::function<void()> run, const char *help = "");

    Item *find(const std::string &id);

private:
    Item &add(Kind k, const char *id, const char *name, const About &a);
    std::string now;
};

// Changes a value into a different type, if this is possible. Example: the text "5" becomes the number 5.
double asNumber(const Value &v);
bool asSwitch(const Value &v);
std::string asText(const Value &v);
dvec3 asPoint(const Value &v);
} // namespace qc
