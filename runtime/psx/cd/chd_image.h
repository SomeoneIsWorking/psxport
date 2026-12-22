// chd_image.h — psx::cd::ChdImage: a CHD read by LBA through a HunkReader, with the tracks its metadata names.
#pragma once

#include "disc_image.h"
#include "hunk_reader.h"

#include <filesystem>
#include <libchdr/chd.h>
#include <memory>

namespace psx::cd {

class ChdImage final : public DiscImage {
public:
  // Null, with `error` saying why, when the file is not a readable CD CHD.
  static std::unique_ptr<ChdImage> open(const std::filesystem::path &image, std::string &error);

  const std::uint8_t *sector(std::uint32_t lba, const char *reader) override;
  std::uint32_t sectorCount() const override;
  void readReport(const char *when) const override;
  std::string summary() const override;

private:
  struct CloseChd {
    void operator()(chd_file *chd) const {
      chd_close(chd);
    }
  };

  ChdImage() = default;
  bool readTracks(std::string &error);
  const std::uint8_t *residentHunk(std::uint32_t hunk, std::uint32_t lba, const char *reader);

  std::unique_ptr<chd_file, CloseChd> chd_;
  std::uint32_t framesPerHunk_ = 0;
  std::uint32_t hunkCount_ = 0;
  std::unique_ptr<HunkReader> hunks_; // reads chd_, so it goes first
  // Cache denominators: hits alone cannot tell a working cache from one nothing asks.
  std::uint64_t lookups_ = 0;
  std::uint64_t hits_ = 0;
  std::uint64_t fills_ = 0;
  std::uint64_t fillNs_ = 0; // the caller's time on hunks not yet decoded
  std::uint64_t worstFillNs_ = 0;
};

} // namespace psx::cd
