// psx::ui::MenuDocument — the overlay menu as a component tree, and the only thing that knows the
// DOM.
//
// A document object owns the loaded `ElementDocument`, holds the components built over it, and answers
// show/hide/update/focus/nav — so the code that manages RmlUi's LIFETIME (contexts, interfaces,
// fonts) never touches elements, and the code that manages ELEMENTS never touches RmlUi's lifetime.
//
// A document is a title's own (GameRuntime::menuSkin) or `assets/rml/menu.rml`. It authors, and this wires:
//   <select-button toggle|adjust|action="<id>"><key>, <value>   a row; `adjust="title:<setting id>"` is a title
//   setting,
//                                                                `help="..."` its line for #row_help
//   <select-button open="<pane id>">                             a row that goes into a page (MenuPages)
//   <select-button toggle="player_mods">                         the Mods page's row (player_mod_rows.h)
//   <pane id="..." title="...">                                  a page; with a <tab-bar>, the Nth tab's
//   #page_title, #row_help                                       the open page's name and the focused row's help
//   nothing for the presets                                      the first option and its page (preset_rows.h)
//   #updates, #update_notice                                    a release's updates (update_rows.h)
//   #title_settings                                              every title setting no authored row shows
//   #key_bindings                                               the rows that change the keys (key_rows.h)
//   #about                                                       the title's About lines
//   <pane id="debug"> with #title_debug, #debug_status, #video_readout
//                                                                the title's debug menu; dropped with its row unless
//                                                                psx::config::dev_menu
// A setting or action the document leaves out is an error in the log at load: the menu must cover all of them.
#ifndef PSXPORT_UI_MENU_DOCUMENT_H
#define PSXPORT_UI_MENU_DOCUMENT_H

#include "menu_pages.h"
#include "menu_pane.h"
#include "menu_prompts.h"
#include "menu_readouts.h"
#include "menu_row.h"
#include "menu_tab_bar.h"
#include "title_debug_rows.h"
#include "title_settings.h"
#include "ui_component.h"

#include <SDL3/SDL_keycode.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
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

  // One page back; false on the root page or in a document of tabs.
  bool back();

  // Shows the menu on the row wired to `id`, with the focus, and describes it; empty when no page has it.
  std::string reveal(std::string_view id);
  // Opens the menu on the row and does what choosing it does; what the row says after that.
  std::string choose(std::string_view id);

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

  std::array<std::span<const psx::game::TitleIntSetting>, 4> title_settings() const;
  void drop_debug_page();
  void add_title_setting_rows();
  std::optional<psx::game::TitleSettingRow> find_title_setting_row(std::string_view id) const;
  void report_uncovered() const; // the settings and actions no row shows
  void refresh_focused();        // #row_help and the focused row's selected part, in a document of pages
  void open_page(const std::string &id);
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
  std::optional<MenuPages> mPages;   // a document with no tab bar
  Rml::Element *mHelp = nullptr;     // #row_help
  std::set<std::string> mShownIds;   // the ids of the rows bound so far
  MenuRow *mEditing = nullptr;       // the row Left/Right edit; in a document of pages, a focused row of parts
  MenuReadouts *mReadouts = nullptr; // owned by Component::mChildren
  std::vector<MenuPane *> mPanes;    // owned by Component::mChildren
  bool mVisible = false;
  int mUnknownRows = 0;
};

} // namespace psx::ui

#endif
