// disc.h — psx::cd::Disc: the title's disc image (CHD, cue sheet or raw .bin) read by LBA, and its TOC. One per Game.
#pragma once
#include "disc_image.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <stdint.h>
#include <string>

namespace psx::cd {

// An ISO9660 file's first sector and byte size.
struct DiscFile {
  uint32_t lba = 0;
  uint32_t size = 0;
};

// The working directory's first *.chd, else *.cue, else *.bin, NUL-terminated into out (disc_provision.cpp).
bool findDropinImage(char *out, unsigned out_cap);

// Opens `path` as what its first bytes say it is, whatever its extension: a CHD, a raw .bin (through the cue sheet of
// the same name when one is beside it) or a cue sheet. Null, with `error` for the player, when it is none of them.
std::unique_ptr<DiscImage> openDiscImage(const std::filesystem::path &path, std::string &error);

class Disc {
public:
  Disc() = default;
  Disc(const Disc &) = delete;
  Disc &operator=(const Disc &) = delete;

  // Resolve the configured image (title key, PSXPORT_DISC, first-run choice, drop-in) and open it.
  bool open();
  // Opens exactly `path`, consulting no key; the first-run screen judges a chosen image with it.
  bool openImage(const std::filesystem::path &image);
  // Closes the image and drops the TOC; the next read opens it again.
  void close();
  bool isOpen() const {
    return image_ != nullptr;
  }
  // Why the last openImage() refused its image, for the player.
  const std::string &refusal() const {
    return refusal_;
  }
  uint32_t sectorCount() const;
  bool readSector(uint32_t lba, uint8_t *out);          // 2048-byte data sector
  bool readRaw(uint32_t lba, uint8_t *out, uint32_t n); // raw 2352-byte sector, n clamped to 2352
  // The eight GetlocP result bytes from the image's track layout: track, index, track-relative MM:SS:FF and
  // absolute MM:SS:FF, all BCD, as the vendored Beetle CHD backend synthesises them.
  bool subqPosition(uint32_t lba, uint8_t out[8]);
  // Print the image's read counters, whatever they are. `when` labels the moment.
  void readReport(const char *when) const;
  // Resolve an absolute ISO9660 path ("\BIN\START.BIN;1"; '/' accepted, case and ";version" ignored).
  std::optional<DiscFile> findFile(const char *path);

  const char *env_key = nullptr; // TitleIdentity::discEnvVar, set by psx::host::SavedDisc::bind
  char saved_path[1024] = {};    // the player's first-run choice (SavedDisc), read after the keys
  DiscTrackInfo tracks[kDiscMaxTracks] = {};
  uint8_t track_count = 0;

private:
  std::unique_ptr<DiscImage> image_;
  std::string refusal_;
};

} // namespace psx::cd
