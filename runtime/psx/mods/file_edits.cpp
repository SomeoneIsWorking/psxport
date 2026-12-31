#include "file_edits.h"

#include "blob_codec.h"
#include "pack_hash.h"

#include <algorithm>
#include <array>

namespace psx::mods {
namespace {

constexpr std::array<std::uint8_t, 8> kMagic{'P', 'S', 'X', 'E', 'D', 'I', 'T', '1'};
constexpr std::uint8_t kFormTwo = 0x20; // of the subheader's submode
constexpr std::size_t kFormOneBytes = kPayloadData + kSectorData;

} // namespace

std::size_t payloadLength(std::span<const std::uint8_t> payload) {
  return (payload[2] & kFormTwo) != 0 ? kPayloadBytes : kFormOneBytes;
}

std::uint32_t payloadCheck(std::span<const std::uint8_t> payload) {
  return platform::crc32Of(payload.first(payloadLength(payload)));
}

void FileEdits::put(SectorEdit &edit, std::size_t at, std::uint8_t byte) {
  const bool follows = !edit.runs.empty() && !edit.runs.back().copied &&
                       edit.runs.back().at + static_cast<std::size_t>(edit.runs.back().length) == at &&
                       edit.runs.back().bytes + edit.runs.back().length == bytes.size();
  if (!follows) {
    edit.runs.push_back({.at = static_cast<std::uint16_t>(at), .bytes = bytes.size()});
  }
  bytes.push_back(byte);
  ++edit.runs.back().length;
}

std::vector<std::uint8_t> FileEdits::write() const {
  platform::BlobWriter out;
  out.bytes(kMagic);
  out.u32(originalSize);
  out.u32(size);
  out.u32(static_cast<std::uint32_t>(sectors.size()));
  for (const SectorEdit &edit : sectors) {
    out.u32(edit.sector);
    out.u32(edit.check);
    out.u16(static_cast<std::uint16_t>(edit.runs.size()));
    for (const EditRun &run : edit.runs) {
      out.u16(run.at);
      out.u16(run.length);
      out.u8(run.copied ? 1 : 0);
      if (run.copied) {
        out.u32(run.fromSector);
        out.u16(run.fromAt);
      } else {
        out.bytes(std::span(bytes).subspan(run.bytes, run.length));
      }
    }
  }
  return {out.bytesOut().begin(), out.bytesOut().end()};
}

std::optional<FileEdits> FileEdits::read(std::span<const std::uint8_t> file, std::string &error) {
  platform::BlobReader in(file);
  std::array<std::uint8_t, kMagic.size()> magic{};
  in.bytes(magic);
  FileEdits edits;
  edits.originalSize = in.u32();
  edits.size = in.u32();
  const std::uint32_t count = in.u32();
  if (!in.ok() || magic != kMagic || count > sectorsOf(edits.size)) {
    error = "it is not a file of disc changes";
    return std::nullopt;
  }
  const auto damaged = [&error] {
    error = "it is damaged";
    return std::nullopt;
  };
  const std::uint32_t originals = sectorsOf(edits.originalSize);
  std::array<std::uint8_t, kPayloadBytes> literal{};
  for (std::uint32_t i = 0; i < count; ++i) {
    SectorEdit edit{.sector = in.u32(), .check = in.u32(), .runs = {}};
    const std::uint16_t runs = in.u16();
    if (!in.ok() || edit.sector >= sectorsOf(edits.size) ||
        (!edits.sectors.empty() && edit.sector <= edits.sectors.back().sector)) {
      return damaged();
    }
    std::size_t past = 0;
    for (std::uint16_t r = 0; r < runs; ++r) {
      EditRun run{.at = in.u16(), .length = in.u16(), .copied = in.u8() != 0, .bytes = edits.bytes.size()};
      if (!in.ok() || run.at < past || run.length == 0 || run.at + std::size_t{run.length} > kPayloadBytes) {
        return damaged();
      }
      past = run.at + std::size_t{run.length};
      if (run.copied) {
        run.fromSector = in.u32();
        run.fromAt = in.u16();
        if (!in.ok() || run.fromSector >= originals || run.fromAt + std::size_t{run.length} > kPayloadBytes) {
          return damaged();
        }
      } else {
        const std::span<std::uint8_t> part = std::span(literal).first(run.length);
        in.bytes(part);
        if (!in.ok()) {
          return damaged();
        }
        edits.bytes.insert(edits.bytes.end(), part.begin(), part.end());
      }
      edit.runs.push_back(run);
    }
    edits.sectors.push_back(std::move(edit));
  }
  return edits;
}

} // namespace psx::mods
