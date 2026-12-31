#include "disc_edits.h"

#include "cd_position.h"
#include "path_text.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <unordered_map>
#include <utility>

namespace psx::mods {
namespace {

constexpr std::size_t kRawSector = psx::cd::kRawSectorBytes;
// Every changed sector of a file of up to this many is compared with the original when the game starts; of a longer
// one (voices, movies) this many, spread over it.
constexpr std::size_t kLooked = 512;

void putBoth(std::uint8_t *at, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) {
    at[i] = static_cast<std::uint8_t>(value >> (8 * i));
    at[7 - i] = at[i];
  }
}

// `edit` into `payload`, which holds the original's bytes; `original` answers another payload of the file.
template <class Original>
void apply(const FileEdits &edits, const SectorEdit &edit, std::uint8_t *payload, Original original) {
  for (const EditRun &run : edit.runs) {
    if (!run.copied) {
      std::memcpy(payload + run.at, &edits.bytes[run.bytes], run.length);
    } else if (const std::uint8_t *from = original(run.fromSector); from != nullptr) {
      std::memcpy(payload + run.at, from + run.fromAt, run.length);
    }
  }
}

} // namespace

std::string DiscEdits::key(std::string_view path) {
  std::string out;
  for (const char letter : path.substr(0, path.find(';'))) {
    const char one = letter == '\\' ? '/' : static_cast<char>(std::toupper(static_cast<unsigned char>(letter)));
    if (one != '/' || !out.empty()) {
      out += one;
    }
  }
  return out;
}

bool DiscEdits::overlap(const std::vector<Piece> &pieces, const SectorEdit &edit) {
  return std::ranges::any_of(pieces, [&edit](const Piece &piece) {
    return std::ranges::any_of(piece.edits->sectors[piece.at].runs, [&edit](const EditRun &theirs) {
      return std::ranges::any_of(edit.runs, [&theirs](const EditRun &ours) {
        return ours.at < theirs.at + theirs.length && theirs.at < ours.at + ours.length;
      });
    });
  });
}

bool DiscEdits::add(psx::cd::Disc &disc, const std::vector<Change> &changes, std::string &problem) {
  const psx::cd::Disc::Original plain(disc);
  std::map<std::string, File, std::less<>> next = files_;
  for (const Change &change : changes) {
    const std::string name = key(change.path);
    psx::cd::DiscRecord record;
    const std::optional<psx::cd::DiscFile> found = disc.findFile(name.c_str(), &record);
    if (!found || found->size == 0 || found->size != change.edits->originalSize) {
      problem = "It is made for another version of the game: " + name +
                (found ? " is not the same file on this disc." : " is not on this disc.");
      return false;
    }
    const std::uint32_t originals = FileEdits::sectorsOf(found->size);
    const std::size_t count = change.edits->sectors.size();
    const std::size_t step = std::max<std::size_t>(1, count / kLooked);
    for (std::size_t i = 0; i < count; i += step) {
      const SectorEdit &edit = change.edits->sectors[i];
      std::array<std::uint8_t, kRawSector> raw{};
      if (edit.sector < originals && (!disc.readRaw(found->lba + edit.sector, raw.data(), kRawSector) ||
                                      payloadCheck(std::span(raw).subspan(kPayloadAt)) != edit.check)) {
        problem = "It is made for another version of the game: " + name + " is not the same file on this disc.";
        return false;
      }
    }
    const auto [at, fresh] = next.try_emplace(name);
    File &file = at->second;
    if (fresh) {
      file = {.lba = found->lba,
              .originalSize = found->size,
              .size = found->size,
              .recordLba = record.lba,
              .recordAt = record.at,
              .sectors = {}};
    }
    if (change.edits->size != found->size) {
      if (file.size != found->size) {
        problem = "Another mod changes " + name + " too. Only one of them can be on.";
        return false;
      }
      file.size = change.edits->size;
    }
    for (std::size_t i = 0; i < count; ++i) {
      std::vector<Piece> &pieces = file.sectors[change.edits->sectors[i].sector];
      if (overlap(pieces, change.edits->sectors[i])) {
        problem = "Another mod changes the same part of " + name + ". Only one of them can be on.";
        return false;
      }
      pieces.push_back({change.edits, i});
    }
  }
  files_ = std::move(next);
  return true;
}

bool DiscEdits::changes(std::string_view path, std::uint32_t begin, std::uint32_t end) const {
  const auto file = files_.find(key(path));
  if (file == files_.end() || begin >= end) {
    return false;
  }
  constexpr auto kData = static_cast<std::uint32_t>(kSectorData);
  const auto &sectors = file->second.sectors;
  for (auto at = sectors.lower_bound(begin / kData); at != sectors.end() && at->first * kData < end; ++at) {
    const std::int64_t from = static_cast<std::int64_t>(at->first) * kData - static_cast<std::int64_t>(kPayloadData);
    for (const Piece &piece : at->second) {
      for (const EditRun &run : piece.edits->sectors[piece.at].runs) {
        if (from + run.at < end && from + run.at + run.length > begin) {
          return true;
        }
      }
    }
  }
  return false;
}

class DiscEdits::Image final : public psx::cd::DiscImage {
public:
  Image(std::shared_ptr<const DiscEdits> edits, std::unique_ptr<psx::cd::DiscImage> under)
      : edits_(std::move(edits)), under_(std::move(under)), end_(under_->sectorCount()) {
    tracks_ = under_->tracks();
    for (const auto &[name, file] : edits_->files_) {
      std::uint32_t lba = file.lba;
      if (file.moves()) {
        lba = end_;
        end_ += FileEdits::sectorsOf(file.size);
      }
      for (std::uint32_t i = 0; file.moves() && i < FileEdits::sectorsOf(file.size); ++i) {
        places_[lba + i] = {.file = &file, .sector = i};
      }
      for (const auto &[sector, pieces] : file.sectors) {
        places_[lba + sector] = {.file = &file, .sector = sector, .pieces = &pieces};
      }
      if (file.size != file.originalSize) {
        records_[file.recordLba].push_back({.at = file.recordAt, .lba = lba, .size = file.size});
      }
    }
  }

  const std::uint8_t *sector(std::uint32_t lba, const char *reader) override {
    const auto place = places_.find(lba);
    const auto records = records_.find(lba);
    if (place == places_.end() && records == records_.end()) {
      return under_->sector(lba, reader);
    }
    if (place == places_.end()) {
      const std::uint8_t *raw = under_->sector(lba, reader);
      if (raw == nullptr) {
        return nullptr;
      }
      std::memcpy(built_.data(), raw, kRawSector);
      for (const Record &record : records->second) {
        std::uint8_t *entry = built_.data() + kPayloadAt + kPayloadData + record.at;
        putBoth(entry + 2, record.lba);
        putBoth(entry + 10, record.size);
      }
      return built_.data();
    }
    return build(lba, place->second, reader);
  }
  std::uint32_t sectorCount() const override {
    return end_;
  }
  void readReport(const char *when) const override {
    under_->readReport(when);
  }
  std::string summary() const override {
    return under_->summary() + ", changed by mods in " + std::to_string(edits_->files_.size()) + " file(s)";
  }
  DiscImage &original() override {
    return *under_;
  }

private:
  struct Place {
    const File *file = nullptr;
    std::uint32_t sector = 0;
    const std::vector<Piece> *pieces = nullptr;
  };
  struct Record {
    std::uint32_t at = 0;
    std::uint32_t lba = 0;
    std::uint32_t size = 0;
  };

  const std::uint8_t *build(std::uint32_t lba, const Place &place, const char *reader) {
    const File &file = *place.file;
    const std::uint32_t originals = FileEdits::sectorsOf(file.originalSize);
    // A sector past the original's end takes its sync and mode from the file's last one.
    const std::uint8_t *raw = under_->sector(file.lba + std::min(place.sector, originals - 1), reader);
    if (raw == nullptr) {
      return nullptr;
    }
    std::memcpy(built_.data(), raw, kRawSector);
    std::uint8_t *payload = built_.data() + kPayloadAt;
    if (place.sector >= originals) {
      std::memset(payload, 0, kPayloadBytes);
    }
    const std::array<std::uint8_t, 3> msf = psx::cd::lbaToMsf(static_cast<int>(lba));
    for (std::size_t i = 0; i < msf.size(); ++i) {
      built_[12 + i] = psx::cd::toBcd(msf.at(i));
    }
    if (place.pieces == nullptr) {
      return built_.data();
    }
    if (place.sector < originals) {
      const std::uint32_t check = payloadCheck(std::span(built_).subspan(kPayloadAt));
      for (const Piece &piece : *place.pieces) {
        if (piece.edits->sectors[piece.at].check != check) {
          if (!warned_) {
            lucent::error("mods", "sector {} of the disc is not the one a mod was made from; it stays as it is", lba);
          }
          warned_ = true;
          return built_.data();
        }
      }
    }
    for (const Piece &piece : *place.pieces) {
      apply(*piece.edits, piece.edits->sectors[piece.at], payload, [&](std::uint32_t from) -> const std::uint8_t * {
        const std::uint8_t *other = under_->sector(file.lba + from, reader);
        return other != nullptr ? other + kPayloadAt : nullptr;
      });
    }
    return built_.data();
  }

  std::shared_ptr<const DiscEdits> edits_;
  std::unique_ptr<psx::cd::DiscImage> under_;
  std::uint32_t end_;
  std::unordered_map<std::uint32_t, Place> places_;
  std::unordered_map<std::uint32_t, std::vector<Record>> records_;
  std::array<std::uint8_t, kRawSector> built_{};
  bool warned_ = false;
};

std::unique_ptr<psx::cd::DiscImage> DiscEdits::over(std::shared_ptr<const DiscEdits> edits,
                                                    std::unique_ptr<psx::cd::DiscImage> image) {
  return std::make_unique<Image>(std::move(edits), std::move(image));
}

} // namespace psx::mods
