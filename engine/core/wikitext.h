// The articles of the wiki: reading the files and the small Markdown of the body.
//
// This file holds no graphics, thus the tests can read and check all articles without a window. The reader
// on the screen is engine/ui/wiki.h.
//
// An article is a text file `wiki/<id>.md`. The head gives "key: value" lines, then an empty line, then the
// body:
//
//     title: Gravity
//     section: Maths
//     summary: One sentence for the popup.
//     see: maths-integrators, scene-universe
//
//     ## A headline
//     Normal text with **bold**, `code` and a link to [[maths-integrators]].
//     - a point of a list
//     > an important sentence
//     ```
//     a = G m / r^2
//     ```
//     | a table | with cells |
#pragma once
#include <string>
#include <vector>

namespace qc::wiki {

// One article.
struct Article {
    std::string id;                // the name of the file without .md. Links use this name
    std::string title;             // the headline
    std::string section;           // the group in the list, for example "Maths"
    std::string summary;           // one or two sentences for the popup
    std::string body;              // the text of the article
    std::vector<std::string> see;  // ids of articles that belong to this one
    std::vector<std::string> tags; // extra words for the search
    int order = 100;               // the place inside its section. A small number comes first
};

// Reads the folder `wiki` one time. The other functions call this by themselves.
void load();

// Reads a folder again, for the tests.
void loadFrom(const std::string &folder);

// All articles, in the order of their section and their number.
const std::vector<Article> &all();

// The article with this id, or null.
const Article *find(const std::string &id);

// The article about a space or a scene. `type` is the id of a space (see world.cpp, for example
// "universe") or the name of a scene on the command line of the game (for example "merger"). Some names
// mean the same scene, thus a small table connects them.
std::string articleOf(const std::string &type);

// One piece of a line that has the same look.
struct Span {
    std::string text;
    int style = 0;    // 0 normal, 1 bold, 2 code
    std::string link; // the id of an article, or ""
};

// Cuts a line into pieces: **bold**, `code`, [[article]] and [[article|text]].
std::vector<Span> spansOf(const std::string &line);

// All ids that an article points to: its `see` list and every [[link]] of its body.
std::vector<std::string> linksOf(const Article &a);

// Every link that points to an article that does not exist. The list gets lines "from -> to".
int brokenLinks(std::vector<std::string> *list = nullptr);

// Does the article hold this text? It looks in the title, the summary, the tags and the body.
bool matches(const Article &a, const std::string &query);

} // namespace qc::wiki
