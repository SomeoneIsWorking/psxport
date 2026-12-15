#include "texture_replacements.h"

#include "content_hash.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <variant>

namespace psx::present {
namespace {

// Wider than any art, narrower than every backend's texture limit.
constexpr int kAtlasWidth = 4096;
constexpr int kPageTexels = 256;

std::span<const std::uint8_t> bytesOf(std::span<const std::uint16_t> halfwords) {
  return {reinterpret_cast<const std::uint8_t *>(halfwords.data()), halfwords.size_bytes()};
}

constexpr std::uint8_t kStateVersion = 1;
// More live uploads than VRAM holds 16x1 rows is a corrupt state.
constexpr std::uint32_t kMaxUploads = gpu::kVramWidth * gpu::kVramHeight / 16;

void writeRect(platform::BlobWriter &out, const gpu::RecordRect &rect) {
  out.i32(rect.x0);
  out.i32(rect.y0);
  out.i32(rect.x1);
  out.i32(rect.y1);
}

// An upload's identity: its size and pixels, row-major.
std::uint64_t uploadHash(int width, int height, std::span<const std::uint16_t> pixels) {
  const std::array<std::int32_t, 2> size{width, height};
  return platform::ContentHash()
      .add({reinterpret_cast<const std::uint8_t *>(size.data()), sizeof size})
      .add(bytesOf(pixels))
      .value();
}

gpu::RecordRect readRect(platform::BlobReader &in) {
  gpu::RecordRect rect;
  rect.x0 = in.i32();
  rect.y0 = in.i32();
  rect.x1 = in.i32();
  rect.y1 = in.i32();
  return rect;
}

} // namespace

void TextureReplacements::save(platform::BlobWriter &out) const {
  out.u8(kStateVersion);
  out.u32(static_cast<std::uint32_t>(uploads_.size()));
  for (const Upload &upload : uploads_) {
    writeRect(out, upload.rect);
    out.u64(upload.hash);
    out.u32(static_cast<std::uint32_t>(upload.written.rects().size()));
    for (const gpu::RecordRect &part : upload.written.rects()) {
      writeRect(out, part);
    }
  }
}

bool TextureReplacements::load(platform::BlobReader &in, std::string &error) {
  if (!in.expectLayout("textures", kStateVersion, error)) {
    return false;
  }
  const std::uint32_t count = in.u32();
  if (!in.ok() || count > kMaxUploads) {
    error = "the textures section names " + std::to_string(count) + " live uploads";
    return false;
  }
  std::vector<Upload> uploads(count);
  for (Upload &upload : uploads) {
    upload.rect = readRect(in);
    upload.hash = in.u64();
    const std::uint32_t parts = in.u32();
    if (!in.ok() || parts > gpu::RectRegion::kMaxRects) {
      error = "the textures section's upload carries " + std::to_string(parts) + " written parts";
      return false;
    }
    for (std::uint32_t i = 0; i < parts; ++i) {
      upload.written.add(readRect(in));
    }
  }
  if (!in.ok()) {
    error = "the textures section did not decode";
    return false;
  }
  uploads_ = std::move(uploads);
  relink();
  return true;
}

void TextureReplacements::forgetUploads() {
  uploads_.clear();
  relink();
}

std::uint64_t TextureReplacements::clutHash(std::span<const std::uint16_t> entries) {
  return platform::ContentHash::of(bytesOf(entries));
}

void TextureReplacements::end(const gpu::RecordRect &written) {
  std::erase_if(uploads_, [&written](Upload &upload) {
    if (!gpu::rectsOverlap(upload.rect, written)) {
      return false;
    }
    if (gpu::rectsCover(std::span(&written, 1), std::span(&upload.rect, 1))) {
      return true;
    }
    upload.written.add(written);
    return false;
  });
}

void TextureReplacements::relink() {
  live_.clear();
  for (std::size_t entry = 0; entry < entries_.size(); ++entry) {
    const Art &art = entries_[entry].art;
    const int per = texelsPerHalfword(art.texMode);
    for (std::size_t upload = 0; upload < uploads_.size(); ++upload) {
      const gpu::RecordRect &rect = uploads_[upload].rect;
      if (uploads_[upload].hash != art.upload) {
        continue;
      }
      const int x0 = (rect.x0 * per) + art.x;
      const int y0 = rect.y0 + art.y;
      live_.push_back({entry, upload, {x0, y0, x0 + (art.width / art.scale), y0 + (art.height / art.scale)}});
    }
  }
}

void TextureReplacements::apply() {
  if (pending_.empty()) {
    return;
  }
  for (Pending &pending : pending_) {
    std::erase_if(entries_, [&pending](const Entry &entry) {
      return sameKey(entry.art, pending.art);
    });
    if (pending.adds) {
      entries_.push_back({std::move(pending.art), 0, 0});
    }
  }
  pending_.clear();
  pack();
  relink();
}

void TextureReplacements::track(const FrameRecord &record) {
  apply();
  const std::span<const std::uint16_t> pool = record.uploadPixels();
  for (const RecordEntry &entry : record.entries()) {
    if (const auto *upload = std::get_if<VramUpload>(&entry)) {
      const gpu::RecordRect rect{upload->x, upload->y, upload->x + upload->width, upload->y + upload->height};
      const auto count = static_cast<std::size_t>(upload->width) * static_cast<std::size_t>(upload->height);
      const std::uint64_t hash =
          uploadHash(upload->width,
                     upload->height,
                     pool.subspan(upload->pixelOffset, std::min(count, pool.size() - upload->pixelOffset)));
      end(rect);
      uploads_.push_back({rect, hash, {}});
      if (!entries_.empty()) {
        relink();
      }
      lucent::debug("tex", "upload {:016X} ({},{} {}x{})", hash, rect.x0, rect.y0, upload->width, upload->height);
    } else if (const auto *primitive = std::get_if<DrawPrimitive>(&entry)) {
      // Only uploads with art are checked against draws; a draw over any other changes no replacement.
      if (!live_.empty()) {
        const gpu::RecordRect drawn = gpu::drawBounds(*primitive);
        for (const Live &live : live_) {
          Upload &upload = uploads_[live.upload];
          if (gpu::rectsOverlap(upload.rect, drawn)) {
            upload.written.add(drawn);
          }
        }
      }
    } else if (const std::optional<gpu::RecordRect> written = gpu::entryWrittenRect(entry)) {
      end(*written);
      if (!entries_.empty()) {
        relink();
      }
    }
  }
}

std::optional<TextureReplacements::Upload> TextureReplacements::upload(std::uint64_t hash) const {
  const auto found = std::ranges::find(uploads_, hash, &Upload::hash);
  return found == uploads_.end() ? std::nullopt : std::optional(*found);
}

std::optional<TextureReplacements::Stamp>
TextureReplacements::find(const DrawPrimitive &primitive, std::span<const std::uint16_t> clutPool, float moment) const {
  const RecordDrawState &state = primitive.state;
  if (live_.empty() || !primitive.textured || state.texMode > 2 || state.windowMaskX != 0 || state.windowMaskY != 0) {
    return std::nullopt;
  }
  const gpu::RecordRect box = gpu::texelBox(primitive);
  if (box.x0 < 0 || box.y0 < 0 || box.x1 > kPageTexels || box.y1 > kPageTexels) {
    return std::nullopt;
  }
  const int per = texelsPerHalfword(state.texMode);
  const gpu::RecordRect texels{
      state.texPageX * per + box.x0, state.texPageY + box.y0, state.texPageX * per + box.x1, state.texPageY + box.y1};
  const gpu::RecordRect halfwords{texels.x0 / per, texels.y0, (texels.x1 + per - 1) / per, texels.y1};
  std::optional<std::uint64_t> clut;
  for (const Live &live : live_) {
    const Art &art = entries_[live.entry].art;
    if (art.texMode != state.texMode || texels.x0 < live.texels.x0 || texels.x1 > live.texels.x1 ||
        texels.y0 < live.texels.y0 || texels.y1 > live.texels.y1 ||
        std::ranges::any_of(uploads_[live.upload].written.rects(), [&halfwords](const gpu::RecordRect &part) {
          return gpu::rectsOverlap(part, halfwords);
        })) {
      continue;
    }
    if (art.clut) {
      if (primitive.clutOffset == kNoClut) {
        continue;
      }
      if (!clut) {
        const std::size_t entries = state.texMode == 0 ? 16u : 256u;
        clut = clutHash(clutPool.subspan(primitive.clutOffset, entries));
      }
      if (*clut != *art.clut) {
        continue;
      }
    }
    const int phase =
        std::clamp(static_cast<int>(std::ceil(moment * static_cast<float>(art.phases))) - 1, 0, art.phases - 1);
    return Stamp{.texelX = live.texels.x0,
                 .texelY = live.texels.y0,
                 .atlasX = entries_[live.entry].atlasX + (phase * art.width),
                 .atlasY = entries_[live.entry].atlasY,
                 .width = live.texels.x1 - live.texels.x0,
                 .height = live.texels.y1 - live.texels.y0,
                 .scale = art.scale,
                 .indexed = art.indexed,
                 .semiTransparent = art.semiTransparent};
  }
  return std::nullopt;
}

bool TextureReplacements::sameKey(const Art &a, const Art &b) {
  return a.upload == b.upload && a.texMode == b.texMode && a.clut == b.clut && a.indexed == b.indexed;
}

void TextureReplacements::add(Art art) {
  if (art.scale < 1 || art.phases < 1 || art.x < 0 || art.y < 0 || art.width < art.scale || art.height < art.scale ||
      art.width % art.scale != 0 || art.height % art.scale != 0 || art.width * art.phases > kAtlasWidth ||
      art.rgba.size() != static_cast<std::size_t>(art.width) * static_cast<std::size_t>(art.height) *
                             static_cast<std::size_t>(art.phases) * 4u) {
    lucent::error("textures",
                  "art for upload {:016X}: {}x{} at scale {}, {} phases, {} bytes",
                  art.upload,
                  art.width,
                  art.height,
                  art.scale,
                  art.phases,
                  art.rgba.size());
    std::abort();
  }
  pending_.push_back({std::move(art), true});
}

void TextureReplacements::remove(const Art &key) {
  pending_.push_back({{.upload = key.upload, .texMode = key.texMode, .clut = key.clut, .indexed = key.indexed}, false});
}

// Shelves of the tallest art first.
void TextureReplacements::pack() {
  std::vector<Entry *> order;
  order.reserve(entries_.size());
  for (Entry &entry : entries_) {
    order.push_back(&entry);
  }
  std::ranges::sort(order, [](const Entry *a, const Entry *b) {
    return a->art.height > b->art.height;
  });
  int x = 0;
  int y = 0;
  int shelf = 0;
  for (Entry *entry : order) {
    const int width = entry->art.width * entry->art.phases;
    if (x + width > kAtlasWidth) {
      x = 0;
      y += shelf;
      shelf = 0;
    }
    entry->atlasX = x;
    entry->atlasY = y;
    x += width;
    shelf = std::max(shelf, entry->art.height);
  }
  atlas_.width = kAtlasWidth;
  atlas_.height = std::max(y + shelf, 1);
  atlas_.rgba.assign(static_cast<std::size_t>(atlas_.width) * static_cast<std::size_t>(atlas_.height) * 4u, 0);
  for (const Entry &entry : entries_) {
    const auto rowBytes = static_cast<std::size_t>(entry.art.width) * 4u;
    for (int phase = 0; phase < entry.art.phases; ++phase) {
      const std::uint8_t *image = entry.art.rgba.data() + (static_cast<std::size_t>(phase) *
                                                           static_cast<std::size_t>(entry.art.height) * rowBytes);
      for (int row = 0; row < entry.art.height; ++row) {
        std::memcpy(atlas_.rgba.data() +
                        ((static_cast<std::size_t>(entry.atlasY + row) * kAtlasWidth) + entry.atlasX +
                         (static_cast<std::size_t>(phase) * static_cast<std::size_t>(entry.art.width))) *
                            4u,
                    image + (static_cast<std::size_t>(row) * rowBytes),
                    rowBytes);
      }
    }
  }
  ++atlas_.generation;
}

} // namespace psx::present
