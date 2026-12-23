// psx::ui::MenuRow — one focusable `<select-button>` row of the overlay menu and the binding it shows and steps.
#ifndef PSXPORT_UI_MENU_ROW_H
#define PSXPORT_UI_MENU_ROW_H

#include "ui_component.h"

#include <functional>
#include <memory>
#include <span>
#include <string>

class Mods;
namespace psx::game {
struct TitleIntSetting;
}

namespace psx::ui {

// What a row is wired to: a Mods toggle, a title setting, a debug verb's parameter or an action.
class RowBinding {
public:
  virtual ~RowBinding() = default;

  // False removes the authored row from both layout and navigation. This is a declared capability
  // absence, distinct from a null/unknown binding, which remains visible and is reported as inert.
  virtual bool available() const {
    return true;
  }

  // False hides the row for now; asked every frame its pane is shown.
  virtual bool offered() const {
    return true;
  }

  // Current display text; false keeps the authored `<value>`, as an action row does.
  virtual bool text(std::string &out) const {
    (void)out;
    return false;
  }

  // The value as UI markup (already encoded), shown in place of text(); `editing` marks the row's selected part.
  virtual bool markup(std::string &out, bool editing) const {
    (void)out;
    (void)editing;
    return false;
  }

  // Left/Right inside a row of parts: true when the selection moved, false at an end.
  virtual bool move(int dir) {
    (void)dir;
    return false;
  }
  virtual bool has_parts() const {
    return false;
  }

  // Enter / A / click use dir = +1; Left and Right use -1 / +1 on a row that steps with arrows.
  virtual void step(int dir) = 0;

  // How many values the row steps through; 0 for an action.
  virtual long values() const {
    return 0;
  }

  // A choice or slider: Left/Right step it while it is being edited. A row of two values flips on A.
  bool steps_with_arrows() const {
    return values() > 2;
  }
};

std::unique_ptr<RowBinding> make_mod_toggle_binding(Mods *mods, std::string id);
// A title's declared integer setting: shows the value and unit, steps through the values `offers` allows
// (GameRuntime::offersTitleSettingValue) and persists.
std::unique_ptr<RowBinding>
make_title_setting_binding(const psx::game::TitleIntSetting *setting, Mods *mods, std::function<bool(long)> offers);
// A row of a title's settings (psx::game::TitleSettingRow), one part per setting: Left/Right choose a part, Cross
// cycles it, and each part shows its name, lit while on.
std::unique_ptr<RowBinding> make_title_setting_row_binding(std::span<const psx::game::TitleIntSetting> parts,
                                                           Mods *mods);
// `available` (optional) is asked when the row is built: false removes the row, as a declared capability
// absence (a product with no title selector has no "return to selection" row).
std::unique_ptr<RowBinding> make_action_binding(std::function<void()> action, std::function<bool()> available = {});

class MenuRow : public Component {
public:
  // `root` is the authored `<select-button>`; `on_click` is invoked before the binding steps, so
  // the document can move focus to the clicked row exactly as the keyboard path does.
  MenuRow(Rml::Element *root, std::unique_ptr<RowBinding> binding, std::function<void(MenuRow &)> on_click);

  // Refresh the `<value>` text from the binding. Called by the base's per-frame walk.
  void update() override;

  void step(int dir);
  // Left/Right within the row; false when the row has no part that way.
  bool move(int dir);
  // Left/Right belong to a choice, slider or row of parts only while it is edited (A enters, A or B leaves); otherwise
  // they change tab.
  bool offered() const {
    return !mBinding || mBinding->offered();
  }
  bool takes_arrows() const {
    return mBinding && (mBinding->steps_with_arrows() || mBinding->has_parts());
  }
  bool has_parts() const {
    return mBinding && mBinding->has_parts();
  }
  // A value Left and Right may step where they do not change tab: any setting, no action.
  bool has_values() const {
    return mBinding && mBinding->values() > 1;
  }
  bool editing() const {
    return mEditing;
  }
  void set_editing(bool editing);

  // The authored id of its action, toggle or adjust; empty for a row into a page.
  std::string id() const;
  // The row as it stands: authored kind and id, label, and the decoded text in the DOM.
  std::string describe() const;

private:
  std::unique_ptr<RowBinding> mBinding;
  std::function<void(MenuRow &)> mOnClick;
  LiveText mValue;
  bool mEditing = false;
  bool mShown = true;
};

} // namespace psx::ui

#endif
