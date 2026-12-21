#include "record_cluts.h"

#include "blend.h"
#include "vram_pixel.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>

namespace psx::present {
namespace {

std::size_t entryCount(const DrawPrimitive &primitive) {
  return gpu::clutEntryCount(static_cast<gpu::TexDepth>(primitive.state.texMode));
}

bool samplesClut(const DrawPrimitive &primitive) {
  return primitive.textured && primitive.state.texMode < 2;
}

std::uint32_t appendFromVram(FrameRecord &record, gpu::VramPoint at, std::size_t count, const gpu::DeviceVram &vram) {
  std::array<std::uint16_t, 256> entries{};
  vram.read({at.x, at.y, static_cast<int>(count), 1}, std::span<std::uint16_t>(entries.data(), count));
  return record.appendClut(std::span<const std::uint16_t>(entries.data(), count));
}

std::uint32_t channel(std::uint16_t entry, unsigned shift) {
  return (entry >> shift) & 0x1Fu;
}

// Each 5-bit channel blended, the STP bit the later entry's; 0x0000 is the transparent texel, so it is never
// blended into or out of, nor landed on.
std::uint16_t blendEntry(std::uint16_t from, std::uint16_t to, float t) {
  if (from == 0 || to == 0) {
    return to;
  }
  std::uint32_t blended = to & 0x8000u;
  for (const unsigned shift : {0u, 5u, 10u}) {
    const auto at = static_cast<std::uint32_t>(
        lerpInt(static_cast<std::int32_t>(channel(from, shift)), static_cast<std::int32_t>(channel(to, shift)), t));
    blended |= at << shift;
  }
  return blended == 0 ? to : static_cast<std::uint16_t>(blended);
}

} // namespace

void RecordCluts::CopiedRows::clear() {
  copies_.clear();
}

void RecordCluts::CopiedRows::add(const VramCopy &copy) {
  copies_.push_back({.srcX = copy.srcX,
                     .srcY = copy.srcY,
                     .dstX = copy.dstX,
                     .dstY = copy.dstY,
                     .width = copy.width,
                     .height = copy.height});
}

gpu::VramPoint RecordCluts::CopiedRows::source(gpu::VramPoint row, int width) const {
  for (auto copy = copies_.rbegin(); copy != copies_.rend(); ++copy) {
    const int dx = row.x - copy->dstX;
    const int dy = row.y - copy->dstY;
    if (dx >= 0 && dy >= 0 && dx + width <= copy->width && dy < copy->height) {
      row = {.x = copy->srcX + dx, .y = copy->srcY + dy};
    }
  }
  return row;
}

RecordCluts::Key RecordCluts::keyOf(const DrawPrimitive &primitive, const CopiedRows &copied) {
  const gpu::VramPoint row =
      copied.source(gpu::decodeClut(primitive.clutWord), static_cast<int>(entryCount(primitive)));
  return {.texMode = primitive.state.texMode, .x = row.x, .y = row.y};
}

const RecordCluts::Indexed *RecordCluts::find(std::span<const Indexed> offsets, const Key &key) {
  const auto at = std::lower_bound(offsets.begin(), offsets.end(), key, [](const Indexed &entry, const Key &k) {
    return entry.key < k;
  });
  return at != offsets.end() && at->key == key ? &*at : nullptr;
}

void RecordCluts::collect(const FrameRecord &record, std::vector<Indexed> &out) {
  out.clear();
  CopiedRows copied;
  for (const RecordEntry &entry : record.entries()) {
    if (const auto *copy = std::get_if<VramCopy>(&entry)) {
      copied.add(*copy);
    } else if (const auto *primitive = std::get_if<DrawPrimitive>(&entry);
               primitive != nullptr && samplesClut(*primitive) && primitive->clutOffset != kNoClut) {
      const Indexed indexed{keyOf(*primitive, copied), primitive->clutOffset, false};
      // Neighbours mostly share a CLUT; a repeat changes nothing the sort and unique keep.
      if (out.empty() || out.back().key != indexed.key || out.back().offset != indexed.offset) {
        out.push_back(indexed);
      }
    }
  }
  std::sort(out.begin(), out.end(), [](const Indexed &a, const Indexed &b) {
    return a.key != b.key ? a.key < b.key : a.offset < b.offset;
  });
  out.erase(std::unique(out.begin(),
                        out.end(),
                        [](const Indexed &a, const Indexed &b) {
                          return a.key == b.key;
                        }),
            out.end());
}

void RecordCluts::index(const FrameRecord &shown) {
  copied_.clear();
  collect(shown, offsets_);
  earlierOffsets_.clear();
  earlier_ = nullptr;
  cycles_ = nullptr;
  t_ = 1.0f;
}

void RecordCluts::index(const FrameRecord &shown, Between between) {
  copied_.clear();
  collect(shown, offsets_);
  collect(between.earlier, earlierOffsets_);
  earlier_ = &between.earlier;
  cycles_ = &between.cycles;
  t_ = between.t;
}

void RecordCluts::follow(const VramCopy &copy) {
  copied_.add(copy);
}

bool RecordCluts::resolve(FrameRecord &into, DrawPrimitive &primitive, const gpu::DeviceVram &vram) {
  if (!samplesClut(primitive)) {
    return true;
  }
  const Key key = keyOf(primitive, copied_);
  const std::size_t count = entryCount(primitive);
  auto at = std::lower_bound(offsets_.begin(), offsets_.end(), key, [](const Indexed &entry, const Key &k) {
    return entry.key < k;
  });
  if (at == offsets_.end() || at->key != key) {
    const std::uint32_t appended = appendFromVram(into, {.x = key.x, .y = key.y}, count, vram);
    if (appended == kNoClut) {
      return false;
    }
    at = offsets_.insert(at, {key, appended, true});
  }
  if (!at->settled) {
    at->settled = true;
    const Indexed *before = earlier_ != nullptr ? find(earlierOffsets_, key) : nullptr;
    if (before != nullptr) {
      const std::span<const std::uint16_t> from = earlier_->clutPool().subspan(before->offset, count);
      const std::span<const std::uint16_t> to = into.clutPool().subspan(at->offset, count);
      if (!std::equal(from.begin(), from.end(), to.begin()) && cycles_->steps(key.x, key.y, from, to)) {
        std::array<std::uint16_t, 256> entries{};
        for (std::size_t i = 0; i < count; i++) {
          entries[i] = blendEntry(from[i], to[i], t_);
        }
        const std::uint32_t blended = into.appendClut(std::span<const std::uint16_t>(entries.data(), count));
        if (blended == kNoClut) {
          return false;
        }
        at->offset = blended;
        lucent::debug("clut", "in-between at t={:.2f} cross-fades the cycled CLUT row ({}, {})", t_, key.x, key.y);
      }
    }
  }
  primitive.clutOffset = at->offset;
  return true;
}

} // namespace psx::present
