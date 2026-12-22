// menu_pages.h — psx::ui::MenuPages: which page of a document with no tab bar is open, and the pages it was reached
// through. A page is a `<pane id="...">`; the first one is the root. A row with `open="<pane id>"` goes into a page,
// back returns to that row.
#pragma once

#include "menu_pane.h"

#include <span>
#include <string_view>
#include <vector>

namespace psx::ui {

class MenuPages {
public:
  // `panes` is the document's, in its order, and outlives this. `title` takes the open page's `title` attribute; it
  // may be null.
  MenuPages(std::span<MenuPane *const> panes, Rml::Element *title);

  static bool names(Rml::ElementDocument &document, std::string_view id);

  // The root page alone, as the menu opens.
  void reset();
  void open(std::string_view id, MenuRow *from);
  // One page back, onto the row that opened the one left; false on the root.
  bool back();
  MenuPane *current() const;

private:
  struct Level {
    MenuPane *pane;
    MenuRow *from; // the row of the page below that opened this one
  };
  void show();

  std::span<MenuPane *const> panes_;
  Rml::Element *title_;
  std::vector<Level> levels_;
};

} // namespace psx::ui
