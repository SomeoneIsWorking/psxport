#include "menu_document.h"

#include "config_vars.h"
#include "game.h"
#include "hd_texture_rows.h"
#include "host_input.h"
#include "key_rows.h"
#include "mod_row_model.h"
#include "player_mod_rows.h"
#include "preset_rows.h"
#include "rml_text.h"
#include "ui_component.h"
#include "update_rows.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Input.h>
#include <lucent/log.h>

#include <SDL3/SDL.h>

#include <cstddef>
#include <cstdlib>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace psx::ui {
namespace {

// The attributes that say what a row is wired to.
constexpr const char *kAttrAction = "action";
constexpr const char *kAttrToggle = "toggle";
constexpr const char *kAttrAdjust = "adjust";
constexpr const char *kAttrOpen = "open";
constexpr const char *kAttrHelp = "help";
// An action row restoring autosave backup N (1-3) ends in its digit.
constexpr std::string_view kRestoreAutosave = "restore_autosave_";

// A title's declared settings: adjust rows with this id prefix, added under `#title_settings` on the Mods tab, which a
// title with none does not have.
constexpr std::string_view kTitleSettingPrefix = psx::game::kTitleSettingRow;
constexpr const char *kTitleSettingsHostId = "title_settings";
// The title's debug menu rows and the About lines.
constexpr const char *kTitleDebugHostId = "title_debug";
constexpr const char *kAboutHostId = "about";
constexpr std::string_view kTitleDebugPrefix = "debug:";

} // namespace

MenuDocument::MenuDocument(Rml::Context *ctx, Rml::ElementDocument *doc, Game *game)
    : Component(doc), mCtx(ctx), mDoc(doc), mGame(game), mDebugRows(game, [this](const std::string &reply) {
        if (mReadouts) {
          mReadouts->set_status(reply);
        }
      }) {
  if (!mDoc) {
    return;
  }

  if (!psx::config::dev_menu()) {
    drop_debug_page();
  }
  add_title_setting_rows();
  if (Rml::Element *host = mDoc->GetElementById(kTitleDebugHostId)) {
    set_markup(host, mDebugRows.debugMarkup());
  }
  if (Rml::Element *host = mDoc->GetElementById(kAboutHostId)) {
    set_markup(host, mDebugRows.aboutMarkup());
  }

  if (Rml::Element *host = mDoc->GetElementById(KeyRows::kHostId); host != nullptr && mGame != nullptr) {
    set_markup(host, KeyRows::markup(*mGame));
  }

  PresetRows::author(*mDoc, mGame);
  PlayerModRows::author(*mDoc, mDoc->QuerySelector("tab-bar") == nullptr);
  HdTextureRows::author(*mDoc, mDoc->QuerySelector("tab-bar") == nullptr);

  // Before the first tab selection below, which refreshes them.
  mReadouts = &adopt<MenuReadouts>(mDoc, mGame);
  adopt<UpdateRows>(mDoc, mGame);
  adopt<HdTextureRows>(mDoc, mGame);
  adopt<PlayerModRows>(mDoc, mGame);
  adopt<PresetRows>(mDoc, mGame);
  adopt<MenuPrompts>(mDoc, mGame != nullptr ? &mGame->hostInput.glyphs() : nullptr);

  if (Rml::Element *bar = mDoc->QuerySelector("tab-bar")) {
    mTabBar = &adopt<MenuTabBar>(bar, [this](int index) {
      on_tab_selected(index);
    });
  }

  Rml::ElementList panes;
  mDoc->GetElementsByTagName(panes, "pane");
  // RowBuilder is a private base, so the conversion happens here rather than inside adopt<>().
  RowBuilder &builder = *this;
  for (Rml::Element *p : panes) {
    mPanes.push_back(&adopt<MenuPane>(p, builder));
  }

  // Tabs and panes pair by position.
  if (mTabBar && mTabBar->count() != (int)mPanes.size()) {
    lucent::error("rmlui",
                  "menu document mismatch: {} <tab> vs {} <pane>; {} of them pair with nothing",
                  mTabBar->count(),
                  (int)mPanes.size(),
                  mTabBar->count() > (int)mPanes.size() ? mTabBar->count() - (int)mPanes.size()
                                                        : (int)mPanes.size() - mTabBar->count());
  }

  if (mTabBar == nullptr) {
    mPages.emplace(mPanes, mDoc->GetElementById("page_title"));
    mHelp = mDoc->GetElementById("row_help");
  }
  report_uncovered();

  lucent::info("rmlui",
               "menu built: {} tabs, {} panes, {} rows, {} readouts{}",
               tab_count(),
               pane_count(),
               row_count(),
               readout_count(),
               mUnknownRows ? ", with the unrecognised rows reported above" : "");

  if (mTabBar) {
    mTabBar->select(0); // stamps :selected on tab 0 and shows pane 0
  }
  if (mPages) {
    mPages->reset();
  }
  mDoc->Hide(); // ESC shows it
}

MenuDocument::~MenuDocument() = default;

void MenuDocument::drop_debug_page() {
  for (const char *selector : {"[open=\"debug\"]", "#debug_tab", "#debug"}) {
    if (Rml::Element *element = mDoc->QuerySelector(selector)) {
      element->GetParentNode()->RemoveChild(element);
    }
  }
}

std::array<std::span<const psx::game::TitleIntSetting>, 4> MenuDocument::title_settings() const {
  return mGame != nullptr ? psx::game::declaredSettings(mGame->runtime)
                          : std::array<std::span<const psx::game::TitleIntSetting>, 4>{};
}

std::optional<psx::game::TitleSettingRow> MenuDocument::find_title_setting_row(std::string_view id) const {
  for (const std::span<const psx::game::TitleIntSetting> settings : title_settings()) {
    for (std::size_t i = 0; i < settings.size(); ++i) {
      if (id == settings[i].id) {
        return psx::game::titleSettingRowAt(settings, i);
      }
    }
  }
  return std::nullopt;
}

void MenuDocument::add_title_setting_rows() {
  std::string rml;
  for (const std::span<const psx::game::TitleIntSetting> settings : title_settings()) {
    psx::game::forEachTitleSettingRow(settings, [this, &rml](const psx::game::TitleSettingRow &row) {
      const std::string id = std::string(kTitleSettingPrefix) + row.parts.front().id;
      if (row.parts.front().gameMenu || mDoc->QuerySelector("[adjust=\"" + id + "\"]") != nullptr) {
        return;
      }
      rml += std::string("<select-button") + (row.shared() ? " class=\"parts\"" : "") + " adjust=\"" + id + "\"><key>" +
             psx::ui::rmlTextMarkup(row.label()) + "</key><value></value></select-button>";
    });
  }
  // The Mods tab keeps its Visual Packs row when there are no settings.
  Rml::Element *host = mDoc->GetElementById(kTitleSettingsHostId);
  if (host && !rml.empty()) {
    set_markup(host, rml);
  }
}

void MenuDocument::dump() const {
  // Counts first, so the rows below arrive with their denominator.
  lucent::info("rmlui",
               "MENU: {} tabs, {} panes, {} rows, {} readouts, {} unrecognised row(s)",
               tab_count(),
               pane_count(),
               row_count(),
               readout_count(),
               mUnknownRows);
  for (int i = 0; i < (int)mPanes.size(); i++) {
    lucent::info("rmlui",
                 "  pane {}{}{}: {} row(s)",
                 i,
                 mTabBar && mTabBar->active() == i ? " [SELECTED]" : "",
                 mPanes[i]->shown() ? " [shown]" : "",
                 mPanes[i]->row_count());
    for (const MenuRow *r : mPanes[i]->rows()) {
      lucent::info("rmlui", "    {}", r->describe());
    }
  }
}

int MenuDocument::row_count() const {
  int n = 0;
  for (const MenuPane *p : mPanes) {
    n += p->row_count();
  }
  return n;
}

std::unique_ptr<RowBinding> MenuDocument::bind_row(Rml::Element *row) {
  if (!row) {
    return nullptr;
  }

  std::string id = psx::ui::rmlAttributeText(*row, kAttrOpen, "");
  if (!id.empty()) {
    if (!MenuPages::names(*mDoc, id)) {
      mUnknownRows++;
      lucent::error("rmlui", "menu row open=\"{}\" names no pane", id);
      return nullptr;
    }
    return make_action_binding([this, id] {
      open_page(id);
    });
  }

  // An `action` row is a button even if it also carries `toggle` or `adjust`.
  id = psx::ui::rmlAttributeText(*row, kAttrAction, "");
  if (id.empty()) {
    id = psx::ui::rmlAttributeText(*row, kAttrAdjust, "");
  }
  const std::string shown = id.empty() ? psx::ui::rmlAttributeText(*row, kAttrToggle, "") : id;
  mShownIds.insert(shown);
  if (UpdateRows::knows(shown)) {
    return UpdateRows::bind(shown, mGame);
  }
  if (PresetRows::knows(shown)) {
    return PresetRows::bind(shown, mGame, [this] {
      open_page(PresetRows::kPage);
    });
  }
  if (PlayerModRows::knows(shown)) {
    return PlayerModRows::bind(shown, mGame);
  }
  if (HdTextureRows::knows(shown)) {
    return HdTextureRows::bind(shown, mGame);
  }
  if (KeyRows::owns(id)) {
    if (std::unique_ptr<RowBinding> binding = KeyRows::bind(id, mGame)) {
      return binding;
    }
    mUnknownRows++;
    lucent::error("rmlui", "menu row \"{}\" names no action of the title", id);
    return nullptr;
  }
  if (id.rfind(kTitleDebugPrefix, 0) == 0) {
    if (std::unique_ptr<RowBinding> binding = mDebugRows.bind(id)) {
      return binding;
    }
    mUnknownRows++;
    lucent::error("rmlui", "menu row \"{}\" names no verb or parameter of the title's debug menu", id);
    return nullptr;
  }
  id = psx::ui::rmlAttributeText(*row, kAttrAction, "");
  if (!id.empty()) {
    return make_action_binding(
        [this, id] {
          run_action(id);
        },
        [this, id] {
          if (id.starts_with(kRestoreAutosave)) {
            return mGame != nullptr && mGame->runtime.autosaves();
          }
          if (psx::state::QuickSave::requestFor(id) != psx::state::QuickSave::Request::None) {
            return mGame != nullptr && mGame->runtime.quickSaves();
          }
#ifdef SDL_PLATFORM_ANDROID
          if (id == "report_problem") {
            return false; // its folder is the app's own there, out of the player's reach
          }
#endif
          return id != "return_to_selector" || (mGame && mGame->session.returnAvailable());
        });
  }

  id = psx::ui::rmlAttributeText(*row, kAttrToggle, "");
  if (!id.empty()) {
    if (!ModRowModel::knows(id)) {
      mUnknownRows++;
      lucent::error("rmlui",
                    "menu row toggle=\"{}\" is unrecognised and inert ({} toggles exist)",
                    id,
                    ModRowModel::toggle_count());
      return nullptr;
    }
    return make_mod_toggle_binding(mGame ? &mGame->mods : nullptr, id);
  }

  id = psx::ui::rmlAttributeText(*row, kAttrAdjust, "");
  if (!id.empty()) {
    if (id.rfind(kTitleSettingPrefix, 0) == 0) {
      const std::optional<psx::game::TitleSettingRow> row =
          find_title_setting_row(std::string_view(id).substr(kTitleSettingPrefix.size()));
      if (row && row->shared()) {
        return make_title_setting_row_binding(row->parts, &mGame->mods);
      }
      if (row) {
        const psx::game::TitleIntSetting *setting = &row->parts.front();
        return make_title_setting_binding(setting, &mGame->mods, [game = mGame, setting](long value) {
          return game->runtime.offersTitleSettingValue(game->core, *setting, value);
        });
      }
    }
    mUnknownRows++;
    lucent::error("rmlui", "menu row adjust=\"{}\" is unrecognised and inert", id);
    return nullptr;
  }

  mUnknownRows++;
  lucent::error("rmlui", "menu row has no action/toggle/adjust attribute; it is focusable but inert");
  return nullptr;
}

void MenuDocument::report_uncovered() const {
  std::string missing;
  const auto need = [&](const std::string &id) {
    if (!mShownIds.contains(id)) {
      missing += " " + id;
    }
  };
  for (const std::string_view id : ModRowModel::ids()) {
    need(std::string(id));
  }
  for (const char *id : {"close",
                         "restore_autosave_1",
                         "restore_autosave_2",
                         "restore_autosave_3",
                         "report_problem",
                         "return_to_selector",
                         "quit"}) {
    need(id);
  }
  for (const std::span<const psx::game::TitleIntSetting> settings : title_settings()) {
    psx::game::forEachTitleSettingRow(settings, [&](const psx::game::TitleSettingRow &row) {
      if (!row.parts.front().gameMenu) {
        need(std::string(kTitleSettingPrefix) + row.parts.front().id);
      }
    });
  }
  const bool dev = psx::config::dev_menu();
  for (const char *host : {kAboutHostId, KeyRows::kHostId, kTitleDebugHostId, "debug_status", "video_readout"}) {
    const bool debug = host != kAboutHostId && host != KeyRows::kHostId;
    if ((dev || !debug) && mDoc->GetElementById(host) == nullptr) {
      missing += std::string(" #") + host;
    }
  }
  if (mGame != nullptr && mGame->updates != nullptr) {
    need(UpdateRows::kUpdate);
    need(UpdateRows::kCheck);
    for (const char *element : UpdateRows::kElements) {
      if (mDoc->GetElementById(element) == nullptr) {
        missing += std::string(" #") + element;
      }
    }
  }
  if (!missing.empty()) {
    lucent::error("rmlui", "the menu leaves out:{}", missing);
  }
}

void MenuDocument::open_page(const std::string &id) {
  if (!mPages) {
    return;
  }
  stop_editing();
  mPages->open(id, focused_row());
  Component::update(); // the opened page's rows, before one takes the focus
  if (mCtx) {
    mCtx->Update();
  }
  mPages->current()->focus_first_row();
}

bool MenuDocument::back() {
  if (!mVisible || !mPages) {
    return false;
  }
  stop_editing();
  return mPages->back();
}

void MenuDocument::refresh_focused() {
  MenuRow *row = focused_row();
  if (row != mEditing) {
    stop_editing();
    if (row != nullptr && row->has_parts()) {
      mEditing = row;
      row->set_editing(true);
    }
  }
  set_text(mHelp, row != nullptr ? psx::ui::rmlAttributeText(*row->root(), kAttrHelp, "") : std::string());
}

void MenuDocument::on_row_clicked(MenuRow &row) {
  // A click steps the row it focuses; it edits none.
  stop_editing();
  row.focus();
  row.step(+1);
}

void MenuDocument::run_action(const std::string &id) {
  if (id == "quit") {
    lucent::info("rmlui", "quit from menu");
    if (mGame == nullptr) {
      exit(0);
    }
    // As a window close does, so the run ends in order and its log keeps the run-end lines.
    hide();
    mGame->hostInput.requestQuit();
    return;
  }
  if (id == "close") {
    hide();
    return;
  }
  if (id == "report_problem" && mGame != nullptr) {
    hide();
    mGame->bugReport.request();
    return;
  }
  if (id == "return_to_selector") {
    hide();
    if (mGame) {
      mGame->session.requestReturn();
    }
    return;
  }
  if (const auto request = psx::state::QuickSave::requestFor(id);
      request != psx::state::QuickSave::Request::None && mGame != nullptr) {
    hide();
    mGame->quickSave.request(request);
    return;
  }
  if (id.starts_with(kRestoreAutosave) && mGame != nullptr) {
    const int age = id.back() - '0';
    if (mGame->cardAutosave.restore(age)) {
      hide();
    }
    return;
  }
  lucent::error("rmlui", "menu row action=\"{}\" is unrecognised; the button does nothing", id);
}

void MenuDocument::show() {
  if (!mDoc) {
    return;
  }
  mVisible = true;
  mDoc->Show();
  if (mCtx) {
    mCtx->Update();
  }
  // Shows the tab's pane, refreshes every value and focuses the first row.
  if (mTabBar) {
    mTabBar->select(mTabBar->active());
  }
  if (mPages) {
    mPages->reset();
    Component::update();
    if (mCtx) {
      mCtx->Update();
    }
    mPages->current()->focus_first_row();
  }
}

std::string MenuDocument::reveal(std::string_view id) {
  for (std::size_t i = 0; i < mPanes.size(); ++i) {
    for (MenuRow *row : mPanes[i]->rows()) {
      if (row->id() != id) {
        continue;
      }
      if (!mVisible) {
        show();
      }
      if (mTabBar && mTabBar->active() != static_cast<int>(i)) {
        mTabBar->select(static_cast<int>(i));
      }
      if (mPages && mPages->current() != mPanes[i]) {
        open_page(mPanes[i]->root()->GetId());
      }
      row->focus();
      row->root()->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest));
      return row->describe();
    }
  }
  return {};
}

std::string MenuDocument::choose(std::string_view id) {
  if (reveal(id).empty()) {
    return {};
  }
  MenuRow *row = focused_row();
  if (!row) {
    return {};
  }
  row->step(+1);
  return row->describe();
}

void MenuDocument::hide() {
  if (!mDoc) {
    return;
  }
  mVisible = false;
  stop_editing();
  if (mCtx) {
    if (Rml::Element *fe = mCtx->GetFocusElement()) {
      fe->Blur();
    }
  }
  mDoc->Hide();
}

void MenuDocument::update() {
  if (!mVisible) {
    return;
  }
  if (mPages) {
    refresh_focused();
  }
  Component::update(); // hidden panes return early
}

// The tab bar's callback; a tab change goes through `mTabBar->select()`.
void MenuDocument::on_tab_selected(int index) {
  if (!mDoc) {
    return;
  }
  stop_editing();
  for (int i = 0; i < (int)mPanes.size(); i++) {
    mPanes[i]->set_shown(i == index);
  }
  Component::update(); // refresh the newly shown pane's rows and the readouts before focusing
  if (mCtx) {
    mCtx->Update();
  }
  if (index >= 0 && index < (int)mPanes.size()) {
    mPanes[index]->focus_first_row();
  }
}

MenuRow *MenuDocument::focused_row() const {
  if (!mCtx) {
    return nullptr;
  }
  Rml::Element *fe = mCtx->GetFocusElement();
  if (!fe) {
    return nullptr;
  }
  for (MenuPane *p : mPanes) {
    if (MenuRow *r = p->row_containing(fe)) {
      return r;
    }
  }
  return nullptr;
}

void MenuDocument::focus_step(int dir) {
  if (!mCtx) {
    return;
  }
  stop_editing();
  // RmlUi owns focus order (`tab-index: auto`), so Down/Up are its TAB / Shift+TAB.
  const int mods = dir < 0 ? Rml::Input::KM_SHIFT : 0;
  mCtx->ProcessKeyDown(Rml::Input::KI_TAB, mods);
  mCtx->ProcessKeyUp(Rml::Input::KI_TAB, mods);
  if (Rml::Element *f = mCtx->GetFocusElement()) {
    f->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest));
  }
}

// A on a row that takes arrows starts editing it; on the edited row it cycles the selected part, or leaves a value.
void MenuDocument::activate_focused(int dir) {
  MenuRow *r = focused_row();
  if (!r) {
    return;
  }
  if (mPages || !r->takes_arrows()) {
    r->step(dir);
  } else if (r != mEditing) {
    stop_editing();
    mEditing = r;
    r->set_editing(true);
  } else if (r->has_parts()) {
    r->step(dir);
  } else {
    stop_editing();
  }
}

void MenuDocument::stop_editing() {
  if (mEditing) {
    mEditing->set_editing(false);
    mEditing = nullptr;
  }
}

bool MenuDocument::handle_key(SDL_Keycode sdl_keycode) {
  if (!mVisible) {
    return false;
  }
  switch (sdl_keycode) {
  case SDLK_DOWN:
    focus_step(+1);
    return true;
  case SDLK_UP:
    focus_step(-1);
    return true;
  case SDLK_RIGHT:
  case SDLK_LEFT:
    step_sideways(sdl_keycode == SDLK_RIGHT ? +1 : -1);
    return true;
  case SDLK_RETURN:
  case SDLK_KP_ENTER:
  case SDLK_SPACE:
    activate_focused(+1);
    return true;
  case SDLK_BACKSPACE:
    return handle_button(psx::input::kButtonCircle);
  default:
    return false;
  }
}

bool MenuDocument::handle_button(std::uint16_t button) {
  if (!mVisible) {
    return false;
  }
  switch (button) {
  case psx::input::kButtonDown:
    focus_step(+1);
    return true;
  case psx::input::kButtonUp:
    focus_step(-1);
    return true;
  case psx::input::kButtonRight:
  case psx::input::kButtonLeft:
    step_sideways(button == psx::input::kButtonRight ? +1 : -1);
    return true;
  case psx::input::kButtonCross:
    activate_focused(+1);
    return true;
  case psx::input::kButtonCircle:
    if (mPages) {
      if (!back()) {
        hide();
      }
    } else if (mEditing) {
      stop_editing();
    } else {
      hide();
    }
    return true;
  default:
    return false;
  }
}

void MenuDocument::step_sideways(int dir) {
  MenuRow *r = focused_row();
  if (mPages) {
    if (r != nullptr && r->has_parts()) {
      r->move(dir);
    } else if (r != nullptr && r->has_values()) {
      r->step(dir);
    }
    return;
  }
  if (r == nullptr || r != mEditing) {
    if (mTabBar) {
      mTabBar->select(mTabBar->active() + dir);
    }
    return;
  }
  if (r->has_parts()) {
    r->move(dir);
  } else {
    r->step(dir);
  }
}

} // namespace psx::ui
