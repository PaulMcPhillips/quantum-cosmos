// The wiki on the screen: a list of articles on the left, the open article on the right.
//
// The articles are text files in the folder `wiki`. engine/core/wikitext.h reads them and holds them; this
// file only draws them. The editor draws the wiki in its panel "Wiki" with wikiDraw(). The game opens a
// window with wikiWindow(). Both show the same article, because the state is one.
//
// Two ways lead into an article:
//   - wikiMark("short text", "article-id") draws the "(?)" after the name of a setting. The popup shows
//     the short text and the summary of the article; one click opens the article.
//   - wikiLink("article-id") draws a link inside a normal line of the menu.
#pragma once
#include <string>

namespace qc::ui {

// Draws the list and the open article in the room that is free.
void wikiDraw();

// Draws the wiki in a window of its own. `scale` is the scale of the user interface. The window only comes
// when wikiShow() opened it, or when the user pressed F2.
void wikiWindow(float scale);

// Opens an article and brings the window. An id that no article has only opens the window.
void wikiShow(const std::string &id);

// Is the window open? The game uses it for the key F2, the editor to bring its panel to the front.
bool *wikiShown();

// A "(?)" after the name of a setting. `help` is a short text, `id` the article behind it. Both may be
// empty: then nothing comes.
void wikiMark(const char *help, const char *id);

// A link inside a normal line. Without `text` it uses the title of the article.
void wikiLink(const char *id, const char *text = nullptr);

} // namespace qc::ui
