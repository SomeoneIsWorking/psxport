// cue_image.h — psx::cd::CueImage: a disc held as raw 2352-byte sectors, laid out by a cue sheet over one or more
// .bin files, or a single .bin with no sheet read as one data track.
#pragma once

#include "disc_image.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string_view>

namespace psx::cd {

class CueImage final : public DiscImage {
public:
  // Null, with `error` saying why, when the sheet is malformed, names a file that is not there or holds a track that
  // is not raw 2352-byte sectors.
  static std::unique_ptr<CueImage> openSheet(const std::filesystem::path &sheet, std::string &error);
  // A raw .bin on its own: every sector in the file is track 1.
  static std::unique_ptr<CueImage> openBin(const std::filesystem::path &bin, std::string &error);

  const std::uint8_t *sector(std::uint32_t lba, const char *reader) override;
  std::uint32_t sectorCount() const override;
  void readReport(const char *when) const override;
  std::string summary() const override;

private:
  struct BinFile {
    std::ifstream stream;
    std::uint32_t sectors = 0;
  };
  // One track as the sheet states it, in sectors of its file; an absent INDEX 00 is INDEX 01.
  struct SheetTrack {
    int number = 0;
    std::size_t file = 0;
    std::int64_t index0 = -1;
    std::int64_t index1 = -1;
    std::int32_t pregap = 0;
    std::int32_t postgap = 0;
    std::int64_t first() const {
      return index0 >= 0 ? index0 : index1;
    }
  };
  // A run of disc sectors held by one file.
  struct Extent {
    std::int64_t lba = 0;
    std::uint32_t sectors = 0;
    std::size_t file = 0;
    std::uint32_t fileSector = 0;
  };
  // Consecutive sectors of one file, read together: a guest reads runs, and a seek per sector is slow on a hard disk.
  struct Block {
    std::size_t file = 0;
    std::uint32_t first = 0;
    std::uint32_t sectors = 0; // 0 while empty
    std::uint64_t used = 0;
    std::vector<std::uint8_t> bytes;
  };
  static constexpr std::uint32_t kBlockSectors = 32;
  static constexpr std::size_t kBlocks = 4; // a data read, an XA stream and a movie each keep their own

  CueImage() = default;
  bool addFile(const std::filesystem::path &path, std::string &error);
  bool parse(std::string_view text, const std::filesystem::path &sheet, std::string &error);
  bool layOut(const std::vector<SheetTrack> &sheet, std::string &error);
  const Block *block(std::size_t file, std::uint32_t fileSector);

  std::vector<BinFile> files_;
  std::vector<Extent> extents_; // in LBA order
  std::array<Block, kBlocks> blocks_;
  std::vector<std::uint8_t> silence_; // a gap the files do not hold
  std::uint32_t sectorCount_ = 0;
  std::uint64_t request_ = 0;
  std::uint64_t reads_ = 0;
};

} // namespace psx::cd
