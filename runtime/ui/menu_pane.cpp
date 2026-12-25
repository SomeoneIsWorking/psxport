#include "menu_pane.h"

namespace psx::ui {
namespace {

// Every row below `element` from the top of the page to its bottom. GetElementsByTagName goes level by level, which
// puts the rows inside a block (the key rows) after the ones beside it.
void collect_rows(Rml::Element *element, Rml::ElementList &rows) {
  for (int i = 0; i < element->GetNumChildren(); ++i) {
    Rml::Element *child = element->GetChild(i);
    if (child->GetTagName() == "select-button") {
      rows.push_back(child);
    } else {
      collect_rows(child, rows);
    }
  }
}

} // namespace

MenuPane::MenuPane(Rml::Element *root, RowBuilder &builder) : Component(root) {
  if (!mRoot) {
    return;
  }
  Rml::ElementList rows;
  collect_rows(mRoot, rows);
  for (Rml::Element *r : rows) {
    std::unique_ptr<RowBinding> binding = builder.bind_row(r);
    if (binding && !binding->available()) {
      r->SetProperty("display", "none");
      continue;
    }
    MenuRow &row = adopt<MenuRow>(r, std::move(binding), [&builder](MenuRow &clicked) {
      builder.on_row_clicked(clicked);
    });
    mRows.push_back(&row);
  }
}

void MenuPane::update() {
  if (!shown()) {
    return;
  }
  Component::update();
}

void MenuPane::set_shown(bool shown) {
  if (!mRoot || mRoot->IsPseudoClassSet("shown") == shown) {
    return;
  }
  mRoot->SetPseudoClass("shown", shown);
}

bool MenuPane::focus_first_row() {
  for (MenuRow *r : mRows) {
    if (r->offered() && r->focus()) {
      return true;
    }
  }
  return false;
}

MenuRow *MenuPane::row_containing(Rml::Element *element) const {
  if (!element) {
    return nullptr;
  }
  for (MenuRow *r : mRows) {
    if (r->contains(element)) {
      return r;
    }
  }
  return nullptr;
}

} // namespace psx::ui
