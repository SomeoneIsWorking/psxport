#include "player_mod.h"

#include "cd_position.h"
#include "disc_file.h"
#include "outline_text.h"
#include "path_text.h"
#include "texture_pack.h"

#include <lucent/json.h>
#include <lucent/text.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <utility>

namespace psx::mods {
namespace {

constexpr std::string_view kDiscFolder = "disc/";
constexpr std::string_view kEditEnding = ".edit";
constexpr std::string_view kVoicesFolder = "voices/";
constexpr std::size_t kClipName = 8; // letters
constexpr std::size_t kMostNotes = 8;

std::string textOf(const lucent::json::Value &root, std::string_view key) {
  const lucent::json::Value *value = root.find(key);
  return value != nullptr && value->string() != nullptr ? *value->string() : std::string();
}

// A string, or an array of them.
std::vector<std::string> listOf(const lucent::json::Value &root, std::string_view key) {
  std::vector<std::string> out;
  const lucent::json::Value *value = root.find(key);
  if (value == nullptr) {
    return out;
  }
  if (value->string() != nullptr) {
    out.push_back(*value->string());
  }
  if (value->array() != nullptr) {
    for (const lucent::json::Value &one : *value->array()) {
      if (one.string() != nullptr) {
        out.push_back(*one.string());
      }
    }
  }
  return out;
}

// The one letter of `text`; 0 for none or several.
char32_t letterOf(std::string_view text) {
  const std::u16string wide = lucent::text::utf8_to_utf16(text);
  return wide.size() == 1 ? char32_t{wide[0]} : 0;
}

// The numbers of "v1.2.3-4-gabc" or "1.2"; null when it names no version.
std::optional<std::array<int, 3>> versionOf(std::string_view text) {
  std::array<int, 3> parts{};
  const std::string number(text.substr(text.starts_with('v') ? 1 : 0));
  if (std::sscanf(number.c_str(), "%d.%d.%d", &parts[0], &parts[1], &parts[2]) < 2) {
    return std::nullopt;
  }
  return parts;
}

} // namespace

bool PlayerMod::isOne(const std::filesystem::path &path) {
  std::string error;
  const std::shared_ptr<const PackFiles> files = PackFiles::open(path, error);
  return files && std::ranges::any_of(files->names(), [](const std::string &name) {
           return name == kManifest ||
                  (name.ends_with("/" + std::string(kManifest)) && std::ranges::count(name, '/') == 1);
         });
}

PlayerMod::PlayerMod(std::filesystem::path path) : path_(std::move(path)) {
  files_ = PackFiles::open(path_, problem_);
  if (!files_) {
    return;
  }
  for (const std::string &name : files_->names()) {
    // The shortest wins: a mod's own folder may hold another mod.json further down.
    if ((name == kManifest || name.ends_with("/" + std::string(kManifest))) &&
        (prefix_.empty() || name.size() < prefix_.size() + kManifest.size())) {
      prefix_ = name.substr(0, name.size() - kManifest.size());
      if (prefix_.empty()) {
        break;
      }
    }
  }
  if (readManifest() && readLetters() && readTexts()) {
    listFiles();
  }
}

std::string PlayerMod::id() const {
  return platform::pathText(path_.filename());
}

std::string PlayerMod::title() const {
  const std::string shown = name_.empty() ? id() : name_;
  return version_.empty() ? shown : shown + " " + version_;
}

std::optional<std::vector<std::uint8_t>> PlayerMod::file(std::string_view name) const {
  const auto at = std::ranges::find(files_->names(), prefix_ + std::string(name));
  std::string error;
  return at != files_->names().end() ? files_->read(static_cast<std::size_t>(at - files_->names().begin()), error)
                                     : std::nullopt;
}

namespace {

// The JSON of `bytes`; an object, or null with `problem`.
std::optional<lucent::json::Value>
object(const std::vector<std::uint8_t> &bytes, std::string_view name, std::string &problem) {
  std::string error;
  std::string_view text(reinterpret_cast<const char *>(bytes.data()), bytes.size());
  if (text.starts_with("\xEF\xBB\xBF")) {
    text.remove_prefix(3);
  }
  std::optional<lucent::json::Value> root = lucent::json::parse(text, error);
  if (!root || root->object() == nullptr) {
    problem = "Its " + std::string(name) + " cannot be read" + (error.empty() ? "." : ": " + error + ".");
    return std::nullopt;
  }
  return root;
}

} // namespace

bool PlayerMod::readManifest() {
  const std::optional<std::vector<std::uint8_t>> bytes = file(kManifest);
  if (!bytes) {
    problem_ = "It has no mod.json.";
    return false;
  }
  const std::optional<lucent::json::Value> root = object(*bytes, kManifest, problem_);
  if (!root) {
    return false;
  }
  name_ = textOf(*root, "name");
  version_ = textOf(*root, "version");
  about_ = textOf(*root, "about");
  credits_ = textOf(*root, "credits");
  needs_ = textOf(*root, "needs");
  for (const std::string &author : listOf(*root, "authors")) {
    authors_ += (authors_.empty() ? "" : ", ") + author;
  }
  games_ = listOf(*root, "game");
  if (name_.empty() || games_.empty()) {
    problem_ = name_.empty() ? "Its mod.json gives no name." : "Its mod.json does not say which game it is for.";
    return false;
  }
  if (const lucent::json::Value *values = root->find("values"); values != nullptr && values->object() != nullptr) {
    for (const auto &[name, value] : *values->object()) {
      if (const std::optional<double> number = value.real()) {
        values_[name] = *number;
      }
    }
  }
  return true;
}

bool PlayerMod::readLetters() {
  const std::optional<std::vector<std::uint8_t>> bytes = file("letters.json");
  if (!bytes) {
    return true;
  }
  const std::optional<lucent::json::Value> root = object(*bytes, "letters.json", problem_);
  if (!root) {
    return false;
  }
  for (const auto &[key, into] : {std::pair{"font", &letters_.font}, std::pair{"words", &letters_.words}}) {
    const std::string named = textOf(*root, key);
    if (named.empty()) {
      continue;
    }
    if (named == "disc") {
      letters_.disc = true;
      continue;
    }
    std::optional<std::vector<std::uint8_t>> font = file(named);
    if (!font) {
      problem_ = "Its letters.json names " + named + ", which is not in it.";
      return false;
    }
    *into = present::OutlineText::addFace(std::move(*font));
    if (into->empty()) {
      problem_ = named + " is not a font that can be used.";
      return false;
    }
  }
  if (const lucent::json::Value *cells = root->find("cells"); cells != nullptr && cells->object() != nullptr) {
    for (const auto &[from, value] : *cells->object()) {
      const char32_t cell = letterOf(from);
      const char32_t letter = value.string() != nullptr ? letterOf(*value.string()) : 0;
      if (cell == 0 || cell > 0xFF || letter == 0) {
        problem_ = "Its letters.json has a cell that is not one letter: " + from + ".";
        return false;
      }
      letters_.cells.emplace_back(cell, letter);
    }
  }
  return true;
}

std::optional<std::string> PlayerMod::encoded(std::string_view text) const {
  std::string out;
  for (const char16_t letter : lucent::text::utf8_to_utf16(text)) {
    const auto cell = std::ranges::find(letters_.cells, char32_t{letter}, &Cells::value_type::second);
    const char32_t byte = cell != letters_.cells.end() ? cell->first : char32_t{letter};
    if (byte == 0 || byte > 0xFF) {
      return std::nullopt;
    }
    out += static_cast<char>(byte);
  }
  return out;
}

bool PlayerMod::readTexts() {
  const std::optional<std::vector<std::uint8_t>> bytes = file("texts.json");
  if (!bytes) {
    return true;
  }
  const std::optional<lucent::json::Value> root = object(*bytes, "texts.json", problem_);
  if (!root) {
    return false;
  }
  const auto take = [this](const lucent::json::Value &from, Texts &into) {
    if (from.object() == nullptr) {
      return true;
    }
    for (const auto &[original, value] : *from.object()) {
      const std::optional<std::string> was = encoded(original);
      const std::optional<std::string> now = value.string() != nullptr ? encoded(*value.string()) : std::nullopt;
      if (!was || was->empty() || !now) {
        problem_ = "Its texts.json has a text with a letter the game's font has no place for: " + original + ".";
        return false;
      }
      into.emplace_back(*was, *now);
    }
    return true;
  };
  if (const lucent::json::Value *port = root->find("port"); port != nullptr && !take(*port, portTexts_)) {
    return false;
  }
  if (const lucent::json::Value *game = root->find("game"); game != nullptr && game->object() != nullptr) {
    for (const auto &[name, texts] : *game->object()) {
      if (!take(texts, gameTexts_[DiscEdits::key(name)])) {
        return false;
      }
    }
  }
  return true;
}

void PlayerMod::listFiles() {
  const std::span<const std::string> names = files_->names();
  for (std::size_t i = 0; i < names.size(); ++i) {
    std::string_view name = names[i];
    if (!name.starts_with(prefix_)) {
      continue;
    }
    name.remove_prefix(prefix_.size());
    if (name.starts_with(kDiscFolder) && name.ends_with(kEditEnding)) {
      name.remove_prefix(kDiscFolder.size());
      edited_.emplace_back(DiscEdits::key(name.substr(0, name.size() - kEditEnding.size())), i);
    } else if (name.starts_with(kVoicesFolder)) {
      const std::string file = lucent::text::ascii_lower(name.substr(name.rfind('/') + 1));
      if (file.size() > kClipName && file.ends_with(".wav")) {
        voices_.emplace(file.substr(0, kClipName), i);
      }
    }
  }
  pictures_ = !TexturePack(path_).images().empty();
}

std::optional<std::vector<std::uint8_t>> PlayerMod::voice(std::string_view name) const {
  const auto at = voices_.find(name);
  std::string error;
  return at != voices_.end() ? files_->read(at->second, error) : std::nullopt;
}

std::string PlayerMod::misfit(std::string_view serial, std::string_view slug, std::string_view version) const {
  const bool fits = std::ranges::any_of(games_, [&](const std::string &game) {
    return plainSerial(game) == plainSerial(serial) || lucent::text::ascii_iequals(game, slug);
  });
  if (!fits) {
    return "It is for another game: " + games_.front() + ".";
  }
  const std::optional<std::array<int, 3>> wanted = versionOf(needs_);
  const std::optional<std::array<int, 3>> here = versionOf(version);
  if (wanted && here && *here < *wanted) {
    return "It needs version " + needs_ + " of this port or a newer one.";
  }
  return {};
}

std::optional<double> PlayerMod::value(std::string_view name) const {
  const auto at = values_.find(name);
  return at != values_.end() ? std::optional(at->second) : std::nullopt;
}

namespace {

// `texts` in `original`, a file of the disc, as edits of it: each stands whole between zero bytes and is replaced in
// every place, inside the room it and the zeros up to the next word leave.
FileEdits textEdits(const std::vector<std::uint8_t> &original,
                    const PlayerMod::Texts &texts,
                    std::string_view name,
                    std::vector<std::string> &notes) {
  FileEdits edits{.originalSize = static_cast<std::uint32_t>(original.size()),
                  .size = static_cast<std::uint32_t>(original.size()),
                  .sectors = {},
                  .bytes = {}};
  std::map<std::size_t, std::uint8_t> bytes; // the new byte at each changed place
  for (const auto &[was, now] : texts) {
    bool found = false;
    bool fits = false;
    std::size_t room = 0;
    for (auto at = std::search(original.begin(),
                               original.end(),
                               was.begin(),
                               was.end(),
                               [](std::uint8_t a, char b) {
                                 return a == static_cast<std::uint8_t>(b);
                               });
         at != original.end();
         at = std::search(at + 1, original.end(), was.begin(), was.end(), [](std::uint8_t a, char b) {
           return a == static_cast<std::uint8_t>(b);
         })) {
      const auto place = static_cast<std::size_t>(at - original.begin());
      std::size_t end = place + was.size();
      if ((place != 0 && original[place - 1] != 0) || end >= original.size() || original[end] != 0) {
        continue;
      }
      found = true;
      while (end + 1 < original.size() && (end + 1) % 4 != 0 && original[end + 1] == 0) {
        ++end;
      }
      room = end - place;
      if (now.size() > room) {
        continue;
      }
      fits = true;
      for (std::size_t i = 0; i < std::max(was.size(), now.size()); ++i) {
        const std::uint8_t byte = i < now.size() ? static_cast<std::uint8_t>(now[i]) : 0;
        if (original[place + i] != byte) {
          bytes[place + i] = byte;
        }
      }
    }
    if (!fits && notes.size() < kMostNotes) {
      notes.push_back(found ? "\"" + was + "\" keeps its text: the new one has " + std::to_string(now.size()) +
                                  " letters and there is room for " + std::to_string(room) + "."
                            : "\"" + was + "\" is not in " + std::string(name) + ".");
    }
  }
  for (const auto &[place, byte] : bytes) {
    const auto sector = static_cast<std::uint32_t>(place / kSectorData);
    if (edits.sectors.empty() || edits.sectors.back().sector != sector) {
      edits.sectors.push_back({.sector = sector, .check = 0, .runs = {}});
    }
    edits.put(edits.sectors.back(), kPayloadData + (place % kSectorData), byte);
  }
  return edits;
}

} // namespace

std::optional<std::vector<DiscEdits::Change>>
PlayerMod::discChanges(psx::cd::Disc &disc, std::vector<std::string> &notes, std::string &problem) const {
  std::vector<DiscEdits::Change> changes;
  for (const auto &[name, at] : edited_) {
    std::string error;
    const std::optional<std::vector<std::uint8_t>> bytes = files_->read(at, error);
    std::optional<FileEdits> edits = bytes ? FileEdits::read(*bytes, error) : std::nullopt;
    if (!edits) {
      problem = "Its changes to " + name + " cannot be read: " + error + ".";
      return std::nullopt;
    }
    changes.push_back({name, std::make_shared<const FileEdits>(std::move(*edits))});
  }
  const psx::cd::Disc::Original plain(disc);
  for (const auto &[name, texts] : gameTexts_) {
    std::vector<std::uint8_t> original;
    const std::optional<psx::cd::DiscFile> found = disc.findFile(name.c_str());
    if (!found || !psx::cd::readDiscFile(disc, name.c_str(), original)) {
      notes.push_back(name + (found ? " is too long to look for texts in." : " is not on this disc."));
      continue;
    }
    FileEdits edits = textEdits(original, texts, name, notes);
    if (edits.sectors.empty()) {
      continue;
    }
    for (SectorEdit &edit : edits.sectors) {
      std::array<std::uint8_t, psx::cd::kRawSectorBytes> raw{};
      disc.readRaw(found->lba + edit.sector, raw.data(), static_cast<std::uint32_t>(raw.size()));
      edit.check = payloadCheck(std::span(raw).subspan(kPayloadAt));
    }
    changes.push_back({name, std::make_shared<const FileEdits>(std::move(edits))});
  }
  return changes;
}

} // namespace psx::mods
