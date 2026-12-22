// card_autosave.h — CardAutosave: a title's autosave file on the memory card, kept as the newest copy plus three
// backups in host files beside the card image.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class Memcard;
class RmlOverlay;

namespace psx::platform {

class CardAutosave {
public:
  static constexpr int kBackups = 3;

  CardAutosave(Memcard &card, RmlOverlay &overlay) : card_(card), overlay_(overlay) {}

  // The card file the newest copy came from; empty before the first autosave.
  [[nodiscard]] std::optional<std::string> fileName() const;
  // The newest copy's save bytes; empty before the first autosave.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> newestBytes() const;
  // Whether the card's `fileName` still holds the newest copy's bytes: a save the player made over it does not.
  [[nodiscard]] bool owns(const char *fileName) const;
  // The number of the card file an autosave writes, among a title's `files` save files named by `fileName`: the newest
  // copy's file while the card still holds that save (or no file there), else the highest number with no file; none
  // when the card holds all of them. A manual save is never chosen.
  [[nodiscard]] std::optional<int> slot(int files, const std::function<std::string(int)> &fileName) const;
  // The title save a Continue loads, among `files` save files named by `fileName`: the one the card stamped last
  // (Memcard::writtenAt); a file written before stamping counts as older, and ties go to the larger `progress(block)`
  // (play time, say). None when the card holds none of them.
  [[nodiscard]] std::optional<int> newest(int files,
                                          const std::function<std::string(int)> &fileName,
                                          const std::function<std::uint64_t(int block)> &progress) const;
  // After the title's own save routine wrote `bytes` bytes of `fileName` on the card: they become the newest copy, the
  // copies before it move back one (the oldest goes) and the autosave icon shows. False when the card has no such file.
  bool kept(const char *fileName, std::uint32_t bytes, bool showIcon = true);
  // The title's own save routine `save` runs and creates a card file; that file, the directory entry `save` took,
  // becomes the newest copy and the card is put back as it was, so a title that autosaves into host copies only never
  // touches a card file of the player's. The icon shows unless `showIcon` is false.
  bool keptThrough(const std::function<bool()> &save, bool showIcon = true);
  // The title's own save routine `save` runs and writes `fileName`, new or over a save of the player's; its first
  // `bytes` bytes become the newest copy and the card is put back as it was. The icon shows unless `showIcon` is false.
  bool keptWrite(const char *fileName, std::uint32_t bytes, const std::function<bool()> &save, bool showIcon = true);
  // A title that keeps its saves only as these host files, never as a card file of its own: `restore` then only makes
  // the backup the newest copy, and the title writes copies with `keptBytes`.
  void setHostOnly(bool hostOnly) {
    hostOnly_ = hostOnly;
  }
  // `bytes` of the save `fileName` become the newest copy without touching the card; the icon shows unless `showIcon`
  // is false.
  bool keptBytes(const char *fileName, std::span<const std::uint8_t> bytes, bool showIcon = true);
  // A title's first card, when it has none at `card`, starts as a copy of `earlierCard`: the card titles shared before
  // 2026-12-18, or the title's own in the usual data folder when a launcher names another. The autosave copies beside
  // it whose save file names carry `serial` come along, newest first.
  static void
  adoptEarlier(const std::filesystem::path &earlierCard, const std::filesystem::path &card, std::string_view serial);
  // Whether backup `age` (1 to kBackups) is held.
  [[nodiscard]] bool holds(int age) const;
  // Backup `age` written to the card under its file name, stamped as the card's newest write, and kept as the newest
  // copy, so the title's Continue loads it. Refused while that file holds a save the player made over the autosave.
  bool restore(int age);

  // A held copy, for a title's own list of saves.
  struct KeptSave {
    int age = 0; // 0 is the newest copy; a backup's age is what `restore` takes
    std::string fileName;
    std::vector<std::uint8_t> bytes;
    std::uint64_t writtenAt = 0; // Unix seconds, as Memcard::writtenAt; a restored backup keeps its own
    bool automatic = true;       // false for a save the player asked for (kept without the icon)
  };
  // The held copies, latest written first; a restored backup, held twice, is listed once under its lower age.
  [[nodiscard]] std::vector<KeptSave> keptSaves() const;

private:
  struct Copy {
    std::string fileName;
    std::vector<std::uint8_t> bytes;
    std::uint64_t writtenAt = 0;
    bool automatic = true;
  };
  // Age 0 is the newest copy.
  [[nodiscard]] static std::filesystem::path copyPathOf(const std::filesystem::path &card, int age);
  [[nodiscard]] static std::optional<Copy> readCopy(const std::filesystem::path &path);
  [[nodiscard]] std::filesystem::path copyPath(int age) const;
  [[nodiscard]] std::optional<Copy> read(int age) const;
  bool keep(const Copy &copy);
  // The whole card into `image`, or `image` onto the card.
  bool transferCard(std::vector<std::uint8_t> &image, bool write);

  Memcard &card_;
  RmlOverlay &overlay_;
  bool hostOnly_ = false;
};

} // namespace psx::platform
