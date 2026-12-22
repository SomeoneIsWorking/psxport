#include "menu_pages.h"

#include "rml_text.h"

#include <RmlUi/Core/ElementDocument.h>
#include <lucent/log.h>

#include <algorithm>
#include <string>

namespace psx::ui {

MenuPages::MenuPages(std::span<MenuPane *const> panes, Rml::Element *title) : panes_(panes), title_(title) {}

bool MenuPages::names(Rml::ElementDocument &document, std::string_view id) {
  Rml::Element *element = document.GetElementById(std::string(id));
  return element != nullptr && element->GetTagName() == "pane";
}

MenuPane *MenuPages::current() const {
  return levels_.empty() ? nullptr : levels_.back().pane;
}

void MenuPages::show() {
  for (MenuPane *pane : panes_) {
    pane->set_shown(pane == current());
  }
  if (current() != nullptr) {
    set_text(title_, rmlAttributeText(*current()->root(), "title", ""));
  }
}

void MenuPages::reset() {
  levels_.clear();
  if (!panes_.empty()) {
    levels_.push_back({panes_.front(), nullptr});
  }
  show();
}

void MenuPages::open(std::string_view id, MenuRow *from) {
  const auto found = std::ranges::find_if(panes_, [id](MenuPane *pane) {
    return pane->root()->GetId() == id;
  });
  if (found == panes_.end()) {
    lucent::error("rmlui", "no menu page is named {}", id);
    return;
  }
  levels_.push_back({*found, from});
  show();
}

bool MenuPages::back() {
  if (levels_.size() < 2) {
    return false;
  }
  MenuRow *from = levels_.back().from;
  levels_.pop_back();
  show();
  if (from == nullptr || !from->focus()) {
    current()->focus_first_row();
  }
  return true;
}

} // namespace psx::ui
