#include "hd_textures.h"

#include "fs_util.h"
#include "game.h"
#include "open_folder.h"
#include "path_text.h"
#include "render_device.h"

#include <setup_ui/system_dialog.h>

#include <SDL3/SDL.h>
#include <lucent/log.h>

#include <algorithm>
#include <chrono>
#include <iterator>
#include <system_error>
#include <utility>

namespace psx::mods {
namespace {

constexpr std::string_view kFolder = "hd-textures";
constexpr std::string_view kList = "packs.txt";
// Frames of play after which packs that match nothing are called wrong for this game.
constexpr std::uint64_t kLongEnough = 1800;

// The packs at `mods`, then at `paths`, then those put into `folder`.
std::shared_ptr<const TexturePacks> find(std::vector<std::filesystem::path> mods,
                                         std::vector<std::filesystem::path> paths,
                                         const std::optional<std::filesystem::path> &folder) {
  if (folder) {
    std::error_code failed;
    std::vector<std::filesystem::path> put;
    for (const std::filesystem::directory_entry &entry : std::filesystem::directory_iterator(*folder, failed)) {
      if (entry.is_directory(failed) || platform::pathText(entry.path().extension()) != ".txt") {
        put.push_back(entry.path());
      }
    }
    std::ranges::sort(put);
    paths.insert(paths.end(), put.begin(), put.end());
  }
  paths.insert(paths.begin(), std::make_move_iterator(mods.begin()), std::make_move_iterator(mods.end()));
  std::vector<TexturePack> packs;
  for (std::filesystem::path &path : paths) {
    TexturePack &pack = packs.emplace_back(std::move(path));
    lucent::info("textures",
                 "pack {}: {} image(s), {} of a kind not supported{}{}",
                 platform::pathText(pack.path()),
                 pack.images().size(),
                 pack.unsupported(),
                 pack.problem().empty() ? "" : ": ",
                 pack.problem());
  }
  return std::make_shared<const TexturePacks>(std::move(packs));
}

#if defined(__ANDROID__)
// Android's picker answers with a document only this run may read, so the archive is copied into the game's own folder.
std::optional<std::filesystem::path> kept(const std::filesystem::path &document, const std::filesystem::path &folder) {
  const std::filesystem::path target =
      folder / ("pack-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) + ".zip");
  std::string error;
  Fs::ensureParentDirs(target.string());
  SDL_IOStream *source = SDL_IOFromFile(document.c_str(), "rb");
  SDL_IOStream *sink = source != nullptr ? SDL_IOFromFile(target.c_str(), "wb") : nullptr;
  bool copied = sink != nullptr;
  std::vector<std::uint8_t> block(std::size_t{4} << 20);
  while (copied) {
    const std::size_t got = SDL_ReadIO(source, block.data(), block.size());
    if (got == 0) {
      copied = SDL_GetIOStatus(source) == SDL_IO_STATUS_EOF;
      break;
    }
    copied = SDL_WriteIO(sink, block.data(), got) == got;
  }
  if (source != nullptr) {
    SDL_CloseIO(source);
  }
  copied = sink != nullptr && SDL_CloseIO(sink) && copied;
  if (!copied) {
    lucent::error("textures", "cannot copy {}: {}", document.string(), SDL_GetError());
    std::error_code gone;
    std::filesystem::remove(target, gone);
    return std::nullopt;
  }
  return target;
}
#endif

std::string counted(std::size_t count, std::string_view one, std::string_view many) {
  return std::to_string(count) + " " + std::string(count == 1 ? one : many);
}

} // namespace

HdTextures::HdTextures(Game &game) : game_(game) {}
HdTextures::~HdTextures() = default;

std::optional<std::filesystem::path> HdTextures::folder() const {
  const std::optional<std::filesystem::path> data = game_.userDataDirectory();
  return data ? std::optional(*data / kFolder) : std::nullopt;
}

void HdTextures::search() {
  if (searching_.valid()) {
    again_ = true;
    return;
  }
  searching_ = on_ ? std::async(std::launch::async, find, mods_, chosen_, folder())
                   : std::async(std::launch::async, find, mods_, std::vector<std::filesystem::path>(), std::nullopt);
}

void HdTextures::sync() {
  if (!listed_) {
    listed_ = true;
    std::string error;
    const std::optional<std::filesystem::path> list = folder();
    const std::string path = list ? platform::pathText(*list / kList) : std::string();
    const std::optional<std::vector<std::uint8_t>> text =
        list && Fs::exists(path) ? Fs::readFile(path, error) : std::nullopt;
    std::string line;
    for (const std::uint8_t letter : text.value_or(std::vector<std::uint8_t>())) {
      if (letter != '\n') {
        line += static_cast<char>(letter);
      } else if (!line.empty()) {
        chosen_.push_back(platform::pathOf(std::exchange(line, {})));
      }
    }
  }
  if (asked_) {
    const setup_ui::SystemDialog::Answer answer = asked_->answer();
    using State = setup_ui::SystemDialog::State;
    if (answer.state != State::Open) {
      asked_.reset();
    }
    if (answer.state == State::Chosen) {
      add(answer.paths.front());
    } else if (answer.state == State::Failed) {
      lucent::warn("textures", "the file window failed: {}", answer.error);
      trouble_ =
          "The file window did not open. Drop the pack on the game's window instead, or put it in the textures folder.";
    }
  }
  const bool on = game_.mods.visualPacks != 0;
  if (on != on_) {
    on_ = on;
    frames_ = 0;
    if (!on && mods_.empty()) {
      game_.textureReplacements.usePacks(nullptr);
    } else {
      search();
    }
  }
  if (searching_.valid() && searching_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    packs_ = searching_.get();
    if (std::exchange(again_, false)) {
      search();
    } else if (on_ || !mods_.empty()) {
      frames_ = 0;
      game_.textureReplacements.usePacks(packs_->images().empty() ? nullptr : packs_);
    }
  }
}

void HdTextures::useMods(std::vector<std::filesystem::path> mods) {
  if (mods == mods_) {
    return;
  }
  mods_ = std::move(mods);
  if (on_ || !mods_.empty()) {
    search();
  } else {
    game_.textureReplacements.usePacks(nullptr);
  }
}

void HdTextures::save() const {
  const std::optional<std::filesystem::path> in = folder();
  if (!in) {
    return;
  }
  std::string text;
  for (const std::filesystem::path &path : chosen_) {
    text += platform::pathText(path) + "\n";
  }
  std::string error;
  if (!Fs::writeFile(platform::pathText(*in / kList), text.data(), text.size(), error)) {
    lucent::error("textures", "cannot keep the list of packs: {}", error);
  }
}

void HdTextures::add(const std::filesystem::path &path) {
  trouble_.clear();
  std::filesystem::path pack = path;
#if defined(__ANDROID__)
  const std::optional<std::filesystem::path> in = folder();
  if (!in || !kept(path, *in)) {
    trouble_ = "The archive could not be copied. Is there enough free space?";
    return;
  }
#else
  std::erase(chosen_, pack);
  chosen_.insert(chosen_.begin(), std::move(pack));
  save();
#endif
  if (game_.mods.visualPacks == 0) {
    game_.mods.visualPacks = 1;
    game_.mods.save();
  } else {
    search();
  }
}

void HdTextures::forgetChosen() {
  chosen_.clear();
  save();
  if (on_) {
    search();
  }
}

void HdTextures::ask(bool folder) {
  trouble_.clear();
  setup_ui::DialogRequest request;
  request.kind = folder ? setup_ui::DialogRequest::Kind::Folder : setup_ui::DialogRequest::Kind::File;
  request.window = game_.renderDevice.window().window();
  if (!folder) {
    request.filters = {{.name = "Texture pack (ZIP)", .endings = "zip"}};
  }
  asked_ = std::make_unique<setup_ui::SystemDialog>(request);
}

void HdTextures::openFolder() {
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

std::string HdTextures::value() const {
  if (game_.mods.visualPacks == 0) {
    return "Off";
  }
  if (searching_.valid()) {
    return "Looking...";
  }
  const bool any = (packs_ && !packs_->images().empty()) || game_.visualPack.holdsAny();
  return any ? "On" : "No pack found";
}

void HdTextures::describe(const TexturePack &pack, std::vector<std::string> &out) const {
  if (!pack.problem().empty()) {
    out.push_back(pack.name() + ": " + pack.problem());
    return;
  }
  const std::string_view kind = pack.format() == TexturePack::Format::DuckStation ? "DuckStation" : "Beetle PSX HW";
  std::string line = pack.name() + ": " + counted(pack.images().size(), "picture", "pictures") + ", made for " +
                     std::string(kind) + ".";
  if (pack.unsupported() != 0) {
    line += " " + counted(pack.unsupported(), "more is", "more are") + " of a kind that cannot be used yet.";
  }
  out.push_back(std::move(line));
  if (game_.title != nullptr && !pack.serial().empty() &&
      plainSerial(pack.serial()) != plainSerial(game_.title->serial)) {
    out.push_back("It is for " + pack.serial() + ", another game or version. This is " +
                  std::string(game_.title->serial) + ".");
  }
}

std::vector<std::string> HdTextures::lines() const {
  std::vector<std::string> out;
  if (!trouble_.empty()) {
    out.push_back(trouble_);
  }
  if (game_.mods.visualPacks == 0) {
    return out;
  }
  if (packs_) {
    for (const TexturePack &pack : packs_->packs()) {
      if (std::ranges::find(mods_, pack.path()) == mods_.end()) {
        describe(pack, out);
      }
    }
  }
  if (searching_.valid() || !packs_) {
    return out;
  }
  if (packs_->packs().size() <= mods_.size()) {
    out.emplace_back("Drop a pack on the game's window, or choose one here. It may be a folder or a .zip file.");
    return out;
  }
  const present::PackArt::Counts &counts = game_.textureReplacements.packCounts();
  if (counts.matched != 0) {
    out.push_back(counted(counts.matched, "picture", "pictures") + " used so far.");
  } else if (counts.images != 0) {
    out.emplace_back(
        frames_ < kLongEnough
            ? "None used yet. Play a little to see whether they fit this game."
            : "None fits what the game has shown so far. The pack may be for another version of the game.");
  }
  if (counts.unreadable != 0) {
    out.push_back(counted(counts.unreadable, "picture", "pictures") + " could not be read. Use .png or .jpg.");
  }
  return out;
}

} // namespace psx::mods
