// texture_replacements.h — TextureReplacements: images standing in for the texels of a VRAM upload (plan 0204).
//
// A replacement is keyed by the content of the GP0(A0) upload it stands in for, never by where it lands: the hash of
// the upload's pixels, the texture mode its texels are read at and, optionally, the CLUT they are read through. The
// sealed records' uploads, fills, copies and draws keep the table of live uploads, each with the parts written since
// (a title may keep CLUT rows in a page's unused corner); a textured primitive whose texels lie inside one live
// upload with a replacement and clear of those parts samples the replacement's atlas instead of VRAM
// (gpu::kOpReplace), RecordPlanner asking at plan time, so replayed in-betweens sample it too.
#pragma once

#include "blob_codec.h"
#include "frame_record.h"
#include "record_geometry.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace psx::present {

class TextureReplacements {
public:
  // A rect of VRAM halfwords an upload wrote, its pixels' hash, and the halfwords written over since.
  struct Upload {
    gpu::RecordRect rect;
    std::uint64_t hash = 0;
    gpu::RectRegion written;
  };
  // An image for the texels of upload `upload` read at `texMode` (0 4-bit, 1 8-bit, 2 15-bit), through a CLUT whose
  // entries hash to `clut` or any: `scale` atlas pixels a texel, RGBA8 rows, alpha below half transparent. Indexed art
  // holds CLUT indices in red, read through the primitive's live CLUT, so palette cycles keep working.
  struct Art {
    std::uint64_t upload = 0;
    int texMode = 0;
    std::optional<std::uint64_t> clut;
    bool indexed = false;
    int scale = 1;
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
  };
  // Where a primitive's texels come from: its upload's first texel across VRAM at the art's mode, the atlas pixel
  // that texel starts at, the upload's size in texels and the art's scale.
  struct Stamp {
    int texelX = 0;
    int texelY = 0;
    int atlasX = 0;
    int atlasY = 0;
    int width = 0;
    int height = 0;
    int scale = 1;
    bool indexed = false;
  };
  struct Atlas {
    std::uint64_t generation = 0;
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
  };

  // A real frame's record, in order: its uploads become live, and what writes over a live upload marks that part, or
  // ends it when it covers it.
  void track(const FrameRecord &record);
  // The live uploads, for a machine state: what VRAM holds is machine state, and art is the player's.
  void save(platform::BlobWriter &out) const;
  bool load(platform::BlobReader &in, std::string &error);
  // The art `primitive` samples, none when its texels are not wholly inside one live upload that has art.
  [[nodiscard]] std::optional<Stamp> find(const DrawPrimitive &primitive,
                                          std::span<const std::uint16_t> clutPool) const;
  [[nodiscard]] std::span<const Upload> uploads() const {
    return uploads_;
  }
  [[nodiscard]] std::optional<Upload> upload(std::uint64_t hash) const;
  // Adds `art`, replacing any for the same upload, mode and CLUT; its size must be the upload's texels times its scale.
  void add(Art art);
  // The art packed one image under another, null with none.
  [[nodiscard]] const Atlas *atlas() const {
    return entries_.empty() ? nullptr : &atlas_;
  }
  // The texels a mode reads from one VRAM halfword.
  [[nodiscard]] static int texelsPerHalfword(int texMode) {
    return 1 << (2 - texMode);
  }
  // A CLUT's identity: the hash of its entries.
  [[nodiscard]] static std::uint64_t clutHash(std::span<const std::uint16_t> entries);

private:
  struct Entry {
    Art art;
    int atlasX = 0;
    int atlasY = 0;
  };
  void pack();
  // Whether a live upload with this hash has art; such uploads alone are checked against draws.
  [[nodiscard]] bool hasArt(std::uint64_t hash) const;
  void end(const gpu::RecordRect &written);

  std::vector<Upload> uploads_;
  std::vector<Entry> entries_;
  Atlas atlas_;
};

} // namespace psx::present
