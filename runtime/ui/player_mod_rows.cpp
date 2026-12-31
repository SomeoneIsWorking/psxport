#include "player_mod_rows.h"

#include "game.h"
#include "number_text.h"
#include "rml_text.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>

#include <optional>
#include <string>

namespace psx::ui {
namespace {

using mods::PlayerMods;

constexpr const char *kPage = "player_mods";
constexpr const char *kLines = "player_mod_lines";
constexpr std::string_view kMod = "player_mod_";
constexpr std::string_view kStart = "player_mods_start";
constexpr std::string_view kWinner = "player_mods_first";
constexpr std::string_view kAdd = "player_mods_add";
constexpr std::string_view kOpenFolder = "player_mods_folder";
#if defined(__ANDROID__)
constexpr bool kFolders = false; // an app may not open its own folder
#else
constexpr bool kFolders = true;
#endif

std::string rows() {
  std::string out =
      "<select-button action=\"player_mods_start\" help=\"Starts the game again with the mods as they are now. "
      "Anything since the last save is lost.\"><key>Start the game again</key></select-button>";
  for (std::size_t i = 0; i < PlayerMods::kShown; ++i) {
    const std::string id = std::string(kMod) + std::to_string(i);
    out += "<select-button toggle=\"" + id + "\" help=\"Turns this mod on or off.\"><key id=\"" + id +
           "_name\"></key><value></value></select-button>";
  }
  out +=
      "<select-button adjust=\"player_mods_first\" help=\"Where two mods change the same thing, this one's change is "
      "used.\"><key>Comes first</key><value></value></select-button>"
      "<select-button action=\"player_mods_add\" help=\"A mod as a .zip file. A copy goes into the mods folder.\">"
      "<key>Add a mod</key></select-button>"
      "<select-button action=\"player_mods_folder\" help=\"Mods put into this folder are found at the next "
      "start.\"><key>Open the mods folder</key></select-button>"
      "<div id=\"player_mod_lines\" class=\"readout\"></div>";
  return out;
}

const PlayerMods::Entry *entryOf(Game *game, std::string_view id) {
  const std::optional<std::uint64_t> at =
      game != nullptr && id.starts_with(kMod) ? config::parseUnsigned64(id.substr(kMod.size()), 10) : std::nullopt;
  return at && *at < game->playerMods.entries().size() ? &game->playerMods.entries()[static_cast<std::size_t>(*at)]
                                                       : nullptr;
}

class ModRow final : public RowBinding {
public:
  ModRow(Game *game, std::string_view id) : mGame(game), mId(id) {}
  bool available() const override {
    return mGame != nullptr;
  }
  bool offered() const override {
    return entryOf(mGame, mId) != nullptr;
  }
  bool text(std::string &out) const override {
    const PlayerMods::Entry *entry = entryOf(mGame, mId);
    if (entry != nullptr) {
      out = !entry->on ? "Off" : entry->problem.empty() ? "On" : "Not used";
      if (entry->waits()) {
        out += ", next start";
      }
    }
    return true;
  }
  void step(int /*dir*/) override {
    if (const PlayerMods::Entry *entry = entryOf(mGame, mId)) {
      mGame->playerMods.flip(static_cast<std::size_t>(entry - mGame->playerMods.entries().data()));
    }
  }
  long values() const override {
    return 2;
  }

private:
  Game *mGame;
  std::string mId;
};

class ModAction final : public RowBinding {
public:
  ModAction(Game *game, std::string_view id) : mGame(game), mId(id) {}
  bool available() const override {
    return mGame != nullptr && (kFolders || mId != kOpenFolder);
  }
  bool offered() const override {
    return mId == kStart ? mGame->playerMods.waits() : mId == kWinner ? mGame->playerMods.entries().size() > 1 : true;
  }
  bool text(std::string &out) const override {
    if (mId != kWinner || mGame->playerMods.entries().empty()) {
      return false;
    }
    out = mGame->playerMods.entries().front().mod->name();
    return true;
  }
  void step(int dir) override {
    PlayerMods &mods = mGame->playerMods;
    if (mId == kStart) {
      mGame->session.requestRestart();
    } else if (mId == kWinner) {
      mods.putFirst(dir);
    } else if (mId == kAdd) {
      mods.ask();
    } else {
      mods.openFolder();
    }
  }
  long values() const override {
    return mId == kWinner ? static_cast<long>(mGame->playerMods.entries().size()) : 0;
  }

private:
  Game *mGame;
  std::string mId;
};

std::string paragraph(std::string_view text) {
  return "<p>" + rmlTextMarkup(text) + "</p>";
}

} // namespace

void PlayerModRows::author(Rml::ElementDocument &document, bool pages) {
  Rml::Element *row = document.QuerySelector("[toggle=\"player_mods\"]");
  Rml::Element *packs = document.QuerySelector("[toggle=\"visual_packs\"]");
  if (row == nullptr && packs != nullptr) {
    row = packs->GetParentNode()->InsertBefore(document.CreateElement("select-button"), packs->GetNextSibling());
  }
  if (row == nullptr) {
    return;
  }
  Rml::Element *pane = row->GetParentNode();
  if (pages) {
    row->RemoveAttribute("toggle");
    row->SetAttribute("open", kPage);
    if (!row->HasAttribute("help")) {
      row->SetAttribute("help", "New text, pictures, voices and more, made by other players.");
    }
    row->SetInnerRML("<key>Mods</key>");
    Rml::ElementPtr page = document.CreateElement("pane");
    page->SetId(kPage);
    page->SetAttribute("title", "Mods");
    page->SetInnerRML(rows());
    pane->GetParentNode()->AppendChild(std::move(page));
    return;
  }
  Rml::ElementPtr group = document.CreateElement("div");
  group->SetInnerRML("<div class=\"section-heading spaced\">Mods</div>" + rows());
  pane->ReplaceChild(std::move(group), row);
}

PlayerModRows::PlayerModRows(Rml::Element *root, Game *game) : Component(root), mGame(game) {
  if (Rml::ElementDocument *document = root != nullptr ? root->GetOwnerDocument() : nullptr) {
    mLines = LiveText(document->GetElementById(kLines));
    for (std::size_t i = 0; i < PlayerMods::kShown; ++i) {
      mNames.emplace_back(document->GetElementById(std::string(kMod) + std::to_string(i) + "_name"));
    }
  }
}

void PlayerModRows::update() {
  if (mGame != nullptr && mLines.element() != nullptr) {
    PlayerMods &mods = mGame->playerMods;
    mods.sync();
    for (std::size_t i = 0; i < mNames.size() && i < mods.entries().size(); ++i) {
      mNames[i].set_text(mods.entries()[i].mod->title());
    }
    std::string markup = mods.trouble().empty() ? "" : paragraph(mods.trouble());
    if (mods.entries().empty()) {
      markup += paragraph("No mods yet. Drop one on the game's window, or add it here.");
    }
    for (const PlayerMods::Entry &entry : mods.entries()) {
      const mods::PlayerMod &mod = *entry.mod;
      std::string line = mod.title() + (mod.authors().empty() ? "" : " by " + mod.authors()) + ".";
      line += mod.about().empty() ? "" : " " + mod.about();
      line += mod.credits().empty() ? "" : " Credits: " + mod.credits();
      markup += paragraph(line);
      if (!entry.problem.empty()) {
        markup += paragraph("Not used. " + entry.problem);
      }
      for (const std::string &note : entry.notes) {
        markup += paragraph(note);
      }
    }
    mLines.set_markup(markup);
  }
  Component::update();
}

bool PlayerModRows::knows(std::string_view id) {
  return id.starts_with(kMod) || id == kStart || id == kWinner || id == kAdd || id == kOpenFolder;
}

std::unique_ptr<RowBinding> PlayerModRows::bind(std::string_view id, Game *game) {
  if (id.starts_with(kMod)) {
    return std::make_unique<ModRow>(game, id);
  }
  return std::make_unique<ModAction>(game, id);
}

} // namespace psx::ui
