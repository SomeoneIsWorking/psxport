// psx::ui::PresetRows — Vanilla, Modern and Reimagined in the menu (psx::game::Presets, plan 0311).
//
// No document authors them: for a title that offers them, author() writes the first option of the root page, which says
// the preset in use, and the page it opens. There, the row under the cursor lists what choosing it changes, in the
// words of the menu's own rows.
#pragma once

#include "menu_row.h"
#include "ui_component.h"

#include <functional>
#include <memory>
#include <string_view>

class Game;

namespace psx::ui {

class PresetRows : public Component {
public:
  static constexpr const char *kPage = "presets";

  // Writes the rows into `document`, before its panes are read. Only a document of pages has room for them.
  static void author(Rml::ElementDocument &document, const Game *game);

  PresetRows(Rml::Element *root, Game *game);
  void update() override;

  static bool knows(std::string_view id);
  // `open` opens kPage.
  static std::unique_ptr<RowBinding> bind(std::string_view id, Game *game, std::function<void()> open);

private:
  std::string rowName(const std::string &option, const std::string &otherwise) const;

  Game *mGame;
  LiveText mChanges;
};

} // namespace psx::ui
