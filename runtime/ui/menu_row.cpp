#include "menu_row.h"

#include "mod_row_model.h"
#include "mods.h"
#include "rml_text.h"
#include "title_settings.h"

#include <RmlUi/Core/StringUtilities.h>

#include <cstddef>
#include <utility>

namespace psx::ui {
namespace {

class ModToggleBinding final : public RowBinding {
public:
  ModToggleBinding(Mods *mods, std::string id) : mMods(mods), mId(std::move(id)) {}
  bool available() const override {
    return mMods && ModRowModel::available(*mMods, mId);
  }
  bool text(std::string &out) const override {
    return mMods && ModRowModel::value_text(*mMods, mId, out);
  }
  void step(int dir) override {
    if (mMods) {
      ModRowModel::step(*mMods, mId, dir);
    }
  }
  long values() const override {
    return ModRowModel::states(mId);
  }

private:
  Mods *mMods;
  std::string mId;
};

class TitleSettingBinding final : public RowBinding {
public:
  TitleSettingBinding(const psx::game::TitleIntSetting *setting, Mods *mods) : mSetting(setting), mMods(mods) {}
  bool text(std::string &out) const override {
    out = mSetting->text();
    return true;
  }
  void step(int dir) override {
    if (steps_with_arrows()) {
      mSetting->var->set(mSetting->range.stepped(mSetting->var->get(), dir), psx::config::Layer::Value);
    } else {
      mSetting->cycle();
    }
    if (mMods) {
      mMods->save();
    }
  }
  long values() const override {
    return mSetting->range.values();
  }

private:
  const psx::game::TitleIntSetting *mSetting;
  Mods *mMods;
};

class TitleSettingRowBinding final : public RowBinding {
public:
  TitleSettingRowBinding(std::span<const psx::game::TitleIntSetting> parts, Mods *mods) : mParts(parts), mMods(mods) {}
  bool markup(std::string &out, bool editing) const override {
    out.clear();
    for (std::size_t i = 0; i < mParts.size(); ++i) {
      const psx::game::TitleIntSetting &part = mParts[i];
      if (i != 0) {
        out += RML_TEXT_SEP;
      }
      out += std::string("<span class=\"part ") + (part.on() ? "on" : "off") +
             (editing && i == mSelected ? " selected" : "") + "\">" + psx::ui::rmlTextMarkup(part.label);
      // A two-state part says its state by its light; a part with more steps also names its value.
      if (part.range.values() > 2) {
        out += " " + psx::ui::rmlTextMarkup(part.text());
      }
      out += "</span>";
    }
    return true;
  }
  void step(int) override {
    mParts[mSelected].cycle();
    if (mMods) {
      mMods->save();
    }
  }
  bool move(int dir) override {
    const std::ptrdiff_t next = static_cast<std::ptrdiff_t>(mSelected) + dir;
    if (next < 0 || next >= static_cast<std::ptrdiff_t>(mParts.size())) {
      return false;
    }
    mSelected = static_cast<std::size_t>(next);
    return true;
  }
  bool has_parts() const override {
    return true;
  }

private:
  std::span<const psx::game::TitleIntSetting> mParts;
  Mods *mMods;
  std::size_t mSelected = 0;
};

class ActionBinding final : public RowBinding {
public:
  ActionBinding(std::function<void()> action, std::function<bool()> available)
      : mAction(std::move(action)), mAvailable(std::move(available)) {}
  bool available() const override {
    return !mAvailable || mAvailable();
  }
  void step(int) override {
    if (mAction) {
      mAction();
    }
  }

private:
  std::function<void()> mAction;
  std::function<bool()> mAvailable;
};

} // namespace

std::unique_ptr<RowBinding> make_mod_toggle_binding(Mods *mods, std::string id) {
  return std::make_unique<ModToggleBinding>(mods, std::move(id));
}
std::unique_ptr<RowBinding> make_title_setting_binding(const psx::game::TitleIntSetting *setting, Mods *mods) {
  return std::make_unique<TitleSettingBinding>(setting, mods);
}
std::unique_ptr<RowBinding> make_title_setting_row_binding(std::span<const psx::game::TitleIntSetting> parts,
                                                           Mods *mods) {
  return std::make_unique<TitleSettingRowBinding>(parts, mods);
}
std::unique_ptr<RowBinding> make_action_binding(std::function<void()> action, std::function<bool()> available) {
  return std::make_unique<ActionBinding>(std::move(action), std::move(available));
}

MenuRow::MenuRow(Rml::Element *root, std::unique_ptr<RowBinding> binding, std::function<void(MenuRow &)> on_click)
    : Component(root), mBinding(std::move(binding)), mOnClick(std::move(on_click)) {
  mValue = LiveText(mRoot ? mRoot->QuerySelector("value") : nullptr);
  listen(mRoot, Rml::EventId::Click, [this](Rml::Event &) {
    if (mOnClick) {
      mOnClick(*this);
    }
  });
}

void MenuRow::update() {
  std::string txt;
  if (mBinding && mBinding->markup(txt, mEditing)) {
    mValue.set_markup(txt);
  } else if (mBinding && mBinding->text(txt)) {
    mValue.set_text(txt);
  }
  Component::update();
}

void MenuRow::step(int dir) {
  if (mBinding) {
    mBinding->step(dir);
  }
  update();
}

void MenuRow::set_editing(bool editing) {
  mEditing = editing;
  if (mRoot) {
    mRoot->SetClass("editing", editing);
  }
  update();
}

bool MenuRow::move(int dir) {
  if (!mBinding || !mBinding->move(dir)) {
    return false;
  }
  update();
  return true;
}

std::string MenuRow::describe() const {
  if (!mRoot) {
    return "<no element>";
  }
  std::string kind = "INERT", id;
  for (const char *attr : {"action", "toggle", "adjust"}) {
    const std::string v = psx::ui::rmlAttributeText(*mRoot, attr, "");
    if (!v.empty()) {
      kind = attr;
      id = v;
      break;
    }
  }
  Rml::Element *key = mRoot->QuerySelector("key");
  // Decoded, so an entity reads as the glyph drawn.
  const std::string label = key ? Rml::StringUtilities::DecodeRml(key->GetInnerRML()) : std::string();
  Rml::Element *value_element = mValue.element();
  const std::string value =
      value_element ? Rml::StringUtilities::DecodeRml(value_element->GetInnerRML()) : std::string();
  return kind + "=\"" + id + "\" \"" + label + "\" = \"" + value + "\"" + (mBinding ? "" : "   <-- NO BINDING (inert)");
}

} // namespace psx::ui
