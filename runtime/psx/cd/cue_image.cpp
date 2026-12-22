#include "cue_image.h"

#include "cd_position.h"
#include "number_text.h"

#include <lucent/log.h>
#include <lucent/text.h>

#include <algorithm>
#include <iterator>
#include <optional>
#include <system_error>

namespace psx::cd {
namespace {

std::string lower(std::string_view text) {
  std::string out(text);
  for (char &c : out) {
    c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
  }
  return out;
}

// The next word of a cue line; a quoted one keeps its spaces.
std::string_view takeWord(std::string_view &line) {
  line = lucent::text::trim(line);
  std::string_view word;
  if (line.starts_with('"')) {
    const std::size_t close = line.find('"', 1);
    word = line.substr(1, close == std::string_view::npos ? close : close - 1);
    line.remove_prefix(close == std::string_view::npos ? line.size() : close + 1);
    return word;
  }
  const std::size_t end = std::min(line.find_first_of(" \t"), line.size());
  word = line.substr(0, end);
  line.remove_prefix(end);
  return word;
}

// "MM:SS:FF" as a sector count.
std::optional<std::int32_t> sectorsOf(std::string_view msf) {
  std::array<int, 3> parts{};
  for (std::size_t i = 0; i < parts.size(); ++i) {
    const std::size_t colon = i + 1 < parts.size() ? msf.find(':') : msf.size();
    if (colon == std::string_view::npos) {
      return std::nullopt;
    }
    const std::optional<int> value = psx::config::parseInt(msf.substr(0, colon));
    if (!value || *value < 0) {
      return std::nullopt;
    }
    parts[i] = *value;
    msf.remove_prefix(std::min(colon + 1, msf.size()));
  }
  if (parts[0] > 99 || parts[1] >= kSecondsPerMinute || parts[2] >= kSectorsPerSecond) {
    return std::nullopt;
  }
  return (parts[0] * kSecondsPerMinute + parts[1]) * kSectorsPerSecond + parts[2];
}

// The .bin a sheet names: beside the sheet, whatever folder or letter case the sheet was written with; and for a
// renamed pair, the .bin carrying the sheet's own name.
std::optional<std::filesystem::path> besideSheet(const std::filesystem::path &sheet, std::string_view named) {
  const std::size_t slash = named.find_last_of("/\\");
  const std::string_view name = slash == std::string_view::npos ? named : named.substr(slash + 1);
  const std::filesystem::path folder = sheet.has_parent_path() ? sheet.parent_path() : std::filesystem::path(".");
  std::error_code ec;
  // A sheet's text is UTF-8 or plain ASCII.
  const std::filesystem::path exact = folder / std::filesystem::path(std::u8string(name.begin(), name.end()));
  if (std::filesystem::is_regular_file(exact, ec)) {
    return exact;
  }
  const std::string wanted = lower(name);
  std::optional<std::filesystem::path> renamed;
  for (std::filesystem::directory_iterator at(folder, ec), end; !ec && at != end; at.increment(ec)) {
    const std::u8string found = at->path().filename().u8string();
    if (lower(std::string(found.begin(), found.end())) == wanted) {
      return at->path();
    }
    if (at->path().stem() == sheet.stem() && lower(at->path().extension().string()) == ".bin") {
      renamed = at->path();
    }
  }
  return renamed;
}

} // namespace

bool CueImage::addFile(const std::filesystem::path &path, std::string &error) {
  std::error_code ec;
  const std::uintmax_t bytes = std::filesystem::file_size(path, ec);
  BinFile file;
  file.stream.open(path, std::ios::binary);
  if (ec || !file.stream) {
    error = path.filename().string() + " cannot be read";
    return false;
  }
  if (bytes == 0 || bytes % kRawSectorBytes != 0 || bytes / kRawSectorBytes > INT32_MAX) {
    error = path.filename().string() + " is not made of whole 2352-byte sectors; it may be cut short";
    return false;
  }
  file.sectors = static_cast<std::uint32_t>(bytes / kRawSectorBytes);
  files_.push_back(std::move(file));
  return true;
}

std::unique_ptr<CueImage> CueImage::openBin(const std::filesystem::path &bin, std::string &error) {
  std::unique_ptr<CueImage> image(new CueImage);
  if (!image->addFile(bin, error) || !image->layOut({SheetTrack{.number = 1, .index1 = 0}}, error)) {
    return nullptr;
  }
  return image;
}

std::unique_ptr<CueImage> CueImage::openSheet(const std::filesystem::path &sheet, std::string &error) {
  std::ifstream in(sheet, std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  std::unique_ptr<CueImage> image(new CueImage);
  if (!image->parse(text, sheet, error)) {
    return nullptr;
  }
  return image;
}

bool CueImage::parse(std::string_view text, const std::filesystem::path &sheet, std::string &error) {
  constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";
  if (text.starts_with(kByteOrderMark)) {
    text.remove_prefix(kByteOrderMark.size());
  }
  std::vector<SheetTrack> tracks;
  int lineNumber = 0;
  while (!text.empty()) {
    const std::size_t end = std::min(text.find_first_of("\r\n"), text.size());
    std::string_view line = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    ++lineNumber;
    const std::string authored(line);
    const auto refuse = [&](std::string_view why) {
      error = sheet.filename().string() + ": " + std::string(why) + ": " + std::string(lucent::text::trim(authored));
      return false;
    };
    const std::string command = lower(takeWord(line));
    if (command == "file") {
      const std::string named(takeWord(line));
      if (lower(takeWord(line)) != "binary") {
        return refuse("only BINARY files are read");
      }
      const std::optional<std::filesystem::path> bin = besideSheet(sheet, named);
      if (!bin) {
        error = sheet.filename().string() + " names " + named +
                ", which is not beside it; keep the .bin files in the same folder, or choose the .bin itself";
        return false;
      }
      if (!addFile(*bin, error)) {
        return false;
      }
    } else if (command == "track") {
      const std::optional<int> number = psx::config::parseInt(takeWord(line));
      const std::string type = lower(takeWord(line));
      if (files_.empty() || !number || *number != static_cast<int>(tracks.size()) + 1 || *number > kDiscMaxTracks) {
        return refuse("a track out of order");
      }
      if (type != "mode2/2352" && type != "mode1/2352" && type != "audio") {
        return refuse("only raw 2352-byte tracks are read");
      }
      tracks.push_back({.number = *number, .file = files_.size() - 1});
    } else if (command == "index" || command == "pregap" || command == "postgap") {
      const std::optional<int> index =
          command == "index" ? psx::config::parseInt(takeWord(line)) : std::optional<int>(-1);
      const std::optional<std::int32_t> at = sectorsOf(takeWord(line));
      if (tracks.empty() || !index || !at) {
        return refuse("a position that cannot be read");
      }
      SheetTrack &track = tracks.back();
      if (command == "pregap") {
        track.pregap = *at;
      } else if (command == "postgap") {
        track.postgap = *at;
      } else if (*index == 0) {
        track.index0 = *at;
      } else if (*index == 1) {
        track.index1 = *at;
      }
    }
    // REM, CATALOG, FLAGS, ISRC and the titles say nothing about where a sector is.
  }
  if (tracks.empty()) {
    error = sheet.filename().string() + " names no track";
    return false;
  }
  return layOut(tracks, error);
}

bool CueImage::layOut(const std::vector<SheetTrack> &sheet, std::string &error) {
  std::int64_t cursor = 0;
  for (std::size_t i = 0; i < sheet.size(); ++i) {
    const SheetTrack &track = sheet[i];
    const bool last = i + 1 == sheet.size() || sheet[i + 1].file != track.file;
    const std::int64_t end = last ? files_[track.file].sectors : sheet[i + 1].first();
    if (track.index1 < track.first() || track.index1 >= end) {
      error = "track " + std::to_string(track.number) + " starts outside its .bin file";
      return false;
    }
    const auto held = static_cast<std::int32_t>(track.index1 - track.first());
    // Track 1's INDEX 01 is LBA 0, whatever part of the lead-in its file holds.
    cursor = i == 0 ? -held : cursor + track.pregap;
    extents_.push_back({.lba = cursor,
                        .sectors = static_cast<std::uint32_t>(end - track.first()),
                        .file = track.file,
                        .fileSector = static_cast<std::uint32_t>(track.first())});
    const DiscTrackInfo info{.number = static_cast<std::uint8_t>(track.number),
                             .lba = static_cast<std::int32_t>(cursor + held),
                             .sectors = static_cast<std::uint32_t>(end - track.index1),
                             .pregap = i == 0 ? kLeadInSectors - held : track.pregap,
                             .pregap_dv = held,
                             .postgap = track.postgap};
    tracks_.push_back(info);
    cursor = static_cast<std::int64_t>(info.lba) + info.sectors + info.postgap;
    if (cursor > INT32_MAX) {
      error = "the tracks are longer than a disc";
      return false;
    }
  }
  sectorCount_ = static_cast<std::uint32_t>(cursor);
  silence_.assign(kRawSectorBytes, 0);
  return true;
}

const CueImage::Block *CueImage::block(std::size_t file, std::uint32_t fileSector) {
  ++request_;
  Block *oldest = &blocks_.front();
  for (Block &held : blocks_) {
    if (held.sectors != 0 && held.file == file && fileSector >= held.first && fileSector - held.first < held.sectors) {
      held.used = request_;
      return &held;
    }
    if (held.used < oldest->used) {
      oldest = &held;
    }
  }
  BinFile &bin = files_[file];
  const std::uint32_t sectors = std::min(kBlockSectors, bin.sectors - fileSector);
  oldest->bytes.resize(static_cast<std::size_t>(sectors) * kRawSectorBytes);
  oldest->sectors = 0;
  bin.stream.clear();
  bin.stream.seekg(static_cast<std::streamoff>(fileSector) * kRawSectorBytes);
  bin.stream.read(reinterpret_cast<char *>(oldest->bytes.data()), static_cast<std::streamsize>(oldest->bytes.size()));
  ++reads_;
  if (!bin.stream) {
    lucent::error("disc", "reading {} sector(s) at file sector {} failed", sectors, fileSector);
    return nullptr;
  }
  *oldest = {
      .file = file, .first = fileSector, .sectors = sectors, .used = request_, .bytes = std::move(oldest->bytes)};
  return oldest;
}

const std::uint8_t *CueImage::sector(std::uint32_t lba, const char * /*reader*/) {
  if (lba >= sectorCount_) {
    return nullptr;
  }
  for (const Extent &extent : extents_) {
    const std::int64_t within = static_cast<std::int64_t>(lba) - extent.lba;
    if (within < 0 || within >= extent.sectors) {
      continue;
    }
    const std::uint32_t fileSector = extent.fileSector + static_cast<std::uint32_t>(within);
    const Block *held = block(extent.file, fileSector);
    return held == nullptr ? nullptr
                           : held->bytes.data() + static_cast<std::size_t>(fileSector - held->first) * kRawSectorBytes;
  }
  return silence_.data();
}

std::uint32_t CueImage::sectorCount() const {
  return sectorCount_;
}

void CueImage::readReport(const char *when) const {
  lucent::info("disc", "{}: {} sector lookup(s), {} file read(s)", when, request_, reads_);
}

std::string CueImage::summary() const {
  return std::to_string(files_.size()) + " raw file(s), " + std::to_string(tracks_.size()) + " track(s), " +
         std::to_string(sectorCount_) + " sectors";
}

} // namespace psx::cd
