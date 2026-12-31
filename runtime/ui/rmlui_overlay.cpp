// rmlui_overlay.cpp — RmlUi context, fonts and menu document per Game, and SDL event routing. ESC toggles
// the menu; F1 toggles RmlUi's debugger.
#include "rmlui_overlay.h"
#include "game.h"
#include "input_binding.h"
#include "open_folder.h"
#include "path_text.h"
#include "render.h"
#include "report_archive.h"
#include "rml_text.h"
#include "rmlui_library.h"
#include "rmlui_render_gpu.h"

#include "../ui/hd_texture_rows.h"
#include "../ui/menu_document.h"
#include "../ui/menu_prompts.h"
#include "../ui/menu_skin.h"
#include "../ui/player_mod_rows.h"
#include "../ui/stage_band.h"
#include "../ui/ui_assets.h"

#include <utility>

#include <bug_report/form.h>

#include <RmlUi/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Input.h>
#include <limits>
#include <lucent/log.h>
#include <string>

#include "RmlUi_Platform_SDL.h"

namespace {

// Guide, or the second of L3 and R3 going down while the other is held.
bool isMenuPress(const SDL_GamepadButtonEvent &press) {
  if (press.button == SDL_GAMEPAD_BUTTON_GUIDE) {
    return true;
  }
  SDL_GamepadButton other = SDL_GAMEPAD_BUTTON_INVALID;
  if (press.button == SDL_GAMEPAD_BUTTON_LEFT_STICK) {
    other = SDL_GAMEPAD_BUTTON_RIGHT_STICK;
  } else if (press.button == SDL_GAMEPAD_BUTTON_RIGHT_STICK) {
    other = SDL_GAMEPAD_BUTTON_LEFT_STICK;
  } else {
    return false;
  }
  SDL_Gamepad *pad = SDL_GetGamepadFromID(press.which);
  return pad != nullptr && SDL_GetGamepadButton(pad, other);
}

inline Rml::Context *ctx_(void *p) {
  return static_cast<Rml::Context *>(p);
}

} // namespace

RmlOverlay::RmlOverlay() = default;

RmlOverlay::~RmlOverlay() {
  shutdown();
}

void RmlOverlay::init(psx::ui::RmlUiLibrary &library, psx::present::PixelSize sink) {
  if (mInited || !library.ready()) {
    return;
  }
  mLibrary = &library;
  const int sink_w = sink.width;
  const int sink_h = sink.height;

  psx::ui::AssetSet assets;
  assets.open();

  std::string doc_path;
  const psx::ui::MenuSkin *skin = game != nullptr ? game->core.runtime.menuSkin() : nullptr;
  const bool have_doc = skin != nullptr || assets.require("menu.rml", doc_path);
  if (skin != nullptr) {
    doc_path = library.mountSkin(*skin);
  }
  assets.report();

  if (sink_w <= 0 || sink_h <= 0) {
    lucent::warn(
        "rmlui", "init got a degenerate sink {}x{}; the menu will be laid out for it as given", sink_w, sink_h);
  }
  const std::string contextName = library.nextContextName("psxport_menu");
  Rml::Context *c = Rml::CreateContext(contextName, Rml::Vector2i(sink_w > 0 ? sink_w : 1, sink_h > 0 ? sink_h : 1));
  if (!c) {
    lucent::error("rmlui", "CreateContext({}) failed, menu unavailable", contextName);
    return;
  }
  mCtx = c;
  mUpdateWork = game->perf.operations().operation("overlay-update");
  mDrawWork = game->perf.operations().operation("overlay-draw");

  mInited = true;

  Rml::ElementDocument *d = have_doc ? c->LoadDocument(doc_path.c_str()) : nullptr;
  if (!d) {
    lucent::error("rmlui",
                  "MENU UNAVAILABLE — the overlay is up but has NOTHING TO SHOW. {} "
                  "(fonts loaded: {}/{}; assets dir {})",
                  have_doc ? "LoadDocument(" + doc_path + ") FAILED to parse" : "menu.rml was not found",
                  library.fontsLoaded(),
                  psx::ui::RmlUiLibrary::kFontCount,
                  assets.dir());
    return;
  }

  mMenu = std::make_unique<psx::ui::MenuDocument>(c, d, game);

  lucent::info("rmlui",
               "overlay up (sink {}x{}, {}/{} fonts, {} panes / {} rows)",
               sink_w,
               sink_h,
               library.fontsLoaded(),
               psx::ui::RmlUiLibrary::kFontCount,
               mMenu->pane_count(),
               mMenu->row_count());
}

void RmlOverlay::shutdown() {
  if (!mInited) {
    return;
  }
  // The components deregister their listeners from still-live elements before the context goes.
  mBugReport.reset();
  mMenu.reset();
  mStage.reset();
  mStageShown = false;
  mCornerPrompts.reset();
  mAutosave = nullptr;
  mAutosavePresents = 0;
  if (Rml::Context *base = ctx_(mCtx)) {
    base->UnloadAllDocuments();
    Rml::RemoveContext(base->GetName());
  }
  mCtx = nullptr;
  mLibrary = nullptr;
  mInited = false;
}

// ---- event pump ---------------------------------------------------------------------------------
void RmlOverlay::event(const SDL_Event *e) {
  if (!mInited || !e) {
    return;
  }
  Rml::Context *c = ctx_(mCtx);
  if (mBugReport && c) {
    // The report form is modal: it takes every event, ESC (its cancel) included.
    SDL_Event ev = *e;
    RmlSDL::InputEventHandler(c, mLibrary->window(), ev);
    return;
  }
  if (e->type == SDL_EVENT_DROP_FILE && e->drop.data != nullptr && game != nullptr && !mOptionsMode) {
    const std::filesystem::path dropped = psx::platform::pathOf(e->drop.data);
    const bool mod = psx::mods::PlayerMod::isOne(dropped);
    if (mod) {
      game->playerMods.add(dropped);
    } else {
      game->hdTextures.add(dropped);
    }
    if (hasMenu()) {
      if (!visible()) {
        openByPlayer();
      }
      revealMenuRow(mod ? psx::ui::PlayerModRows::kFirst : psx::ui::HdTextureRows::kSwitch);
    }
    return;
  }
  if (takeListenedKey(*e)) {
    return;
  }
  if (!mOptionsMode && e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat && e->key.scancode == SDL_SCANCODE_ESCAPE) {
    escape();
    return;
  }
  // The pad's Esc is Guide, or L3 + R3 where Guide never reaches the game (issue 0216); no title presses both sticks.
  if (!mOptionsMode && e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && isMenuPress(e->gbutton)) {
    escape();
    return;
  }
  if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat && e->key.scancode == SDL_SCANCODE_F1) {
    mLibrary->toggleDebugger(c);
    return;
  }
  if (!visible() || !c) {
    return;
  }

  // Menu open: the document takes arrows / Enter / Space; anything it does not claim falls
  // through to the SDL platform shim (hover, clicks, wheel, text).
  if (e->type == SDL_EVENT_KEY_DOWN &&
      (mMenu->handle_key(e->key.key) ||
       mMenu->handle_button(game->hostInput.keys().buttonOf(static_cast<psx::input::KeyCode>(e->key.scancode))))) {
    return;
  }
  if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
      mMenu->handle_button(psx::input::psxButtonOf(static_cast<SDL_GamepadButton>(e->gbutton.button)))) {
    return;
  }

  SDL_Event ev = *e;
  RmlSDL::InputEventHandler(c, mLibrary->window(), ev);
}

void RmlOverlay::escape() {
  if (mOptionsMode) {
    return;
  }
  if (!visible()) {
    game->pad.escape();
  } else if (!mMenu->back()) {
    setVisible(false);
  }
}

void RmlOverlay::openByPlayer() {
  if (!hasMenu()) {
    lucent::warn("rmlui", "Esc ignored: no menu document loaded (see the LoadDocument error above)");
    return;
  }
  setVisible(true);
  mByPlayer = true;
}

// The key, mouse button or controller button a row waits for. Esc, or a press on the other device, leaves it as it was.
// Pulled on purpose, for a row that waits for a controller button.
static constexpr int kTriggerPulled = 22000;

bool RmlOverlay::takeListenedKey(const SDL_Event &e) {
  psx::input::KeyMap &keys = game->hostInput.keys();
  if (keys.listening().empty()) {
    return false;
  }
  if (!visible()) {
    keys.stopListening();
    return false;
  }
  if (keys.listeningPad() && e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
    keys.take(static_cast<psx::input::KeyCode>(psx::input::kFirstPadButton + e.gbutton.button));
    return true;
  }
  if (keys.listeningPad() && e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && e.gaxis.value > kTriggerPulled &&
      (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
    keys.take(e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? psx::input::kPadLeftTrigger
                                                            : psx::input::kPadRightTrigger);
    return true;
  }
  if (e.type == SDL_EVENT_KEY_DOWN) {
    if (e.key.repeat) {
      return true;
    }
    if (e.key.scancode == SDL_SCANCODE_ESCAPE || keys.listeningPad()) {
      keys.stopListening();
    } else {
      keys.take(static_cast<psx::input::KeyCode>(e.key.scancode));
    }
    return true;
  }
  if (!keys.listeningPad() && e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.which != SDL_TOUCH_MOUSEID) {
    if (e.button.button <= psx::input::kMouseButtons) {
      keys.take(static_cast<psx::input::KeyCode>(psx::input::kKeyboardCodes + e.button.button));
    }
    return true;
  }
  if (!keys.listeningPad() && e.type == SDL_EVENT_MOUSE_WHEEL && e.wheel.which != SDL_TOUCH_MOUSEID &&
      e.wheel.y != 0.0f) {
    keys.take(e.wheel.y > 0.0f ? psx::input::kWheelUp : psx::input::kWheelDown);
    return true;
  }
  if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
    keys.stopListening();
    return true;
  }
  return false;
}

bool RmlOverlay::visible() const {
  return mMenu && mMenu->visible();
}

void RmlOverlay::setVisible(bool v) {
  if (!mMenu) {
    return;
  }
  mByPlayer = false;
  if (v) {
    mMenu->show();
  } else {
    mMenu->hide();
  }
}

void RmlOverlay::dumpMenu() const {
  if (mMenu) {
    mMenu->dump();
  }
}

std::string RmlOverlay::revealMenuRow(std::string_view id) {
  return mMenu ? mMenu->reveal(id) : std::string();
}

std::string RmlOverlay::chooseMenuRow(std::string_view id) {
  return mMenu ? mMenu->choose(id) : std::string();
}

// The menu's arrows and buttons would also drive the game, so an open menu holds the input.
bool RmlOverlay::holdsInput() const {
  if (mBugReport) {
    return true;
  }
  Rml::Context *c = ctx_(mCtx);
  if (!mInited || !c || !hasMenu()) {
    return false; // no document = no UI to type into
  }
  return mMenu->visible() || typingText();
}

bool RmlOverlay::typingText() const {
  if (mBugReport) {
    return true;
  }
  Rml::Context *c = ctx_(mCtx);
  if (!mInited || !c) {
    return false;
  }
  Rml::Element *fe = c->GetFocusElement();
  if (!fe) {
    return false;
  }
  const Rml::String &tag = fe->GetTagName();
  if (tag == "input") {
    Rml::String t = psx::ui::rmlAttributeText(*fe, "type", "text");
    if (t == "text" || t == "password") {
      return true;
    }
  }
  if (tag == "textarea") {
    return true;
  }
  return false;
}

// ---- per-frame ----------------------------------------------------------------------------------
void RmlOverlay::newFrame() {
  Rml::Context *c = ctx_(mCtx);
  if (!mInited || !c) {
    return;
  }
  const lucent::perf::OperationMeter::Scope work(game->perf.operations(), mUpdateWork);
  // Laid out for the sink, which both legs have.
  if (game) {
    const psx::render::VideoStatus video = psx::render::videoStatus(game->core);
    const int sw = video.sinkWidth;
    const int sh = video.sinkHeight;
    if (sw > 0 && sh > 0) {
      Rml::Vector2i cur = c->GetDimensions();
      if (cur.x != sw || cur.y != sh) {
        c->SetDimensions(Rml::Vector2i(sw, sh));
      }
    }
  }
  // dp follows the window's display scale, so the UI keeps its physical size on a scaled display.
  // Read each frame rather than on SDL's scale-change event, which a hidden menu never receives.
  c->SetDensityIndependentPixelRatio(SDL_GetWindowDisplayScale(mLibrary->window()));
  if (mMenu) {
    mMenu->update(); // no-op while hidden
  }
  if (mStage && mStageShown) {
    mStage->update();
  }
  if (mAutosavePresents > 0) {
    mCornerPrompts->update();
  }
  if (mAutosavePresents > 0 && --mAutosavePresents == 0) {
    static_cast<Rml::ElementDocument *>(mAutosave)->Hide();
  }
  c->Update();
}

// The full window size, so the menu covers the whole window.
void RmlOverlay::recordGpu(SDL_GPUCommandBuffer *cmd, SDL_GPURenderPass *rp, int win_w, int win_h) {
  Rml::Context *c = ctx_(mCtx);
  if (!mInited || !c) {
    return;
  }
  if (!visible() && !mBugReport && !mStageShown && mAutosavePresents == 0) {
    return;
  }
  const lucent::perf::OperationMeter::Scope work(game->perf.operations(), mDrawWork);
  RmlRenderInterfaceGpu &r = mLibrary->renderer();
  r.BeginFrame(cmd, rp, win_w, win_h);
  c->Render();
  r.EndFrame();
}

// ---- the selector's band -------------------------------------------------------------------------------
bool RmlOverlay::showStageBand(std::span<const std::string> titles, std::string_view notice) {
  Rml::Context *c = ctx_(mCtx);
  if (!mInited || !c) {
    return false;
  }
  if (!mStage) {
    psx::ui::AssetSet assets;
    assets.open();
    std::string path;
    Rml::ElementDocument *d = assets.require("stage.rml", path) ? c->LoadDocument(path.c_str()) : nullptr;
    if (!d) {
      lucent::error("rmlui", "the selector band did not load from {}", path);
      return false;
    }
    mStage = std::make_unique<psx::ui::StageBand>(d, game != nullptr ? &game->hostInput.glyphs() : nullptr);
    // The menu opens over the band.
    d->PushToBack();
  }
  mStage->setTitles(titles);
  mStage->setNotice(notice);
  mStage->show();
  mStageShown = true;
  return true;
}

void RmlOverlay::showAutosaveIcon() {
  showCorner("Saving", Corner::Card, kAutosaveIconPresents);
}

void RmlOverlay::showNotice(std::string_view text) {
  showCorner(text, Corner::Words, kAutosaveIconPresents);
}

void RmlOverlay::showSkipPrompt() {
  const bool touch = game->hostInput.glyphs().family() == psx::input::PadFamily::Touch;
  showCorner(touch ? "Press a button to skip" : "Skip",
             touch ? Corner::Words : Corner::Prompt,
             std::numeric_limits<int>::max());
  mSkipPrompt = true;
}

void RmlOverlay::hideSkipPrompt() {
  if (mSkipPrompt && mAutosavePresents > 0) {
    mAutosavePresents = 0;
    static_cast<Rml::ElementDocument *>(mAutosave)->Hide();
  }
  mSkipPrompt = false;
}

void RmlOverlay::showCorner(std::string_view text, Corner kind, int presents) {
  Rml::Context *c = ctx_(mCtx);
  if (!mInited || !c) {
    return;
  }
  if (mAutosave == nullptr) {
    psx::ui::AssetSet assets;
    assets.open();
    std::string path;
    mAutosave = assets.require("autosave.rml", path) ? c->LoadDocument(path.c_str()) : nullptr;
    if (mAutosave == nullptr) {
      lucent::error("rmlui", "the autosave icon did not load from {}", path);
      return;
    }
    mCornerPrompts = std::make_unique<psx::ui::MenuPrompts>(static_cast<Rml::ElementDocument *>(mAutosave),
                                                            &game->hostInput.glyphs());
  }
  auto *corner = static_cast<Rml::ElementDocument *>(mAutosave);
  corner->GetElementById("card")->SetProperty("display", kind == Corner::Card ? "inline-block" : "none");
  corner->GetElementById("prompt")->SetProperty("display", kind == Corner::Prompt ? "inline-block" : "none");
  corner->GetElementById("notice")->SetInnerRML(psx::ui::rmlTextMarkup(std::string(text)));
  corner->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  mAutosavePresents = presents;
  mSkipPrompt = false;
}

void RmlOverlay::selectStageTitle(int title) {
  if (mStage) {
    mStage->select(title);
  }
}

void RmlOverlay::hideStageBand() {
  if (mStage) {
    mStage->hide();
  }
  mStageShown = false;
}

// ---- the bug report form -----------------------------------------------------------------------------
static bug_report::FormOptions bugReportOptions() {
  bug_report::FormOptions options{.fontFamily = "Fira Sans"};
  options.savedNote = "Nothing was sent. To pass the report on, attach " + std::string(psx::debug::kReportArchiveFile) +
                      " from this folder to a new issue on the port's GitHub page.";
  options.openFolder = [](const std::filesystem::path &folder) {
    if (!psx::platform::openFolder(folder)) {
      lucent::warn("bugreport", "the system did not open the folder");
    }
  };
  return options;
}

bug_report::Form *RmlOverlay::showBugReport(const lucent::bug_report::Draft &draft) {
  Rml::Context *c = ctx_(mCtx);
  if (!mInited || !c) {
    return nullptr;
  }
  mBugReport.reset();
  mBugReport = std::make_unique<bug_report::Form>(*c, draft, bugReportOptions());
  if (!mBugReport->loaded()) {
    lucent::error("rmlui", "the bug report form did not load");
  }
  return mBugReport.get();
}

void RmlOverlay::closeBugReport() {
  mBugReport.reset();
}
