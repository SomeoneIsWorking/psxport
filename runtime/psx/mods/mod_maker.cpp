#include "mod_maker.h"

#include "cd_position.h"
#include "disc.h"
#include "disc_edits.h"
#include "file_edits.h"
#include "fs_util.h"
#include "path_text.h"
#include "player_mod.h"
#include "title_selection.h"

#include <lucent/log.h>
#include <lucent/text.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace psx::mods {
namespace {

using Payload = std::array<std::uint8_t, kPayloadBytes>;

bool readPayload(psx::cd::Disc &disc, std::uint32_t lba, Payload &out) {
  std::array<std::uint8_t, psx::cd::kRawSectorBytes> raw{};
  if (!disc.readRaw(lba, raw.data(), static_cast<std::uint32_t>(raw.size()))) {
    return false;
  }
  std::memcpy(out.data(), raw.data() + kPayloadAt, out.size());
  return true;
}

// Where the original of a file has each block of kBlock bytes, so what moved inside the file is found again.
class Blocks {
public:
  static constexpr std::size_t kBlock = 16;

  Blocks(psx::cd::Disc &disc, const psx::cd::DiscFile &file) : disc_(disc), file_(file) {
    const std::uint32_t sectors = FileEdits::sectorsOf(file.size);
    const std::size_t step = file.size <= (8u << 20) ? 4 : file.size <= (64u << 20) ? 64 : kSectorData;
    Payload payload{};
    for (std::uint32_t s = 0; s < sectors && readPayload(disc, file.lba + s, payload); ++s) {
      for (std::size_t at = kPayloadData; at + kBlock <= payloadLength(payload); at += step) {
        if (!plain(&payload[at])) {
          places_.try_emplace(keyOf(&payload[at]), Place{s, static_cast<std::uint16_t>(at)});
        }
      }
    }
  }

  struct Place {
    std::uint32_t sector = 0;
    std::uint16_t at = 0;
  };
  // The longest run from `at` of `now` that the original has where its first block was found; 0 for none.
  std::size_t find(const Payload &now, std::size_t at, std::size_t length, Place &place) {
    if (at + kBlock > length || plain(&now[at])) {
      return 0;
    }
    const auto found = places_.find(keyOf(&now[at]));
    if (found == places_.end()) {
      return 0;
    }
    place = found->second;
    if (held_ != place.sector) {
      if (!readPayload(disc_, file_.lba + place.sector, payload_)) {
        return 0;
      }
      held_ = place.sector;
    }
    std::size_t same = 0;
    while (at + same < length && place.at + same < payloadLength(payload_) &&
           now[at + same] == payload_[place.at + same]) {
      ++same;
    }
    return same >= kBlock ? same : 0;
  }

private:
  // One byte repeated is no content to look for.
  static bool plain(const std::uint8_t *block) {
    return std::all_of(block, block + kBlock, [block](std::uint8_t byte) {
      return byte == *block;
    });
  }
  static std::uint64_t keyOf(const std::uint8_t *block) {
    std::uint64_t low = 0;
    std::uint64_t high = 0;
    std::memcpy(&low, block, sizeof low);
    std::memcpy(&high, block + sizeof low, sizeof high);
    return (low * 0x9E3779B97F4A7C15ull) ^ (high + (low >> 31));
  }

  psx::cd::Disc &disc_;
  psx::cd::DiscFile file_;
  std::unordered_map<std::uint64_t, Place> places_;
  std::optional<std::uint32_t> held_;
  Payload payload_{};
};

// What `now` on `changed` has that `was` on `original` has not; null when a sector cannot be read.
std::optional<FileEdits> differences(psx::cd::Disc &original,
                                     const psx::cd::DiscFile &was,
                                     psx::cd::Disc &changed,
                                     const psx::cd::DiscFile &now) {
  FileEdits edits{.originalSize = was.size, .size = now.size, .sectors = {}, .bytes = {}};
  const std::uint32_t originals = FileEdits::sectorsOf(was.size);
  std::optional<Blocks> blocks;
  for (std::uint32_t s = 0; s < FileEdits::sectorsOf(now.size); ++s) {
    Payload before{};
    Payload after{};
    if (!readPayload(changed, now.lba + s, after) || (s < originals && !readPayload(original, was.lba + s, before))) {
      return std::nullopt;
    }
    const std::size_t length = payloadLength(after);
    if (std::equal(after.begin(), after.begin() + static_cast<std::ptrdiff_t>(length), before.begin())) {
      continue;
    }
    if (!blocks) {
      blocks.emplace(original, was);
    }
    SectorEdit edit{.sector = s, .check = s < originals ? payloadCheck(before) : 0, .runs = {}};
    for (std::size_t at = 0; at < length;) {
      if (after[at] == before[at]) {
        ++at;
        continue;
      }
      Blocks::Place place;
      if (const std::size_t same = blocks->find(after, at, length, place); same != 0) {
        edit.runs.push_back({.at = static_cast<std::uint16_t>(at),
                             .length = static_cast<std::uint16_t>(same),
                             .copied = true,
                             .fromAt = place.at,
                             .fromSector = place.sector});
        at += same;
        continue;
      }
      edits.put(edit, at, after[at]);
      ++at;
    }
    edits.sectors.push_back(std::move(edit));
  }
  return edits;
}

bool writeManifest(const std::filesystem::path &mod, std::string_view serial) {
  const std::string path = platform::pathText(mod / PlayerMod::kManifest);
  if (Fs::exists(path)) {
    return true;
  }
  const std::string text = "{\n  \"name\": \"New mod\",\n  \"version\": \"1.0\",\n  \"authors\": [],\n"
                           "  \"about\": \"\",\n  \"credits\": \"\",\n  \"game\": \"" +
                           std::string(serial) + "\"\n}\n";
  std::string error;
  if (!Fs::writeFile(path, text.data(), text.size(), error)) {
    lucent::error("make-mod", "cannot write {}: {}", path, error);
    return false;
  }
  lucent::info("make-mod", "Wrote {}: fill in its name, authors and credits.", path);
  return true;
}

} // namespace

bool makeMod(const std::filesystem::path &original,
             const std::filesystem::path &changed,
             const std::filesystem::path &mod,
             std::span<const psx::host::TitleIdentity> titles) {
  psx::cd::Disc was;
  psx::cd::Disc now;
  for (const auto &[disc, path] : {std::pair{&was, &original}, std::pair{&now, &changed}}) {
    if (!disc->openImage(*path)) {
      lucent::error("make-mod", "{}: {}", platform::pathText(*path), disc->refusal());
      return false;
    }
  }
  const auto title = std::ranges::find_if(titles, [&was](const psx::host::TitleIdentity &one) {
    return static_cast<bool>(psx::host::selectDiscExecutable(was, one));
  });
  if (title == titles.end()) {
    lucent::error("make-mod", "The first disc has to be the original, unchanged game this port plays.");
    return false;
  }

  std::map<std::string, psx::cd::DiscFile> files;
  for (const auto &[name, file] : now.listFiles()) {
    files.emplace(DiscEdits::key(name), file);
  }
  std::size_t written = 0;
  std::size_t moved = 0;
  for (const auto &[path, file] : was.listFiles()) {
    const std::string name = DiscEdits::key(path);
    const auto other = files.find(name);
    if (other == files.end()) {
      lucent::warn("make-mod", "{} is not on the changed disc; a mod cannot take a file away, so it stays.", name);
      continue;
    }
    const psx::cd::DiscFile changedFile = other->second;
    files.erase(other);
    moved += changedFile.lba != file.lba ? 1 : 0;
    if (file.size == 0 || changedFile.size == 0) {
      continue;
    }
    if (Payload last{}; !readPayload(was, file.lba + FileEdits::sectorsOf(file.size) - 1, last)) {
      continue; // filler the original's own image ends before (Tomba! 2's ZZZ.DAT)
    }
    const std::optional<FileEdits> edits = differences(was, file, now, changedFile);
    if (!edits) {
      lucent::warn("make-mod", "{} could not be read whole on both discs; it is left out.", name);
      continue;
    }
    if (edits->sectors.empty() && edits->size == edits->originalSize) {
      continue;
    }
    const std::vector<std::uint8_t> bytes = edits->write();
    const std::string target = platform::pathText(mod / "disc" / platform::pathOf(name + ".edit"));
    std::string error;
    if (!Fs::writeFile(target, bytes.data(), bytes.size(), error)) {
      lucent::error("make-mod", "cannot write {}: {}", target, error);
      return false;
    }
    ++written;
    lucent::info("make-mod",
                 "{}: {} of {} sectors changed, {} new bytes{}",
                 name,
                 edits->sectors.size(),
                 FileEdits::sectorsOf(edits->size),
                 edits->bytes.size(),
                 edits->size > edits->originalSize ? ", longer than the original" : "");
  }
  for (const auto &[name, file] : files) {
    lucent::warn("make-mod", "{} is only on the changed disc; a mod cannot add files yet, so it is left out.", name);
  }
  if (moved != 0) {
    lucent::warn(
        "make-mod",
        "{} files lie elsewhere on the changed disc. That does no harm where the game finds its files by name; "
        "code changed to find them by place will not.",
        moved);
  }
  if (written == 0) {
    lucent::warn("make-mod", "The discs have the same files: there is nothing to make a mod of.");
    return false;
  }
  lucent::info("make-mod", "{} changed file(s) are in {}", written, platform::pathText(mod));
  return writeManifest(mod, title->serial);
}

} // namespace psx::mods
