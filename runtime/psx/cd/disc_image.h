// disc_image.h — psx::cd::DiscImage: one opened disc image, answering raw sectors by LBA and its track table.
// ChdImage reads a CHD, CueImage a cue sheet or a bare raw .bin; Disc is their only caller.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace psx::cd {

inline constexpr int kDiscMaxTracks = 99;

struct DiscTrackInfo {
  std::uint8_t number;
  std::int32_t lba;       // INDEX 01
  std::uint32_t sectors;  // from INDEX 01
  std::int32_t pregap;    // sectors before it the image does not hold
  std::int32_t pregap_dv; // sectors before it the image holds
  std::int32_t postgap;
};

class DiscImage {
public:
  DiscImage() = default;
  virtual ~DiscImage() = default;
  DiscImage(const DiscImage &) = delete;
  DiscImage &operator=(const DiscImage &) = delete;

  // The raw 2352-byte sector, valid until the next call; null outside the image or on a read error. `reader` names
  // the caller in the diagnostics.
  virtual const std::uint8_t *sector(std::uint32_t lba, const char *reader) = 0;
  // Sectors the image addresses, from LBA 0.
  virtual std::uint32_t sectorCount() const = 0;
  // Prints the read counters; `when` labels the moment.
  virtual void readReport(const char *when) const = 0;
  // What the open found, for its log line.
  virtual std::string summary() const = 0;
  // The player's own image under one a mod's changes lie over (Disc::setLayer); else this.
  virtual DiscImage &original() {
    return *this;
  }

  const std::vector<DiscTrackInfo> &tracks() const {
    return tracks_;
  }

protected:
  std::vector<DiscTrackInfo> tracks_;
};

} // namespace psx::cd
