// file_edits.h — FileEdits: what a mod changes in one file of a disc, sector by sector (plan 0329).
//
// A sector is seen as its payload: the subheader and the user data after it, 8 + 2048 bytes of a data sector and
// 8 + 2324 of an XA (sound or movie) sector, without the address and error-correction bytes no reader looks at. An edit
// holds new bytes only; content that moved inside the file is named by where the original has it, so a mod carries
// nothing of the game's own. Each edit names the CRC-32 of the original payload it was made from.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace psx::mods {

inline constexpr std::size_t kPayloadAt = 16;      // in a raw 2352-byte sector
inline constexpr std::size_t kPayloadBytes = 2332; // of an XA sector, the longest
inline constexpr std::size_t kPayloadData = 8;     // the user data's place in the payload
inline constexpr std::size_t kSectorData = 2048;   // user bytes of a data sector

// The payload's length by its own subheader.
std::size_t payloadLength(std::span<const std::uint8_t> payload);
std::uint32_t payloadCheck(std::span<const std::uint8_t> payload);

// `length` bytes of a sector's payload from `at`: new ones at `bytes` in FileEdits::bytes, or the original's from
// `fromAt` of the payload of its sector `fromSector`.
struct EditRun {
  std::uint16_t at = 0;
  std::uint16_t length = 0;
  bool copied = false;
  std::uint16_t fromAt = 0;
  std::uint32_t fromSector = 0;
  std::size_t bytes = 0;
};

struct SectorEdit {
  std::uint32_t sector = 0; // in the file
  std::uint32_t check = 0;  // payloadCheck of the original; 0 past the original's end
  std::vector<EditRun> runs;
};

struct FileEdits {
  std::uint32_t originalSize = 0; // as the disc's directory gives them
  std::uint32_t size = 0;
  std::vector<SectorEdit> sectors; // ascending
  std::vector<std::uint8_t> bytes;

  static std::uint32_t sectorsOf(std::uint32_t size) {
    return (size + static_cast<std::uint32_t>(kSectorData) - 1u) / static_cast<std::uint32_t>(kSectorData);
  }
  // Appends new bytes at `at` of `edit`, joined to the run before where they follow it.
  void put(SectorEdit &edit, std::size_t at, std::uint8_t byte);

  [[nodiscard]] std::vector<std::uint8_t> write() const;
  // Null with `error` for bytes write() did not make; every place in the result is inside its sector.
  static std::optional<FileEdits> read(std::span<const std::uint8_t> file, std::string &error);
};

} // namespace psx::mods
