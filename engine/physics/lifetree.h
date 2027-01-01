// The tree of life: the life-forms of the folder data/evolution, their relatives and their places on a long
// page.
//
// The page is a drawing with time from top to bottom. Its unit is the width of its column: x goes from 0 to
// 1, and y goes down from 0. Each life-form has a card: a picture with a short text below it. The layout
// follows two rules:
//   - an older form never stands lower than a younger one
//   - two cards never cover each other
// This file has no graphics. The space "Evolution" draws the page, and a test checks the data and the layout.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace qc {
// One life-form, one line of tree.txt.
struct LifeForm {
    std::string id, name, latin, news; // news = what is new in this form
    std::string picture;               // the file in data/evolution/pictures, without ".png"
    int parent = -1;                   // the form above it, or -1 for the first one
    int guest = -1;                    // a second parent: this cell moved into the first parent
    bool unsure = false;               // nobody is certain about the place in the tree
    bool about = false;                // the age is an estimate
    double age = 0;                    // millions of years before today. 0 = alive today
    char kind = 's';                   // skin, fur, shell ... (see tree.txt)
    int pattern = 0;
    uint32_t colour[3] = {}; // 0xRRGGBB: back, belly, marks
    // ---- the layout
    float lane = 0;             // its place from left to right in the order of the family, 0 to 1
    float x = 0, y = 0;         // the centre of the card and its upper edge
    float w = 0, h = 0;         // the size of the picture
    float cardW = 0, cardH = 0; // the picture with its text
    int leaves = 0;             // the number of living forms that come from it

    bool alive() const { return age <= 0; }
};

// One band of the page (a period of the history of the Earth), or an event inside of a band.
struct LifeBand {
    std::string name, text;
    double from = 0, to = 0; // millions of years
    uint32_t colour = 0;
    bool event = false; // for example the asteroid. from = to
    float y = 0, h = 0; // a band: its upper edge and its height. An event: the same for its title
};

// Who made a picture, one line of pictures.txt.
struct LifePicture {
    std::string file, shows, author, licence, number;
    bool fill = false; // closed holes belong to the body
};

// One part of the text at the end of the page.
struct LifeNote {
    std::string title, text;
    float x = 0, y = 0, w = 0, h = 0; // upper left corner and size
};

// One living thing of the landscape at the top of the page, one line of landscape.txt.
struct LifeScenery {
    std::string picture;
    float x = 0, y = 0, size = 0;
    bool stands = false; // y is a part of the land: 0 = back edge, 1 = front edge
    bool mirror = false;
    float air = 0;
    char motion = 's'; // still 's', sway 'w', swim 'm', fly 'f'
    char kind = 's';
    int pattern = 0;
    uint32_t colour[3] = {};
};

// One point of the edge of the land in front: place, back edge, front edge, ground.
struct LifeLand {
    float x, back, front, ground;
};

class LifeTree {
public:
    std::vector<LifeScenery> scenery;
    std::vector<LifeLand> land;
    LifeLand landAt(float x) const; // between two points the edge is smooth
    std::vector<LifeForm> forms;
    std::vector<LifeBand> bands; // periods and events, from old to young
    std::vector<LifePicture> pictures;
    std::vector<LifeNote> ending;
    float length = 0; // y at the end of the last band
    float end = 0;    // y at the end of the page

    // The sizes of a card, in widths of the column
    static constexpr float letters = .0135f;        // size of the font
    static constexpr float title = .096f;           // height of the title of a band
    static constexpr float large = letters * 1.42f; // size of the font in the text at the end

    // Reads the folder and makes the layout. If something is wrong, `fault` names it and the result is false.
    bool load(const std::string &folder);
    std::string fault;

    int find(const std::string &id) const; // -1 = there is no such form
    const LifePicture *picture(const std::string &file) const;

    // The forms from the first one to this one: its line.
    std::vector<int> line(int form) const;

    double ageAt(float y) const; // the age at this height of the page, millions of years
    float heightOf(double age) const;
    const LifeBand *bandAt(float y) const; // the period at this height

    // The height of a text in lines, when a line holds `width` columns. It uses a mean width of the letters.
    static constexpr float fill = .95f; // the text uses this part of the width of a card
    static int linesOf(const std::string &text, float width, float size);

private:
    std::vector<std::pair<float, double>> clock; // points of the time axis: height and age
    void place();
    void placeEnding();
};

// An age as a text: "66 million years ago", "about 4.2 billion years ago", "today".
std::string lifeAge(double age, bool about = false);
} // namespace qc
