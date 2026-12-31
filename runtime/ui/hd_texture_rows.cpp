#include "hd_texture_rows.h"

#include "game.h"
#include "rml_text.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

#include <string>

namespace psx::ui {
namespace {

constexpr const char *kPage = "hd_textures";
constexpr const char *kLines = "hd_texture_lines";
constexpr std::string_view kAddFolder = "hd_add_folder";
constexpr std::string_view kAddZip = "hd_add_zip";
constexpr std::string_view kOpenFolder = "hd_open_folder";
constexpr std::string_view kForget = "hd_forget";
#if defined(__ANDROID__)
constexpr bool kFolders = false; // an app may not read the player's folders, nor open its own
#else
constexpr bool kFolders = true;
#endif

constexpr const char *kRows =
    "<select-button action=\"hd_add_folder\" help=\"A pack made for DuckStation or Beetle PSX HW, unpacked. It stays "
    "where it is.\"><key>Choose a folder</key></select-button>"
    "<select-button action=\"hd_add_zip\" help=\"The same pack as a .zip file, as it was downloaded.\"><key>Choose a "
    ".zip "
    "file</key></select-button>"
    "<select-button action=\"hd_open_folder\" help=\"Packs in this folder are found by themselves.\"><key>Open "
    "the textures folder</key></select-button>"
    "<select-button action=\"hd_forget\" help=\"The chosen packs are no longer used. Their files "
    "stay.\"><key>Remove "
    "chosen packs</key></select-button>"
    "<div id=\"hd_texture_lines\" class=\"readout\"></div>";
constexpr const char *kSwitchRow =
    "<select-button toggle=\"visual_packs\" help=\"Draws the pictures of the packs in place of the game's own.\">"
    "<key>Use HD textures</key><value></value></select-button>";

class SwitchBinding final : public RowBinding {
public:
  explicit SwitchBinding(Game *game) : mGame(game) {}
  bool available() const override {
    return mGame != nullptr;
  }
  bool text(std::string &out) const override {
    out = mGame->hdTextures.value();
    return true;
  }
  void step(int) override {
    mGame->mods.visualPacks = mGame->mods.visualPacks == 0 ? 1 : 0;
    mGame->mods.save();
  }
  long values() const override {
    return 2;
  }

private:
  Game *mGame;
};

class PackAction final : public RowBinding {
public:
  PackAction(Game *game, std::string_view id) : mGame(game), mId(id) {}
  bool available() const override {
    return mGame != nullptr && (kFolders || mId == kAddZip);
  }
  bool offered() const override {
    return mId != kForget || mGame->hdTextures.anyChosen();
  }
  void step(int) override {
    mods::HdTextures &packs = mGame->hdTextures;
    if (mId == kForget) {
      packs.forgetChosen();
    } else if (mId == kOpenFolder) {
      packs.openFolder();
    } else {
      packs.ask(mId == kAddFolder);
    }
  }

private:
  Game *mGame;
  std::string mId;
};

} // namespace

void HdTextureRows::author(Rml::ElementDocument &document, bool pages) {
  Rml::Element *row = document.QuerySelector("[toggle=\"visual_packs\"]");
  if (row == nullptr) {
    return;
  }
  Rml::Element *pane = row->GetParentNode();
  if (pages) {
    row->RemoveAttribute("toggle");
    row->SetAttribute("open", kPage);
    row->SetAttribute("help", "For a texture pack that fans made for this game. None comes with the port.");
    row->SetInnerRML("<key>HD textures</key>");
    Rml::ElementPtr page = document.CreateElement("pane");
    page->SetId(kPage);
    page->SetAttribute("title", "HD textures");
    page->SetInnerRML(std::string(kSwitchRow) + kRows);
    pane->GetParentNode()->AppendChild(std::move(page));
    return;
  }
  row->SetInnerRML("<key>HD textures</key><value></value>");
  Rml::ElementPtr rows = document.CreateElement("div");
  rows->SetInnerRML(kRows);
  pane->InsertBefore(std::move(rows), row->GetNextSibling());
}

HdTextureRows::HdTextureRows(Rml::Element *root, Game *game) : Component(root), mGame(game) {
  if (Rml::ElementDocument *document = root != nullptr ? root->GetOwnerDocument() : nullptr) {
    mLines = LiveText(document->GetElementById(kLines));
  }
}

void HdTextureRows::update() {
  if (mGame != nullptr && mLines.element() != nullptr) {
    mGame->hdTextures.sync();
    std::string markup;
    for (const std::string &line : mGame->hdTextures.lines()) {
      markup += "<p>" + rmlTextMarkup(line) + "</p>";
    }
    mLines.set_markup(markup);
  }
  Component::update();
}

bool HdTextureRows::knows(std::string_view id) {
  return id == kSwitch || id == kAddFolder || id == kAddZip || id == kOpenFolder || id == kForget;
}

std::unique_ptr<RowBinding> HdTextureRows::bind(std::string_view id, Game *game) {
  if (id == kSwitch) {
    return std::make_unique<SwitchBinding>(game);
  }
  return std::make_unique<PackAction>(game, id);
}

} // namespace psx::ui
