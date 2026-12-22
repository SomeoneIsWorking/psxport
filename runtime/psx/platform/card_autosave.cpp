// card_autosave.cpp — see card_autosave.h.
#include "card_autosave.h"

#include "memcard.h"
#include "rmlui_overlay.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <system_error>
#include <utility>

namespace psx::platform {

namespace {

// A copy file: the magic, the file name's length and bytes, the save's length and bytes, each length a u32 LE;
// then, in copies written since 2026-12-22, the time it was made (Unix seconds, u32 low and high) and whether the game
// saved by itself (a u32, 0 or 1).
constexpr std::array<char, 4> kMagic{'P', 'S', 'X', 'A'};
constexpr std::uint32_t kMaxBytes = Memcard::kBlockBytes;

void putU32(std::ofstream &out, std::uint32_t value) {
  const std::array<char, 4> bytes{static_cast<char>(value),
                                  static_cast<char>(value >> 8),
                                  static_cast<char>(value >> 16),
                                  static_cast<char>(value >> 24)};
  out.write(bytes.data(), bytes.size());
}

std::optional<std::uint32_t> getU32(std::ifstream &in) {
  std::array<unsigned char, 4> bytes{};
  if (!in.read(reinterpret_cast<char *>(bytes.data()), bytes.size())) {
    return std::nullopt;
  }
  return bytes[0] | (bytes[1] << 8) | (bytes[2] << 16) | (static_cast<std::uint32_t>(bytes[3]) << 24);
}

std::uint64_t unixSeconds(std::chrono::system_clock::time_point time) {
  return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(time.time_since_epoch()).count());
}

std::uint64_t modifiedAt(const std::filesystem::path &path) {
  std::error_code error;
  const std::filesystem::file_time_type modified = std::filesystem::last_write_time(path, error);
  if (error) {
    return 0;
  }
  const auto ago = std::filesystem::file_time_type::clock::now() - modified;
  const auto now = std::chrono::system_clock::now();
  return unixSeconds(now - std::chrono::duration_cast<std::chrono::system_clock::duration>(ago));
}

} // namespace

std::filesystem::path CardAutosave::copyPath(int age) const {
  card_.init(); // the path is known once the card is opened, which a title may not have done yet
  return copyPathOf(card_.path(), age);
}

std::filesystem::path CardAutosave::copyPathOf(const std::filesystem::path &card, int age) {
  std::string name = card.stem().string() + ".autosave";
  if (age > 0) {
    name += "." + std::to_string(age);
  }
  return card.parent_path() / (name + ".sav");
}

std::optional<CardAutosave::Copy> CardAutosave::read(int age) const {
  return readCopy(copyPath(age));
}

std::optional<CardAutosave::Copy> CardAutosave::readCopy(const std::filesystem::path &path) {
  std::ifstream in(path, std::ios::binary);
  std::array<char, 4> magic{};
  if (!in || !in.read(magic.data(), magic.size()) || magic != kMagic) {
    return std::nullopt;
  }
  Copy copy;
  const std::optional<std::uint32_t> nameLength = getU32(in);
  if (!nameLength || *nameLength > Memcard::kFrameSize) {
    return std::nullopt;
  }
  copy.fileName.resize(*nameLength);
  if (!in.read(copy.fileName.data(), static_cast<std::streamsize>(copy.fileName.size()))) {
    return std::nullopt;
  }
  const std::optional<std::uint32_t> bytes = getU32(in);
  if (!bytes || *bytes > kMaxBytes) {
    return std::nullopt;
  }
  copy.bytes.resize(*bytes);
  if (!in.read(reinterpret_cast<char *>(copy.bytes.data()), static_cast<std::streamsize>(copy.bytes.size()))) {
    return std::nullopt;
  }
  const std::optional<std::uint32_t> low = getU32(in);
  const std::optional<std::uint32_t> high = getU32(in);
  const std::optional<std::uint32_t> automatic = getU32(in);
  if (low && high && automatic) {
    copy.writtenAt = *low | (static_cast<std::uint64_t>(*high) << 32u);
    copy.automatic = *automatic != 0u;
  } else {
    copy.writtenAt = modifiedAt(path);
  }
  return copy;
}

std::vector<CardAutosave::KeptSave> CardAutosave::keptSaves() const {
  std::vector<KeptSave> saves;
  for (int age = 0; age <= kBackups; ++age) {
    std::optional<Copy> copy = read(age);
    if (!copy || std::ranges::any_of(saves, [&copy](const KeptSave &held) {
          return held.writtenAt == copy->writtenAt && held.fileName == copy->fileName && held.bytes == copy->bytes;
        })) {
      continue;
    }
    saves.push_back({.age = age,
                     .fileName = std::move(copy->fileName),
                     .bytes = std::move(copy->bytes),
                     .writtenAt = copy->writtenAt,
                     .automatic = copy->automatic});
  }
  std::ranges::stable_sort(saves, std::ranges::greater{}, &KeptSave::writtenAt);
  return saves;
}

void CardAutosave::adoptEarlier(const std::filesystem::path &earlierCard,
                                const std::filesystem::path &card,
                                std::string_view serial) {
  constexpr auto kReplace = std::filesystem::copy_options::overwrite_existing;
  std::error_code error;
  if (std::filesystem::exists(card, error) || !std::filesystem::is_regular_file(earlierCard, error)) {
    return;
  }
  // The card takes its name last, so a copy that was cut short leaves this file and no card, and runs again.
  std::filesystem::path unfinished = card;
  unfinished += ".part";
  if (!std::filesystem::exists(unfinished, error)) {
    for (int age = 0; age <= kBackups; ++age) {
      if (std::filesystem::exists(copyPathOf(card, age), error)) {
        return; // saves of its own
      }
    }
  }
  if (!std::filesystem::copy_file(earlierCard, unfinished, kReplace, error)) {
    lucent::error("card", "{} not copied to {}: {}", earlierCard.string(), unfinished.string(), error.message());
    return;
  }
  // A save file name carries its game's number: "BASCUS-94228..." for SCUS_942.28, "BASCUSP94454..." for SCUS_944.54.
  std::string number;
  std::ranges::copy_if(serial, std::back_inserter(number), [](char c) {
    return c >= '0' && c <= '9';
  });
  int kept = 0;
  for (int age = 0; !number.empty() && age <= kBackups; ++age) {
    const std::filesystem::path from = copyPathOf(earlierCard, age);
    const std::optional<Copy> copy = readCopy(from);
    if (!copy || copy->fileName.find(number) == std::string::npos) {
      continue;
    }
    if (!std::filesystem::copy_file(from, copyPathOf(card, kept), kReplace, error)) {
      lucent::error("autosave", "{} not copied: {}", from.string(), error.message());
      return;
    }
    ++kept;
  }
  std::filesystem::rename(unfinished, card, error);
  if (error) {
    lucent::error("card", "{} not named {}: {}", unfinished.string(), card.string(), error.message());
    return;
  }
  lucent::info("card",
               "{} starts from the earlier card {} with {} autosave copies of {}",
               card.string(),
               earlierCard.string(),
               kept,
               serial);
}

std::optional<std::string> CardAutosave::fileName() const {
  const std::optional<Copy> newest = read(0);
  return newest ? std::optional(newest->fileName) : std::nullopt;
}

std::optional<std::vector<std::uint8_t>> CardAutosave::newestBytes() const {
  std::optional<Copy> newest = read(0);
  return newest ? std::optional(std::move(newest->bytes)) : std::nullopt;
}

bool CardAutosave::owns(const char *fileName) const {
  const std::optional<Copy> newest = read(0);
  const int block = card_.dirFind(fileName);
  if (!newest || newest->fileName != fileName || block < 0) {
    return false;
  }
  std::vector<std::uint8_t> onCard(newest->bytes.size());
  return card_.readFile(block, 0, onCard) && onCard == newest->bytes;
}

std::optional<int> CardAutosave::slot(int files, const std::function<std::string(int)> &fileName) const {
  if (const std::optional<std::string> last = this->fileName()) {
    for (int number = 0; number < files; ++number) {
      const std::string name = fileName(number);
      if (*last == name && (card_.dirFind(name.c_str()) < 0 || owns(name.c_str()))) {
        return number;
      }
    }
  }
  for (int number = files; number-- > 0;) {
    if (card_.dirFind(fileName(number).c_str()) < 0) {
      return number;
    }
  }
  return std::nullopt;
}

std::optional<int> CardAutosave::newest(int files,
                                        const std::function<std::string(int)> &fileName,
                                        const std::function<std::uint64_t(int block)> &progress) const {
  card_.init();
  std::optional<int> best;
  std::pair<std::uint64_t, std::uint64_t> bestKey{};
  for (int number = 0; number < files; ++number) {
    const int block = card_.dirFind(fileName(number).c_str());
    if (block < 0) {
      continue;
    }
    const std::pair<std::uint64_t, std::uint64_t> key{card_.writtenAt(block).value_or(0u), progress(block)};
    if (!best || key > bestKey) {
      best = number;
      bestKey = key;
    }
  }
  return best;
}

bool CardAutosave::holds(int age) const {
  return age >= 1 && age <= kBackups && read(age).has_value();
}

bool CardAutosave::keep(const Copy &copy) {
  std::error_code error;
  for (int age = kBackups; age > 0; --age) {
    if (std::filesystem::exists(copyPath(age - 1), error)) {
      std::filesystem::rename(copyPath(age - 1), copyPath(age), error);
      if (error) {
        lucent::error(
            "autosave", "{} not moved to {}: {}", copyPath(age - 1).string(), copyPath(age).string(), error.message());
        return false;
      }
    }
  }
  const std::filesystem::path path = copyPath(0);
  std::filesystem::path partial = path;
  partial += ".part";
  {
    std::ofstream out(partial, std::ios::binary | std::ios::trunc);
    out.write(kMagic.data(), kMagic.size());
    putU32(out, static_cast<std::uint32_t>(copy.fileName.size()));
    out.write(copy.fileName.data(), static_cast<std::streamsize>(copy.fileName.size()));
    putU32(out, static_cast<std::uint32_t>(copy.bytes.size()));
    out.write(reinterpret_cast<const char *>(copy.bytes.data()), static_cast<std::streamsize>(copy.bytes.size()));
    putU32(out, static_cast<std::uint32_t>(copy.writtenAt));
    putU32(out, static_cast<std::uint32_t>(copy.writtenAt >> 32u));
    putU32(out, copy.automatic ? 1u : 0u);
    if (!out) {
      lucent::error("autosave", "the newest copy was not written to {}", partial.string());
      return false;
    }
  }
  std::filesystem::rename(partial, path, error);
  if (error) {
    lucent::error("autosave", "{} not moved to {}: {}", partial.string(), path.string(), error.message());
    return false;
  }
  return true;
}

bool CardAutosave::kept(const char *fileName, std::uint32_t bytes, bool showIcon) {
  const int block = card_.dirFind(fileName);
  if (block < 0 || bytes > kMaxBytes) {
    lucent::error("autosave", "the card holds no {} of {} bytes to keep", fileName, bytes);
    return false;
  }
  Copy copy{fileName, std::vector<std::uint8_t>(bytes), unixSeconds(std::chrono::system_clock::now()), showIcon};
  if (!card_.readFile(block, 0, copy.bytes) || !keep(copy)) {
    return false;
  }
  if (showIcon) {
    overlay_.showAutosaveIcon();
  }
  lucent::info("autosave", "{} kept as {}", fileName, copyPath(0).string());
  return true;
}

bool CardAutosave::transferCard(std::vector<std::uint8_t> &image, bool write) {
  for (std::uint32_t frame = 0; frame < Memcard::kFrames; ++frame) {
    std::uint8_t *data = image.data() + frame * Memcard::kFrameSize;
    if (write ? !card_.writeFrame(frame, data) : !card_.readFrame(frame, data)) {
      lucent::error("autosave", "card frame {} not {}", frame, write ? "put back" : "read");
      return false;
    }
  }
  return true;
}

bool CardAutosave::keptWrite(const char *fileName,
                             std::uint32_t bytes,
                             const std::function<bool()> &save,
                             bool showIcon) {
  card_.init();
  std::vector<std::uint8_t> before(Memcard::kSize);
  if (bytes > kMaxBytes || !transferCard(before, false)) {
    return false;
  }
  const bool saved = save();
  const int block = card_.dirFind(fileName);
  std::vector<std::uint8_t> written(bytes);
  const bool read = saved && block >= 0 && card_.readFile(block, 0, written);
  const bool putBack = transferCard(before, true);
  if (!read || !putBack) {
    lucent::warn("autosave",
                 "the title's save routine {}",
                 !saved ? "failed" : (!read ? "left no file to read" : "left the card unrestored"));
    return false;
  }
  return keptBytes(fileName, written, showIcon);
}

bool CardAutosave::keptThrough(const std::function<bool()> &save, bool showIcon) {
  card_.init();
  // The card as it was; a file the save creates takes a free directory entry and its block.
  std::vector<std::uint8_t> before(Memcard::kSize);
  std::vector<std::uint8_t> after(Memcard::kSize);
  if (!transferCard(before, false)) {
    return false;
  }
  const bool saved = save();
  const bool imaged = transferCard(after, false);
  const bool putBack = transferCard(before, true);
  if (!saved || !imaged || !putBack) {
    lucent::warn("autosave", "the title's save routine {}", saved ? "left the card unread or unrestored" : "failed");
    return false;
  }
  for (std::uint32_t block = 1; block < Memcard::kBlocks; ++block) {
    const std::uint8_t *was = before.data() + block * Memcard::kFrameSize;
    const std::uint8_t *now = after.data() + block * Memcard::kFrameSize;
    if (was[0] == Memcard::kDirUsedFirst || now[0] != Memcard::kDirUsedFirst) {
      continue;
    }
    // Directory frame: state, size, next block, then the file name.
    const char *name = reinterpret_cast<const char *>(now + 10);
    std::string fileName(name, strnlen(name, Memcard::kDirEntNameLen));
    std::vector<std::uint8_t> bytes(kMaxBytes);
    std::copy_n(after.begin() +
                    static_cast<std::ptrdiff_t>(Memcard::dataFrame(static_cast<int>(block), 0) * Memcard::kFrameSize),
                kMaxBytes,
                bytes.begin());
    return keptBytes(fileName.c_str(), bytes, showIcon);
  }
  lucent::warn("autosave", "the title's save routine took no directory entry");
  return false;
}

bool CardAutosave::keptBytes(const char *fileName, std::span<const std::uint8_t> bytes, bool showIcon) {
  if (bytes.size() > kMaxBytes) {
    lucent::error("autosave", "{} of {} bytes is larger than a card file", fileName, bytes.size());
    return false;
  }
  if (!keep(Copy{fileName,
                 std::vector<std::uint8_t>(bytes.begin(), bytes.end()),
                 unixSeconds(std::chrono::system_clock::now()),
                 showIcon})) {
    return false;
  }
  if (showIcon) {
    overlay_.showAutosaveIcon();
  }
  lucent::info("autosave", "{} kept as {}", fileName, copyPath(0).string());
  return true;
}

bool CardAutosave::restore(int age) {
  const std::optional<Copy> backup = holds(age) ? read(age) : std::nullopt;
  if (!backup) {
    lucent::warn("autosave", "no backup {} to restore", age);
    return false;
  }
  if (hostOnly_) {
    if (!keep(*backup)) {
      return false;
    }
    lucent::info("autosave", "backup {} is the newest copy of {}", age, backup->fileName);
    return true;
  }
  int block = card_.dirFind(backup->fileName.c_str());
  if (block >= 0 && !owns(backup->fileName.c_str())) {
    lucent::warn("autosave", "{} holds a save made over the autosave; backup {} not restored", backup->fileName, age);
    return false;
  }
  if (block < 0) {
    block = card_.dirCreate(backup->fileName.c_str(), kMaxBytes);
  }
  if (block < 0 || !card_.writeFile(block, 0, backup->bytes)) {
    lucent::error("autosave", "backup {} was not written to the card as {}", age, backup->fileName);
    return false;
  }
  card_.stampWritten(block);
  if (!keep(*backup)) {
    return false;
  }
  lucent::info("autosave", "backup {} restored to the card as {}", age, backup->fileName);
  return true;
}

} // namespace psx::platform
