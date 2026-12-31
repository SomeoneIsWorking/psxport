// disc_edits.h — DiscEdits: the files mods change on the player's disc, laid over it as it is read (plan 0329).
//
// The disc image is never written. A file that keeps its sectors is changed where it lies; one that grew lies past the
// end of the disc, and the directory's record of it says so, to the guest's own file search as well as the port's.
#pragma once

#include "disc.h"
#include "file_edits.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace psx::mods {

class DiscEdits {
public:
  struct Change {
    std::string path; // on the disc, "/"-separated and in capitals (key())
    std::shared_ptr<const FileEdits> edits;
  };
  // A disc path as Change names it: capitals, "/" between the parts, no leading one and no ";1".
  static std::string key(std::string_view path);

  // Takes one mod's changes, all of them or, with `problem` for the player, none: when a file is not on `disc`, is not
  // the one they were made from, or a mod taken before changes the same bytes. `disc` reads as the player's own.
  bool add(psx::cd::Disc &disc, const std::vector<Change> &changes, std::string &problem);
  [[nodiscard]] bool empty() const {
    return files_.empty();
  }
  [[nodiscard]] bool holds(std::string_view path) const {
    return files_.contains(key(path));
  }
  // Whether any byte of the file's data in [begin, end) is changed.
  [[nodiscard]] bool changes(std::string_view path, std::uint32_t begin, std::uint32_t end) const;
  // The disc as the mods have it; the image keeps `edits`.
  static std::unique_ptr<psx::cd::DiscImage> over(std::shared_ptr<const DiscEdits> edits,
                                                  std::unique_ptr<psx::cd::DiscImage> image);

private:
  class Image;
  struct Piece {
    std::shared_ptr<const FileEdits> edits;
    std::size_t at = 0; // in FileEdits::sectors
  };
  struct File {
    std::uint32_t lba = 0;
    std::uint32_t originalSize = 0;
    std::uint32_t size = 0;
    std::uint32_t recordLba = 0; // the directory record's place
    std::uint32_t recordAt = 0;
    std::map<std::uint32_t, std::vector<Piece>> sectors;

    [[nodiscard]] bool moves() const {
      return FileEdits::sectorsOf(size) > FileEdits::sectorsOf(originalSize);
    }
  };
  static bool overlap(const std::vector<Piece> &pieces, const SectorEdit &edit);

  std::map<std::string, File, std::less<>> files_;
};

} // namespace psx::mods
