#include "player_mods.h"

#include "disc_file.h"
#include "fs_util.h"
#include "game.h"
#include "open_folder.h"
#include "pack_hash.h"
#include "path_text.h"
#include "render_device.h"
#include "title_catalog.h"

#include <setup_ui/system_dialog.h>

#include <SDL3/SDL.h>
#include <lucent/log.h>
#include <lucent/text.h>

#include <algorithm>
#include <chrono>
#include <iterator>
#include <system_error>
#include <utility>

namespace psx::mods {
namespace {

constexpr std::string_view kFolder = "mods";
constexpr std::string_view kList = "mods.txt";
constexpr std::string_view kOn = "on ";
constexpr std::string_view kOff = "off ";

#if defined(__ANDROID__)
// Android's picker answers with a document only this run may read, and its name is not a file's.
bool copied(const std::filesystem::path &from, const std::filesystem::path &to) {
  std::size_t size = 0;
  void *bytes = SDL_LoadFile(from.c_str(), &size);
  const bool done = bytes != nullptr && SDL_SaveFile(to.c_str(), bytes, size);
  SDL_free(bytes);
  return done;
}
std::string fileNameOf(const std::filesystem::path & /*path*/) {
  return "mod-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) + ".zip";
}
#else
bool copied(const std::filesystem::path &from, const std::filesystem::path &to) {
  std::error_code failed;
  std::filesystem::copy(
      from, to, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, failed);
  return !failed;
}
std::string fileNameOf(const std::filesystem::path &path) {
  return platform::pathText(path.has_filename() ? path.filename() : path.parent_path().filename());
}
#endif

} // namespace

PlayerMods::PlayerMods(Game &game) : game_(game) {}
PlayerMods::~PlayerMods() = default;

std::optional<std::filesystem::path> PlayerMods::folder() const {
  const std::optional<std::filesystem::path> data = game_.userDataDirectory();
  return data ? std::optional(*data / kFolder) : std::nullopt;
}

void PlayerMods::start() {
  list();
  layOver();
  changed();
}

// The mods of the folder, in the order kept before; new ones on, before the rest.
void PlayerMods::list() {
  const std::optional<std::filesystem::path> in = folder();
  if (!in) {
    return;
  }
  std::vector<std::filesystem::path> found;
  std::error_code failed;
  for (const std::filesystem::directory_entry &entry : std::filesystem::directory_iterator(*in, failed)) {
    if (platform::pathText(entry.path().extension()) != ".txt" && PlayerMod::isOne(entry.path())) {
      found.push_back(entry.path());
    }
  }
  std::ranges::sort(found);

  std::vector<std::pair<std::string, bool>> kept;
  std::string error;
  const std::string path = platform::pathText(*in / kList);
  const auto text = Fs::exists(path) ? Fs::readFile(path, error) : std::nullopt;
  std::string line;
  for (const std::uint8_t letter : text.value_or(std::vector<std::uint8_t>())) {
    if (letter != '\n') {
      line += static_cast<char>(letter);
      continue;
    }
    const bool on = line.starts_with(kOn);
    if (on || line.starts_with(kOff)) {
      kept.emplace_back(line.substr((on ? kOn : kOff).size()), on);
    }
    line.clear();
  }
  const auto placeOf = [&kept](const std::filesystem::path &mod) {
    return std::ranges::find(kept, platform::pathText(mod.filename()), &std::pair<std::string, bool>::first) -
           kept.begin();
  };
  const auto known = static_cast<std::ptrdiff_t>(kept.size());
  std::ranges::stable_sort(found, {}, [&](const std::filesystem::path &mod) {
    return placeOf(mod) == known ? -1 : placeOf(mod);
  });

  const std::string_view serial = game_.title != nullptr ? game_.title->serial : std::string_view();
  const std::string_view slug = game_.title != nullptr ? game_.title->slug : std::string_view();
  for (const std::filesystem::path &mod : found) {
    const std::ptrdiff_t place = placeOf(mod);
    Entry &entry = entries_.emplace_back();
    entry.mod = std::make_shared<const PlayerMod>(mod);
    entry.on = place == known || kept[static_cast<std::size_t>(place)].second;
    entry.problem =
        !entry.mod->problem().empty() ? entry.mod->problem() : entry.mod->misfit(serial, slug, game_.buildIdentity);
  }
}

void PlayerMods::layOver() {
  auto edits = std::make_shared<DiscEdits>();
  for (Entry &entry : entries_) {
    if (entry.on && entry.problem.empty() && entry.mod->changesDisc()) {
      if (!game_.runtime.takesDiscMods()) {
        entry.problem = "This game cannot take mods that change its disc's files yet.";
        continue;
      }
      const auto changes = entry.mod->discChanges(game_.disc, entry.notes, entry.problem);
      entry.applied = changes && edits->add(game_.disc, *changes, entry.problem);
      for (const DiscEdits::Change &change : changes.value_or(std::vector<DiscEdits::Change>())) {
        entry.stamp ^= platform::crc32Of(change.edits->write());
      }
    }
    if (!entry.problem.empty() && entry.on) {
      lucent::warn("mods", "{} is not used: {}", entry.mod->title(), entry.problem);
    } else {
      lucent::info("mods",
                   "{} by {}: {}",
                   entry.mod->title(),
                   entry.mod->authors().empty() ? "nobody named" : entry.mod->authors(),
                   entry.on ? "on" : "off");
    }
    for (const std::string &note : entry.notes) {
      lucent::warn("mods", "{}: {}", entry.mod->title(), note);
    }
  }
  if (edits->empty()) {
    return;
  }
  edits_ = edits;
  game_.disc.setLayer([edits](std::unique_ptr<psx::cd::DiscImage> image) {
    return DiscEdits::over(edits, std::move(image));
  });
}

void PlayerMods::changed() {
  std::vector<std::filesystem::path> pictures;
  for (const Entry &entry : entries_) {
    if (entry.counts() && entry.mod->pictures()) {
      pictures.push_back(entry.mod->path());
    }
  }
  game_.hdTextures.useMods(std::move(pictures));
  game_.voiceClips.renew();
}

void PlayerMods::save() const {
  const std::optional<std::filesystem::path> in = folder();
  if (!in) {
    return;
  }
  std::string text;
  for (const Entry &entry : entries_) {
    text += std::string(entry.on ? kOn : kOff) + entry.mod->id() + "\n";
  }
  std::string error;
  if (!Fs::writeFile(platform::pathText(*in / kList), text.data(), text.size(), error)) {
    lucent::error("mods", "cannot keep the list of mods: {}", error);
  }
}

void PlayerMods::flip(std::size_t entry) {
  trouble_.clear();
  entries_.at(entry).on = !entries_.at(entry).on;
  save();
  changed();
}

void PlayerMods::putFirst(int dir) {
  if (entries_.size() < 2) {
    return;
  }
  // The rest keep their order behind it.
  if (dir > 0) {
    std::ranges::rotate(entries_, entries_.begin() + 1);
  } else {
    std::ranges::rotate(entries_, entries_.end() - 1);
  }
  save();
  changed();
}

bool PlayerMods::waits() const {
  return std::ranges::any_of(entries_, &Entry::waits);
}

void PlayerMods::add(const std::filesystem::path &path) {
  trouble_.clear();
  const std::optional<std::filesystem::path> in = folder();
  if (!in) {
    trouble_ = "There is no folder to keep mods in.";
    return;
  }
  const PlayerMod judged(path);
  if (!judged.problem().empty()) {
    trouble_ = judged.problem();
    return;
  }
  std::error_code failed;
  std::filesystem::create_directories(*in, failed);
  const std::filesystem::path target = *in / platform::pathOf(fileNameOf(path));
  if (!std::filesystem::equivalent(path, target, failed) && !copied(path, target)) {
    trouble_ = "The mod could not be copied. Is there enough free space?";
    return;
  }
  const auto same = std::ranges::find_if(entries_, [&target](const Entry &entry) {
    return entry.mod->path() == target;
  });
  Entry fresh{.mod = std::make_shared<const PlayerMod>(target), .on = true};
  fresh.problem = fresh.mod->misfit(game_.title != nullptr ? game_.title->serial : std::string_view(),
                                    game_.title != nullptr ? game_.title->slug : std::string_view(),
                                    game_.buildIdentity);
  if (fresh.problem.empty() && fresh.mod->changesDisc() && !game_.runtime.takesDiscMods()) {
    fresh.problem = "This game cannot take mods that change its disc's files yet.";
  }
  if (same != entries_.end() && same->applied) {
    // The older copy's disc changes are in the machine until the next start.
    same->on = true;
    same->renewed = true;
  } else {
    if (same != entries_.end()) {
      entries_.erase(same);
    }
    entries_.insert(entries_.begin(), std::move(fresh));
  }
  save();
  changed();
}

void PlayerMods::ask() {
  trouble_.clear();
  setup_ui::DialogRequest request;
  request.kind = setup_ui::DialogRequest::Kind::File;
  request.window = game_.renderDevice.window().window();
  request.filters = {{.name = "Mod (ZIP)", .endings = "zip"}};
  asked_ = std::make_unique<setup_ui::SystemDialog>(request);
}

void PlayerMods::sync() {
  if (!asked_) {
    return;
  }
  using State = setup_ui::SystemDialog::State;
  const setup_ui::SystemDialog::Answer answer = asked_->answer();
  if (answer.state != State::Open) {
    asked_.reset();
  }
  if (answer.state == State::Chosen) {
    add(answer.paths.front());
  } else if (answer.state == State::Failed) {
    lucent::warn("mods", "the file window failed: {}", answer.error);
    trouble_ = "The file window did not open. Drop the mod on the game's window instead.";
  }
}

void PlayerMods::openFolder() {
  trouble_.clear();
  const std::optional<std::filesystem::path> in = folder();
  std::error_code failed;
  if (in) {
    std::filesystem::create_directories(*in, failed);
  }
  if (!in || failed || !platform::openFolder(*in)) {
    trouble_ = "The folder did not open. It is " + (in ? platform::pathText(*in) : std::string());
  }
}

std::string_view PlayerMods::text(std::string_view original) const {
  for (const Entry &entry : entries_) {
    if (entry.counts()) {
      const PlayerMod::Texts &texts = entry.mod->portTexts();
      if (const auto at = std::ranges::find(texts, original, &PlayerMod::Texts::value_type::first); at != texts.end()) {
        return at->second;
      }
    }
  }
  return original;
}

double PlayerMods::value(std::string_view name, double usual, double least, double most) const {
  for (const Entry &entry : entries_) {
    if (const std::optional<double> set = entry.counts() ? entry.mod->value(name) : std::nullopt) {
      return std::clamp(*set, least, most);
    }
  }
  return usual;
}

std::span<const present::OutlineFont> PlayerMods::fonts(std::span<const present::OutlineFont> title) const {
  const bool any = std::ranges::any_of(entries_, [](const Entry &entry) {
    const PlayerMod::Letters &letters = entry.mod->letters();
    return entry.counts() && (letters.disc || !letters.font.empty() || !letters.words.empty() ||
                              !letters.cells.empty() || !entry.mod->portTexts().empty());
  });
  if (!any || title.empty()) {
    return title;
  }
  auto made = std::make_unique<Fonts>(); // each time: a title's own may follow its guest's tables
  made->fonts.assign(title.begin(), title.end());
  made->glyphs.reserve(title.size());
  for (present::OutlineFont &font : made->fonts) {
    std::vector<present::OutlineGlyph> &glyphs = made->glyphs.emplace_back(font.glyphs.begin(), font.glyphs.end());
    // The last mod of the list first, so the first one's word stands.
    for (auto entry = entries_.rbegin(); entry != entries_.rend(); ++entry) {
      if (!entry->counts()) {
        continue;
      }
      const PlayerMod::Letters &letters = entry->mod->letters();
      if (font.typeset && letters.disc) {
        std::erase_if(glyphs, [](const present::OutlineGlyph &glyph) {
          return glyph.button == 0 && glyph.text.empty();
        });
      }
      for (present::OutlineGlyph &glyph : glyphs) {
        const auto cell = std::ranges::find(letters.cells, glyph.codepoint, &PlayerMod::Cells::value_type::first);
        if (font.typeset && glyph.text.empty() && glyph.button == 0 && cell != letters.cells.end()) {
          glyph.codepoint = cell->second;
          glyph.face = present::OutlineFace::Text;
        }
      }
      const std::string &face = font.typeset ? letters.font : letters.words;
      if (!face.empty()) {
        font.textFace = made->faces.emplace_back(face).c_str();
      }
    }
    for (present::OutlineGlyph &glyph : glyphs) {
      if (glyph.text.empty() || !std::ranges::all_of(glyph.text, [](char32_t letter) {
            return letter < 0x80;
          })) {
        continue;
      }
      const std::string original(glyph.text.begin(), glyph.text.end());
      const std::string_view now = text(original);
      if (now != original) {
        std::u32string &word = made->words.emplace_back();
        for (const char letter : now) {
          word += static_cast<unsigned char>(letter);
        }
        // A word is lettered from the face itself, so its cells are the letters they stand for.
        for (const Entry &entry : entries_) {
          for (const auto &[from, to] : entry.counts() ? entry.mod->letters().cells : PlayerMod::Cells()) {
            std::ranges::replace(word, from, to);
          }
        }
        glyph.text = word;
      }
    }
    font.glyphs = glyphs;
  }
  fonts_ = std::move(made);
  return fonts_->fonts;
}

void PlayerMods::editFile(std::string_view path, std::vector<std::uint8_t> &bytes) {
  std::vector<std::uint8_t> edited;
  if (edits_ == nullptr || !edits_->holds(path)) {
    return;
  }
  if (psx::cd::readDiscFile(game_.disc, std::string(path).c_str(), edited)) {
    bytes = std::move(edited);
  } else {
    lucent::error("mods", "{} as the mods have it cannot be read; it stays as it is", path);
  }
}

ChangedCode PlayerMods::changedCode(std::string_view path, std::uint32_t fileAt, std::uint32_t base) {
  if (edits_ == nullptr || !edits_->holds(path)) {
    return {};
  }
  std::vector<std::uint8_t> original;
  const psx::cd::Disc::Original plain(game_.disc);
  psx::cd::readDiscFile(game_.disc, std::string(path).c_str(), original);
  return {*edits_, std::string(path), std::move(original), fileAt, base};
}

bool PlayerMods::hasVoices() const {
  return std::ranges::any_of(entries_, [](const Entry &entry) {
    return entry.counts() && entry.mod->hasVoices();
  });
}

std::optional<std::vector<std::uint8_t>> PlayerMods::voice(std::string_view name) const {
  for (const Entry &entry : entries_) {
    if (std::optional<std::vector<std::uint8_t>> sound = entry.counts() ? entry.mod->voice(name) : std::nullopt) {
      return sound;
    }
  }
  return std::nullopt;
}

std::string PlayerMods::inMachine() const {
  std::vector<std::string> lines;
  for (const Entry &entry : entries_) {
    if (entry.applied) {
      lines.push_back(lucent::format("{} [{:08X}]\n", entry.mod->title(), entry.stamp));
    }
  }
  std::ranges::sort(lines); // the player's order may change while they are in
  std::string out;
  for (const std::string &line : lines) {
    out += line;
  }
  return out;
}

std::string PlayerMods::described() const {
  std::string out;
  for (const Entry &entry : entries_) {
    if (entry.counts()) {
      out += (out.empty() ? "" : ", ") + entry.mod->title();
    }
  }
  return out;
}

} // namespace psx::mods
