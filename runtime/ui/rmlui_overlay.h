// rmlui_overlay.h — RmlOverlay: one Game's RmlUi context and menu document on the device's RmlUiLibrary.
// The UI itself lives in psx::ui::MenuDocument.
#pragma once
#include "pixel_size.h"

#include <SDL3/SDL.h>
#include <cstdint>
#include <lucent/operation_meter.h>
#include <memory>
#include <span>
#include <string>

class Game;

namespace lucent::bug_report {
class Draft;
} // namespace lucent::bug_report

namespace bug_report {
class Form;
} // namespace bug_report

namespace psx::ui {
class MenuDocument;
class MenuPrompts;
class RmlUiLibrary;
class StageBand;
} // namespace psx::ui

class RmlOverlay {
public:
  Game *game = nullptr; // back-pointer wired by Game()

  RmlOverlay();
  ~RmlOverlay();
  RmlOverlay(const RmlOverlay &) = delete;
  RmlOverlay &operator=(const RmlOverlay &) = delete;

  // A context laid out for `sink` on `library`, whose window feeds input only. No-op once up.
  void init(psx::ui::RmlUiLibrary &library, psx::present::PixelSize sink);
  void shutdown();

  // Feed every SDL event (ESC goes back or out; F1 debugger). Safe if not inited.
  void event(const SDL_Event *e);
  // CPU-side per-frame update (RmlUi context + live row/readout refresh). Safe if not inited.
  void newFrame();
  // Record the menu geometry into the present render pass. No-op when menu is hidden / not inited.
  void recordGpu(SDL_GPUCommandBuffer *cmd, SDL_GPURenderPass *rp, int win_w, int win_h);

  // Up is not "there is a menu": a failed LoadDocument leaves a live context with no document.
  bool inited() const {
    return mInited;
  }
  bool hasMenu() const {
    return mMenu != nullptr;
  }
  bool visible() const;
  void setVisible(bool v);
  // Esc, the controller's menu button and the touch screen's: the open menu goes back a level or closes; with none open
  // the press goes to the game first (psx::input::EscapeKey). Nothing where the title owns its visibility.
  void escape();
  // The player's own way in, which holds the game still (psx::frame::MenuPause).
  void openByPlayer();
  // The menu is open because the player asked for it, not the game.
  bool openedByPlayer() const {
    return mByPlayer && visible();
  }
  void setOptionsMode(bool v) {
    mOptionsMode = v;
  }

  // The menu is open or a form is up: HostInput then keeps the keyboard and the pads from the guest.
  bool holdsInput() const;
  // A text field has the keyboard (the bug report form, or a focused input): HostInput then treats
  // P / '.' / B as letters rather than debug commands.
  bool typingText() const;

  // ---- the bug report form (shared/bug-report) -----------------------------------------------------
  // A modal document in the menu context, drawn over the window like the menu (never into the present
  // image, so a present shot is the game's picture). While it is open every event goes to it, ESC
  // included. Null when the overlay is not up. The draft must outlive the form; `closeBugReport`
  // before the draft is committed or discarded.
  bug_report::Form *showBugReport(const lucent::bug_report::Draft &draft);
  void closeBugReport();

  // ---- the title selector's band (assets/rml/stage.rml) ----------------------------------------------
  // Drawn over the window like the menu, under it when both are up. False when the overlay is not up or
  // the document did not load.
  bool showStageBand(std::span<const std::string> titles, std::string_view notice);
  // The selected title's index in the band; -1 dims every title.
  void selectStageTitle(int title);
  void hideStageBand();

  // The autosave icon, shown for the next kAutosaveIconPresents presents.
  void showAutosaveIcon();
  // A few words in the same corner, for as long.
  void showNotice(std::string_view text);
  static constexpr int kAutosaveIconPresents = 120;
  // The key or button that skips the movie or scene shown, there until it is hidden.
  void showSkipPrompt();
  void hideSkipPrompt();

  // Every tab, pane and row with its live value, to the log (control channel `menu`).
  void dumpMenu() const;
  // MenuDocument::reveal; empty with no menu too.
  std::string revealMenuRow(std::string_view id);
  // MenuDocument::choose; empty with no menu too.
  std::string chooseMenuRow(std::string_view id);

private:
  enum class Corner : std::uint8_t { Card, Words, Prompt };
  void showCorner(std::string_view text, Corner kind, int presents);
  bool takeListenedKey(const SDL_Event &e);
  bool mInited = false;
  bool mByPlayer = false;
  bool mOptionsMode = false; // stands in for the game's in-game Options menu

  psx::ui::RmlUiLibrary *mLibrary = nullptr;
  void *mCtx = nullptr; // Rml::Context*, kept out of this header

  // The UI. Null when LoadDocument failed — which is exactly what hasMenu() reports.
  std::unique_ptr<psx::ui::MenuDocument> mMenu;

  std::unique_ptr<bug_report::Form> mBugReport;

  std::unique_ptr<psx::ui::StageBand> mStage;
  bool mStageShown = false;

  lucent::perf::OperationMeter::Operation mUpdateWork = 0;
  lucent::perf::OperationMeter::Operation mDrawWork = 0;

  void *mAutosave = nullptr; // Rml::ElementDocument*, loaded on first use
  std::unique_ptr<psx::ui::MenuPrompts> mCornerPrompts;
  bool mSkipPrompt = false;  // what the corner shows
  int mAutosavePresents = 0; // left to show it for
};
