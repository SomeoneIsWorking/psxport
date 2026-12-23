#include "update_rows.h"

#include "config_vars.h"
#include "game.h"
#include "host_input.h"
#include "product_updates.h"

#include <string>

namespace psx::ui {
namespace {

class UpdateBinding final : public RowBinding {
public:
  explicit UpdateBinding(Game *game) : mGame(game) {}
  bool available() const override {
    return mGame != nullptr && mGame->updates != nullptr;
  }
  bool text(std::string &out) const override {
    out = mGame->updates->notice().action;
    return true;
  }
  void step(int) override {
    if (mGame->updates->press()) {
      mGame->hostInput.requestQuit();
    }
  }

private:
  Game *mGame;
};

class CheckBinding final : public RowBinding {
public:
  explicit CheckBinding(Game *game) : mGame(game) {}
  bool available() const override {
    return mGame != nullptr && mGame->updates != nullptr;
  }
  bool text(std::string &out) const override {
    out = psx::config::update_check() ? "On" : "Off";
    return true;
  }
  void step(int) override {
    psx::config::setUpdateCheck(!psx::config::update_check());
  }
  long values() const override {
    return 2;
  }

private:
  Game *mGame;
};

// An empty element takes no room.
void show(Rml::Element *element, bool shown) {
  if (element == nullptr) {
    return;
  }
  if (shown) {
    element->RemoveProperty("display");
  } else {
    element->SetProperty("display", "none");
  }
}

} // namespace

UpdateRows::UpdateRows(Rml::Element *root, Game *game) : Component(root), mGame(game) {
  Rml::ElementDocument *document = root != nullptr ? root->GetOwnerDocument() : nullptr;
  if (document == nullptr) {
    return;
  }
  mNotice = LiveText(document->GetElementById("update_notice"));
  mDetails = LiveText(document->GetElementById("update_details"));
  show(mNotice.element(), false);
  if (mGame == nullptr || mGame->updates == nullptr) {
    show(document->GetElementById("updates"), false);
  }
}

void UpdateRows::update() {
  if (mGame != nullptr && mGame->updates != nullptr) {
    const psx::host::UpdateNotice notice = mGame->updates->notice();
    mNotice.set_text(notice.headline);
    show(mNotice.element(), !notice.headline.empty());
    mDetails.set_text(notice.details);
  }
  Component::update();
}

std::unique_ptr<RowBinding> UpdateRows::bind(std::string_view id, Game *game) {
  if (id == kUpdate) {
    return std::make_unique<UpdateBinding>(game);
  }
  return std::make_unique<CheckBinding>(game);
}

} // namespace psx::ui
