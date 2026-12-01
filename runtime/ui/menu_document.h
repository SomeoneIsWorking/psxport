// psx::ui::MenuDocument — the overlay menu as a component tree, and the only thing that knows the
// DOM.
//
// A document object owns the loaded `ElementDocument`, holds the components built over it, and answers
// show/hide/update/focus/nav — so the code that manages RmlUi's LIFETIME (contexts, interfaces,
// fonts) never touches elements, and the code that manages ELEMENTS never touches RmlUi's lifetime.
//
// It adopts the shell `assets/rml/menu.rml` authors (Display, Mods, Debug, Game, About), fills Mods from the title's
// settings and the Debug and About tabs from its debug menu (TitleDebugRows), so nothing here names a title's rows.
#ifndef PSXPORT_UI_MENU_DOCUMENT_H
#define PSXPORT_UI_MENU_DOCUMENT_H

#include "menu_pane.h"
#include "menu_prompts.h"
#include "menu_readouts.h"
#include "menu_row.h"
#include "menu_tab_bar.h"
#include "title_debug_rows.h"
#include "title_settings.h"
#include "ui_component.h"

#include <SDL3/SDL_keycode.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

class Game;

namespace Rml {
class Context;
class ElementDocument;
} // namespace Rml

namespace psx::ui {

class MenuDocument : public Component, private RowBuilder {
public:
  // `ctx` and `doc` are owned by the caller (RmlOverlay); this object owns only the components it
  // builds over them, and must be destroyed before `Rml::Shutdown()`.
  MenuDocument(Rml::Context *ctx, Rml::ElementDocument *doc, Game *game);
  ~MenuDocument() override;

  void show();
  void hide();
  bool visible() const {
    return mVisible;
  }

  // Per-frame CPU step; refreshes nothing while hidden.
  void update() override;

  // Handle one menu key. Returns false when the key is not ours, so the caller can fall through
  // to RmlUi's SDL input translation (hover, text, wheel).
  bool handle_key(SDL_Keycode key);
  // Handle one PSX button (kButton*, active high) from a pad or the keyboard's binding: the directions move
  // and switch tab, Cross runs the row, Circle closes the menu. False when not ours.
  bool handle_button(std::uint16_t button);

  // Every tab, pane and row with its kind, id, label and the text in the DOM, to the log.
  void dump() const;

  // ---- census, for the load-time report and for tests -----------------------------------------
  int tab_count() const {
    return mTabBar ? mTabBar->count() : 0;
  }
  int pane_count() const {
    return (int)mPanes.size();
  }
  int row_count() const;
  int readout_count() const {
    return mReadouts ? mReadouts->found() : 0;
  }
  int unknown_row_count() const {
    return mUnknownRows;
  }

private:
  // ---- RowBuilder ------------------------------------------------------------------------------
  std::unique_ptr<RowBinding> bind_row(Rml::Element *row) override;
  void on_row_clicked(MenuRow &row) override;

  void add_title_setting_rows(); // the title's declared settings on the Mods tab, which goes when there are none
  std::optional<psx::game::TitleSettingRow> find_title_setting_row(std::string_view id) const;
  void on_tab_selected(int index); // MenuTabBar's callback; call mTabBar->select() to change tab
  void focus_step(int dir);        // Down/Up, via RmlUi's own TAB navigation
  void activate_focused(int dir);
  void step_sideways(int dir); // Left/Right: the edited row, else the tab
  void stop_editing();
  MenuRow *focused_row() const;
  void run_action(const std::string &id);

  Rml::Context *mCtx = nullptr;
  Rml::ElementDocument *mDoc = nullptr;
  Game *mGame = nullptr;

  TitleDebugRows mDebugRows;
  MenuTabBar *mTabBar = nullptr;     // owned by Component::mChildren
  MenuRow *mEditing = nullptr;       // the row Left/Right edit
  MenuReadouts *mReadouts = nullptr; // owned by Component::mChildren
  std::vector<MenuPane *> mPanes;    // owned by Component::mChildren
  bool mVisible = false;
  int mUnknownRows = 0;
};

} // namespace psx::ui

#endif
