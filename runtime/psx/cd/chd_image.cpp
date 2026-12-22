#include "chd_image.h"

#include "cd_position.h"
#include "host_clock.h"
#include "number_text.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>

namespace psx::cd {
namespace {

constexpr std::uint32_t kRawFrame = kRawSectorBytes + 96u; // raw sector + subcode, the CHD CD unit

// Parses one CHD metadata record and appends its physical layout from `physical_lba`.
bool parseTrackMetadata(const char *metadata, bool metadata2, int32_t *physical_lba, DiscTrackInfo *out_track) {
  if (!metadata || !physical_lba || !out_track) {
    return false;
  }

  // CHT2 adds PREGAP PGTYPE PGSUB POSTGAP after the CHTR fields.
  constexpr std::array<std::string_view, 8> kKeys{
      "TRACK:", "TYPE:", "SUBTYPE:", "FRAMES:", "PREGAP:", "PGTYPE:", "PGSUB:", "POSTGAP:"};
  const std::size_t keyCount = metadata2 ? 8 : 4;
  std::array<std::string_view, 8> values{};
  std::string_view rest(metadata);
  for (std::size_t i = 0; i < keyCount; i++) {
    rest.remove_prefix(std::min(rest.find_first_not_of(" \t\r\n"), rest.size()));
    const std::size_t end = std::min(rest.find_first_of(" \t\r\n"), rest.size());
    const std::string_view field = rest.substr(0, end);
    rest.remove_prefix(end);
    if (!field.starts_with(kKeys[i]) || field.size() == kKeys[i].size()) {
      return false;
    }
    values[i] = field.substr(kKeys[i].size());
  }
  const std::optional<int> parsed_track_number = psx::config::parseInt(values[0]);
  const std::optional<int> parsed_frames = psx::config::parseInt(values[3]);
  const std::optional<int> parsed_pregap = metadata2 ? psx::config::parseInt(values[4]) : std::optional<int>(0);
  const std::optional<int> parsed_postgap = metadata2 ? psx::config::parseInt(values[7]) : std::optional<int>(0);
  if (!parsed_track_number.has_value() || !parsed_frames.has_value() || !parsed_pregap.has_value() ||
      !parsed_postgap.has_value() || *parsed_track_number <= 0 || *parsed_track_number > 99 || *parsed_frames <= 0 ||
      *parsed_pregap < 0 || *parsed_postgap < 0 || (values[1] != "MODE2_RAW" && values[1] != "AUDIO") ||
      values[2] != "NONE") {
    return false;
  }

  const int track_number = *parsed_track_number;
  const int frames = *parsed_frames;
  const int pregap = *parsed_pregap;
  const int postgap = *parsed_postgap;
  const int pregap_in_file = metadata2 && values[5].starts_with('V') ? pregap : 0;
  if (frames < pregap_in_file) {
    return false;
  }
  DiscTrackInfo track{};
  track.number = static_cast<uint8_t>(track_number);
  track.pregap = track_number == 1 ? kLeadInSectors : (pregap_in_file ? 0 : pregap);
  track.pregap_dv = pregap_in_file;
  const int64_t start = static_cast<int64_t>(*physical_lba) + track.pregap + track.pregap_dv;
  track.sectors = static_cast<uint32_t>(frames - track.pregap_dv);
  track.postgap = postgap;
  const int64_t next = start + track.sectors + track.postgap;
  if (start < INT32_MIN || start > INT32_MAX || next < INT32_MIN || next > INT32_MAX) {
    return false;
  }
  track.lba = static_cast<int32_t>(start);
  *physical_lba = static_cast<int32_t>(next);
  *out_track = track;
  return true;
}

} // namespace

std::unique_ptr<ChdImage> ChdImage::open(const std::filesystem::path &image, std::string &error) {
  // libchdr opens with the C runtime narrow fopen.
  const std::string native = image.string();
  chd_file *chd = nullptr;
  if (const chd_error opened = chd_open(native.c_str(), CHD_OPEN_READ, nullptr, &chd); opened != CHDERR_NONE) {
    error = std::string("the CHD does not open: ") + chd_error_string(opened);
    return nullptr;
  }
  std::unique_ptr<ChdImage> disc(new ChdImage);
  disc->chd_.reset(chd);
  const chd_header *h = chd_get_header(chd);
  disc->framesPerHunk_ = h->hunkbytes / kRawFrame;
  disc->hunkCount_ = h->totalhunks;
  if (disc->framesPerHunk_ == 0) {
    error = "the CHD is not a CD image";
    return nullptr;
  }
  if (!disc->readTracks(error)) {
    return nullptr;
  }
  disc->hunks_ = std::make_unique<HunkReader>(chd, native);
  return disc;
}

bool ChdImage::readTracks(std::string &error) {
  std::int32_t physical_lba = -kLeadInSectors;
  for (std::uint32_t index = 0; index < kDiscMaxTracks; ++index) {
    char metadata[256] = {};
    std::uint32_t length = 0;
    const auto read = [&](std::uint32_t tag) {
      return chd_get_metadata(chd_.get(), tag, index, metadata, sizeof metadata, &length, nullptr, nullptr) ==
             CHDERR_NONE;
    };
    const bool metadata2 = read(CDROM_TRACK_METADATA2_TAG);
    if (!metadata2 && !read(CDROM_TRACK_METADATA_TAG)) {
      break;
    }
    DiscTrackInfo track{};
    if (!parseTrackMetadata(metadata, metadata2, &physical_lba, &track)) {
      error = "the CHD holds a track this port cannot read: " + std::string(metadata);
      return false;
    }
    tracks_.push_back(track);
  }
  if (tracks_.empty()) {
    error = "the CHD names no CD track";
    return false;
  }
  return true;
}

// The one place a hunk is read; it counts lookups, hits (decoded ahead), fills and the caller's time on fills.
const std::uint8_t *ChdImage::residentHunk(std::uint32_t hunk, std::uint32_t lba, const char *reader) {
  lookups_++;
  const std::uint64_t started = psx::platform::hostNowNs();
  const HunkReader::Fetch fetched = hunks_->hunk(hunk);
  if (fetched.resident) {
    hits_++;
    return fetched.data;
  }
  const std::uint64_t elapsed = psx::platform::hostNowNs() - started;
  fills_++;
  fillNs_ += elapsed;
  worstFillNs_ = std::max(worstFillNs_, elapsed);
  // The hunk sequence is the working set the read-ahead is sized from.
  lucent::debug("dischunk",
                "fill hunk={} lba={} by={} us={} lookups={} fills={}",
                hunk,
                lba,
                reader,
                elapsed / 1000,
                lookups_,
                fills_);
  return fetched.data;
}

const std::uint8_t *ChdImage::sector(std::uint32_t lba, const char *reader) {
  const std::uint32_t hunk = lba / framesPerHunk_;
  if (hunk >= hunkCount_) {
    return nullptr;
  }
  const std::uint8_t *base = residentHunk(hunk, lba, reader);
  return base == nullptr ? nullptr : base + static_cast<std::size_t>(lba % framesPerHunk_) * kRawFrame;
}

std::uint32_t ChdImage::sectorCount() const {
  return hunkCount_ * framesPerHunk_;
}

void ChdImage::readReport(const char *when) const {
  lucent::info("disc",
               "{}: {} hunk lookup(s), {} hit(s), {} fill(s) ({:.1f}% miss), {:.1f} ms waiting on fills, "
               "worst fill {:.1f} ms",
               when,
               lookups_,
               hits_,
               fills_,
               lookups_ ? 100.0 * static_cast<double>(fills_) / static_cast<double>(lookups_) : 0.0,
               static_cast<double>(fillNs_) / 1e6,
               static_cast<double>(worstFillNs_) / 1e6);
}

std::string ChdImage::summary() const {
  return std::to_string(hunkCount_) + " hunks, " + std::to_string(framesPerHunk_) + " frames/hunk";
}

} // namespace psx::cd
