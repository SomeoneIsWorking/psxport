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

constexpr const char *kIdAttributes[] = {"action", "toggle", "adjust"};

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
  TitleSettingBinding(const psx::game::TitleIntSetting *setting, Mods *mods, std::function<bool(long)> offers)
      : mSetting(setting), mMods(mods), mOffers(std::move(offers)) {}
  bool offered() const override {
    const psx::config::SteppedRange &range = mSetting->range;
    for (long value = range.stepped(range.min, 1);; value = range.stepped(value, 1)) {
      if (value != range.min && mOffers(value)) {
        return true;
      }
      if (range.stepped(value, 1) == value) {
        return false;
      }
    }
  }
  bool text(std::string &out) const override {
    out = mSetting->text(current());
    return true;
  }
  void step(int dir) override {
    const psx::config::SteppedRange &range = mSetting->range;
    const long from = current();
    for (long value = from;;) {
      const long next = steps_with_arrows() ? range.stepped(value, dir) : range.cycled(value);
      if (next == value || next == from) {
        break;
      }
      value = next;
      if (value == range.min || mOffers(value)) {
        mSetting->var->set(value, psx::config::Layer::Value);
        break;
      }
    }
    if (mMods) {
      mMods->save();
    }
  }
  long values() const override {
    return mSetting->range.values();
  }

private:
  // The stored value, or the first while the stored one is not offered.
  long current() const {
    const long value = mSetting->range.clamp(mSetting->var->get());
    return mOffers(value) ? value : mSetting->range.min;
  }

  const psx::game::TitleIntSetting *mSetting;
  Mods *mMods;
  std::function<bool(long)> mOffers;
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
std::unique_ptr<RowBinding>
make_title_setting_binding(const psx::game::TitleIntSetting *setting, Mods *mods, std::function<bool(long)> offers) {
  return std::make_unique<TitleSettingBinding>(setting, mods, std::move(offers));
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
  if (mRoot && offered() != mShown) {
    mShown = !mShown;
    if (mShown) {
      mRoot->RemoveProperty("display");
    } else {
      mRoot->SetProperty("display", "none");
    }
  }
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

std::string MenuRow::id() const {
  for (const char *attr : kIdAttributes) {
    if (const std::string id = mRoot ? psx::ui::rmlAttributeText(*mRoot, attr, "") : std::string(); !id.empty()) {
      return id;
    }
  }
  return {};
}

std::string MenuRow::describe() const {
  if (!mRoot) {
    return "<no element>";
  }
  std::string kind = "INERT", id;
  for (const char *attr : kIdAttributes) {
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
