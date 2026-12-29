#include "preset_rows.h"

#include "game.h"
#include "rml_text.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/StringUtilities.h>

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace psx::ui {
namespace {

using psx::game::Preset;

constexpr std::string_view kEntry = "preset";
constexpr const char *kChanges = "preset_changes";

struct Row {
  Preset preset;
  std::string_view id;
  const char *name;
  const char *help;
};
constexpr std::array<Row, 3> kRows{{
    {Preset::Vanilla, "preset_vanilla", "Vanilla", "The game as the console played it."},
    {Preset::Modern, "preset_modern", "Modern", "The same game, sharper, wider and smoother."},
    {Preset::Reimagined, "preset_reimagined", "Reimagined", "Modern, with new graphics over the game's own."},
}};
constexpr const char *kCustom = "Custom";

const Row *findRow(std::string_view id) {
  const auto found = std::ranges::find(kRows, id, &Row::id);
  return found != kRows.end() ? &*found : nullptr;
}

const char *nameOf(std::optional<Preset> preset) {
  return preset ? std::ranges::find(kRows, *preset, &Row::preset)->name : kCustom;
}

// The preset's row the focus is on.
const Row *focusedRow(Rml::Context *context) {
  for (Rml::Element *element = context != nullptr ? context->GetFocusElement() : nullptr; element != nullptr;
       element = element->GetParentNode()) {
    if (const Row *row = findRow(rmlAttributeText(*element, "action", ""))) {
      return row;
    }
  }
  return nullptr;
}

class EntryBinding final : public RowBinding {
public:
  EntryBinding(Game *game, std::function<void()> open) : mGame(game), mOpen(std::move(open)) {}
  bool text(std::string &out) const override {
    out = nameOf(mGame->presets.current());
    return true;
  }
  void step(int) override {
    mOpen();
  }

private:
  Game *mGame;
  std::function<void()> mOpen;
};

class PresetBinding final : public RowBinding {
public:
  PresetBinding(Game *game, Preset preset) : mGame(game), mPreset(preset) {}
  bool text(std::string &out) const override {
    out = mGame->presets.current() == mPreset ? "In use" : "";
    return true;
  }
  void step(int) override {
    mGame->presets.choose(mPreset);
  }

private:
  Game *mGame;
  Preset mPreset;
};

} // namespace

void PresetRows::author(Rml::ElementDocument &document, const Game *game) {
  if (game == nullptr || !game->runtime.offersPresets()) {
    return;
  }
  Rml::Element *root = document.QuerySelector("pane");
  if (root == nullptr || document.QuerySelector("tab-bar") != nullptr) {
    lucent::error("rmlui", "the presets need a menu of pages");
    return;
  }
  Rml::ElementPtr entry = document.CreateElement("select-button");
  entry->SetClass("preset", true);
  entry->SetAttribute("action", std::string(kEntry));
  entry->SetAttribute("help", "Sets many options at once.");
  entry->SetInnerRML("<key>Preset: <value></value></key>");
  // The way back to the game is no option: where it leads the page, the presets follow it.
  Rml::Element *first = root->QuerySelector("select-button");
  if (first != nullptr && rmlAttributeText(*first, "action", "") == "close") {
    first = first->GetNextSibling();
  }
  root->InsertBefore(std::move(entry), first);

  std::string rows;
  for (const Row &row : kRows) {
    if (game->presets.has(row.preset)) {
      rows += "<select-button class=\"preset\" action=\"" + std::string(row.id) + "\" help=\"" + row.help + "\"><key>" +
              row.name + "</key><value></value></select-button>";
    }
  }
  Rml::ElementPtr page = document.CreateElement("pane");
  page->SetId(kPage);
  page->SetAttribute("title", "Preset");
  page->SetInnerRML(rows + "<div id=\"" + kChanges + "\" class=\"readout\"></div>");
  root->GetParentNode()->AppendChild(std::move(page));
}

PresetRows::PresetRows(Rml::Element *root, Game *game) : Component(root), mGame(game) {
  if (Rml::ElementDocument *document = root != nullptr ? root->GetOwnerDocument() : nullptr) {
    mChanges = LiveText(document->GetElementById(kChanges));
  }
}

// The words of the option's own row, wherever the title's menu has it.
std::string PresetRows::rowName(const std::string &option, const std::string &otherwise) const {
  if (option.empty()) {
    return otherwise;
  }
  for (const char *wired : {"toggle", "adjust"}) {
    Rml::Element *key = mRoot->GetOwnerDocument()->QuerySelector("[" + std::string(wired) + "=\"" + option + "\"] key");
    if (key != nullptr) {
      return Rml::StringUtilities::DecodeRml(key->GetInnerRML());
    }
  }
  return otherwise;
}

void PresetRows::update() {
  const Row *row = mChanges.element() != nullptr ? focusedRow(mRoot->GetContext()) : nullptr;
  if (row != nullptr) {
    const std::vector<psx::game::Presets::Change> changes = mGame->presets.changes(row->preset);
    std::string markup =
        std::string("<p>") + (changes.empty() ? "Nothing to change." : "Choosing it changes:") + "</p>";
    for (const psx::game::Presets::Change &change : changes) {
      markup += "<span class=\"preset-change\">" +
                rmlTextMarkup(rowName(change.option, change.name) + ": " + change.from + " > " + change.to) + "</span>";
    }
    mChanges.set_markup(markup);
  }
  Component::update();
}

bool PresetRows::knows(std::string_view id) {
  return id == kEntry || findRow(id) != nullptr;
}

std::unique_ptr<RowBinding> PresetRows::bind(std::string_view id, Game *game, std::function<void()> open) {
  if (game == nullptr) {
    return nullptr;
  }
  if (const Row *row = findRow(id)) {
    return std::make_unique<PresetBinding>(game, row->preset);
  }
  return std::make_unique<EntryBinding>(game, std::move(open));
}

} // namespace psx::ui
