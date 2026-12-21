// record_cluts.h — the CLUTs a record sampled, so a primitive drawn into a copy of it samples the same entries.
#pragma once

#include "device_vram.h"
#include "frame_record.h"
#include "palette_cycle.h"
#include "vram_pixel.h"

#include <compare>
#include <cstdint>
#include <span>
#include <vector>

namespace psx::present {

class RecordCluts {
public:
  // An in-between `t` of the way from `earlier` to the shown record, with the palette cycles of its sample.
  struct Between {
    const FrameRecord &earlier;
    float t;
    const CycledRows &cycles;
  };
  // The pool offsets `shown` sampled, by texture depth and the row the entries came from: a title may copy
  // another palette into a CLUT row between its draws, so one CLUT attribute names several.
  void index(const FrameRecord &shown);
  // As index(shown), and a cycled CLUT row both records sampled as different frames of its cycle resolves to
  // their blend at `between.t`.
  void index(const FrameRecord &shown, Between between);
  // A copy the record being assembled makes here; the caller walks its entries in order.
  void follow(const VramCopy &copy);
  // Sets `primitive`'s CLUT offset in `into`, which holds the indexed record's pools: the entries the record
  // sampled (blended with the earlier record's at a cycle step), else the ones `vram` holds now,
  // appended. False when the pool is full.
  [[nodiscard]] bool resolve(FrameRecord &into, DrawPrimitive &primitive, const gpu::DeviceVram &vram);

private:
  // The row a CLUT's entries came from, back through the copies a record has made so far.
  class CopiedRows {
  public:
    void clear();
    void add(const VramCopy &copy);
    [[nodiscard]] gpu::VramPoint source(gpu::VramPoint row, int width) const;

  private:
    struct Copy {
      int srcX;
      int srcY;
      int dstX;
      int dstY;
      int width;
      int height;
    };
    std::vector<Copy> copies_;
  };
  struct Key {
    int texMode;
    int x;
    int y;
    auto operator<=>(const Key &) const = default;
  };
  struct Indexed {
    Key key;
    std::uint32_t offset;
    bool settled; // offset is final in the record being assembled
  };
  static Key keyOf(const DrawPrimitive &primitive, const CopiedRows &copied);
  static const Indexed *find(std::span<const Indexed> offsets, const Key &key);
  static void collect(const FrameRecord &record, std::vector<Indexed> &out);

  std::vector<Indexed> offsets_;        // sorted by key
  std::vector<Indexed> earlierOffsets_; // sorted by key
  CopiedRows copied_;                   // the assembled record's copies so far
  const FrameRecord *earlier_ = nullptr;
  const CycledRows *cycles_ = nullptr;
  float t_ = 1.0f;
};

} // namespace psx::present
