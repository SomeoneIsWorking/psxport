#include "key_rows.h"

#include "game.h"
#include "game_runtime.h"
#include "host_input.h"
#include "prompt_art.h"
#include "rml_text.h"
#include "title_settings.h"
#ifdef PSXPORT_SDL
#include "touch_pad.h"
#endif

#include <functional>
#include <utility>

namespace psx::ui {
namespace {

constexpr std::string_view kKeys = "key:";
constexpr std::string_view kPad = "pad:";
constexpr std::string_view kTouch = "touch:";
constexpr std::string_view kPrompts = "prompts:";
constexpr std::string_view kReset = "reset";
constexpr std::string_view kArrange = "arrange";

class KeyRowBinding final : public RowBinding {
public:
  KeyRowBinding(psx::input::HostInput &input, std::string_view action, bool pad)
      : input_(input), action_(action), pad_(pad) {}
  bool text(std::string &out) const override {
    const psx::input::KeyMap &keys = input_.keys();
    if (keys.listening() == action_ && keys.listeningPad() == pad_) {
      out = pad_ ? "Press a button" : "Press a key";
      return true;
    }
    out.clear();
    if (const psx::input::KeyBinding *binding = keys.action(action_); binding != nullptr && !pad_) {
      out = psx::input::KeyMap::describe(*binding);
    } else if (binding != nullptr) {
      for (const psx::input::KeyCode code : binding->pad) {
        if (code != psx::input::kNoKey) {
          out += (out.empty() ? "" : ", ") + input_.glyphs().padName(code);
        }
      }
    }
    if (out.empty()) {
      out = "None";
    }
    return true;
  }
  void step(int) override {
    input_.keys().listen(action_, pad_);
  }

private:
  psx::input::HostInput &input_;
  std::string action_;
  bool pad_;
};

#ifdef PSXPORT_SDL
// A touch row, there once a finger has touched the screen.
class TouchRowBinding final : public RowBinding {
public:
  TouchRowBinding(const psx::input::TouchPad &touch,
                  const psx::game::TitleIntSetting *setting,
                  std::function<void()> action)
      : touch_(touch), setting_(setting), action_(std::move(action)) {}
  bool offered() const override {
    return touch_.seen();
  }
  bool text(std::string &out) const override {
    if (setting_ == nullptr) {
      return false;
    }
    out = setting_->text();
    return true;
  }
  void step(int dir) override {
    if (setting_ == nullptr) {
      action_();
    } else if (dir > 0) {
      setting_->cycle();
    } else {
      setting_->var->set(setting_->range.clamp(setting_->var->get() - setting_->range.step), psx::config::Layer::Value);
    }
  }

private:
  const psx::input::TouchPad &touch_;
  const psx::game::TitleIntSetting *setting_;
  std::function<void()> action_;
};
#endif

class SettingRowBinding final : public RowBinding {
public:
  explicit SettingRowBinding(const psx::game::TitleIntSetting &setting) : setting_(setting) {}
  bool text(std::string &out) const override {
    out = setting_.text();
    return true;
  }
  void step(int) override {
    setting_.cycle();
  }

private:
  const psx::game::TitleIntSetting &setting_;
};

std::string row(std::string_view kind, std::string_view id, std::string_view label) {
  return "<select-button adjust=\"" + std::string(kind) + std::string(id) + "\"><key>" +
         rmlTextMarkup(std::string(label)) + "</key><value></value></select-button>";
}

std::string heading(std::string_view text) {
  return "<div class=\"section-heading\">" + std::string(text) + "</div>";
}

} // namespace

std::string KeyRows::markup(Game &game) {
  psx::input::KeyMap &keys = game.hostInput.keys();
  const psx::input::KeyLayout title = game.runtime.keyLayout();
  keys.useLayout(title, game.runtime.quickSaves());
  std::string rml;
  if (!title.empty()) {
    for (const auto &[kind, head] : {std::pair{kKeys, "Keyboard and Mouse"}, std::pair{kPad, "Controller"}}) {
      rml += heading(head);
      for (const psx::input::KeyBinding &action : keys.bindings()) {
        if (action.name != nullptr) {
          rml += row(kind, action.id, action.name);
        }
      }
    }
    rml += row(kKeys, kReset, "Reset Keys and Buttons");
  }
  const psx::game::TitleIntSetting &art = psx::input::PromptArt::setting();
  rml += row(kPrompts, art.id, art.label);
#ifdef PSXPORT_SDL
  for (const psx::game::TitleIntSetting &setting : psx::input::TouchPad::settings()) {
    rml += row(kTouch, setting.id, std::string("Touch ") + setting.label);
  }
  rml += row(kTouch, kArrange, "Move Touch Buttons");
  rml += row(kTouch, kReset, "Reset Touch Buttons");
#endif
  return rml;
}

bool KeyRows::owns(std::string_view id) {
  return id.starts_with(kKeys) || id.starts_with(kPad) || id.starts_with(kTouch) || id.starts_with(kPrompts);
}

std::unique_ptr<RowBinding> KeyRows::bind(std::string_view id, Game *game) {
  if (game == nullptr || !owns(id)) {
    return nullptr;
  }
  if (id.starts_with(kPrompts)) {
    return std::make_unique<SettingRowBinding>(psx::input::PromptArt::setting());
  }
  psx::input::HostInput &input = game->hostInput;
#ifdef PSXPORT_SDL
  if (id.starts_with(kTouch)) {
    id.remove_prefix(kTouch.size());
    psx::input::TouchPad &touch = input.touchPad();
    if (id == kArrange) {
      return std::make_unique<TouchRowBinding>(touch, nullptr, [game, &touch] {
        game->rml_overlay.setVisible(false);
        touch.arrange();
      });
    }
    if (id == kReset) {
      return std::make_unique<TouchRowBinding>(touch, nullptr, [&touch] {
        touch.resetPlaces();
      });
    }
    for (const psx::game::TitleIntSetting &setting : psx::input::TouchPad::settings()) {
      if (id == setting.id) {
        return std::make_unique<TouchRowBinding>(touch, &setting, nullptr);
      }
    }
    return nullptr;
  }
#endif
  const bool pad = id.starts_with(kPad);
  id.remove_prefix(pad ? kPad.size() : kKeys.size());
  if (!pad && id == kReset) {
    return make_action_binding([&input] {
      input.keys().reset();
    });
  }
  if (input.keys().action(id) != nullptr) {
    return std::make_unique<KeyRowBinding>(input, id, pad);
  }
  return nullptr;
}

} // namespace psx::ui
