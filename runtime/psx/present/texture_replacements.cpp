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
  rematch_ = true;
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
  matched_.clear();
  for (const Upload &upload : uploads_) {
    if (upload.matches) {
      matched_.push_back({upload.rect, upload.rect, upload.written.rects(), upload.matches.get()});
    }
    if (upload.copied) {
      matched_.push_back({upload.copiedRect, upload.rect, upload.written.rects(), upload.copied.get()});
    }
  }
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

void TextureReplacements::place(Entry &entry) {
  const int width = entry.art.width * entry.art.phases;
  const std::optional<gpu::RecordRect> room = space_.take(width, entry.art.height, true);
  if (!room) {
    lucent::warn("textures", "the replacement atlas has no room for {}x{} of art", width, entry.art.height);
    entry.atlas = {};
    return;
  }
  entry.atlas = *room;
  AtlasWrite write{*room, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * entry.art.height * 4u)};
  const auto rowBytes = static_cast<std::size_t>(entry.art.width) * 4u;
  const auto phases = static_cast<std::size_t>(entry.art.phases);
  const auto rows = static_cast<std::size_t>(entry.art.height);
  for (std::size_t phase = 0; phase < phases; ++phase) {
    for (std::size_t row = 0; row < rows; ++row) {
      std::memcpy(write.rgba.data() + ((row * phases + phase) * rowBytes),
                  entry.art.rgba.data() + ((phase * rows + row) * rowBytes),
                  rowBytes);
    }
  }
  writes_.push_back(std::move(write));
}

void TextureReplacements::apply() {
  if (lost_) {
    lost_ = false;
    writes_.clear();
    space_.clear();
    packs_.lost();
    for (Entry &entry : entries_) {
      place(entry);
    }
  }
  if (newPacks_) {
    packs_.use(std::move(*newPacks_));
    newPacks_.reset();
    rematch_ = true;
  }
  if (pending_.empty()) {
    return;
  }
  for (Pending &pending : pending_) {
    std::erase_if(entries_, [this, &pending](const Entry &entry) {
      if (!sameKey(entry.art, pending.art)) {
        return false;
      }
      space_.give(entry.atlas);
      return true;
    });
    if (pending.adds) {
      entries_.push_back({std::move(pending.art), {}});
      place(entries_.back());
    }
  }
  pending_.clear();
  relink();
}

void TextureReplacements::usePacks(std::shared_ptr<const PackSource> source) {
  newPacks_ = std::move(source);
}

void TextureReplacements::rematch(std::span<const std::uint16_t> vram) {
  rematch_ = false;
  for (Upload &upload : uploads_) {
    const int width = upload.rect.x1 - upload.rect.x0;
    const int height = upload.rect.y1 - upload.rect.y0;
    if (upload.pixels.empty() && upload.rect.x0 >= 0 && upload.rect.y0 >= 0 && upload.rect.x1 <= gpu::kVramWidth &&
        upload.rect.y1 <= gpu::kVramHeight) {
      std::vector<std::uint16_t> pixels;
      pixels.reserve(static_cast<std::size_t>(width) * height);
      for (int y = upload.rect.y0; y < upload.rect.y1; ++y) {
        const auto row = vram.subspan((static_cast<std::size_t>(y) * gpu::kVramWidth) + upload.rect.x0, width);
        pixels.insert(pixels.end(), row.begin(), row.end());
      }
      if (uploadHash(width, height, pixels) == upload.hash) {
        upload.pixels = std::move(pixels);
      }
    }
    upload.matches = packs_.match(upload.hash, width, height, upload.pixels);
    upload.copied = nullptr;
  }
  relink();
}

void TextureReplacements::landed(Upload upload) {
  upload.matches =
      packs_.match(upload.hash, upload.rect.x1 - upload.rect.x0, upload.rect.y1 - upload.rect.y0, upload.pixels);
  uploads_.push_back(std::move(upload));
  if (!entries_.empty() || packs_.used()) {
    relink();
  }
}

// A copy of texels one live upload still holds is an upload of them, and keeps the images of the one it came from.
void TextureReplacements::copyWithin(const VramCopy &copy) {
  const gpu::RecordRect from{copy.srcX, copy.srcY, copy.srcX + copy.width, copy.srcY + copy.height};
  const gpu::RecordRect to{copy.dstX, copy.dstY, copy.dstX + copy.width, copy.dstY + copy.height};
  std::optional<Upload> made;
  if (packs_.used() && to.x1 <= gpu::kVramWidth && to.y1 <= gpu::kVramHeight) {
    for (const Upload &source : uploads_) {
      if (source.pixels.empty() || !gpu::rectsCover(std::span(&source.rect, 1), std::span(&from, 1)) ||
          std::ranges::any_of(source.written.rects(), [&from](const gpu::RecordRect &part) {
            return gpu::rectsOverlap(part, from);
          })) {
        continue;
      }
      made.emplace(
          Upload{.rect = to, .hash = 0, .written = {}, .pixels = {}, .matches = {}, .copied = {}, .copiedRect = {}});
      const int stride = source.rect.x1 - source.rect.x0;
      for (int y = from.y0; y < from.y1; ++y) {
        const auto row =
            std::span(source.pixels)
                .subspan((static_cast<std::size_t>(y - source.rect.y0) * stride) + (from.x0 - source.rect.x0),
                         copy.width);
        made->pixels.insert(made->pixels.end(), row.begin(), row.end());
      }
      made->hash = uploadHash(copy.width, copy.height, made->pixels);
      const gpu::RecordRect &whole = source.copied ? source.copiedRect : source.rect;
      made->copied = source.copied ? source.copied : source.matches;
      made->copiedRect = {whole.x0 + to.x0 - from.x0,
                          whole.y0 + to.y0 - from.y0,
                          whole.x1 + to.x0 - from.x0,
                          whole.y1 + to.y0 - from.y0};
    }
  }
  end(to);
  if (made) {
    landed(std::move(*made));
  }
}

void TextureReplacements::track(const FrameRecord &record, std::span<const std::uint16_t> vram) {
  apply();
  if (rematch_) {
    rematch(vram);
  }
  packs_.advance(writes_);
  filled_ = filled_ || !writes_.empty();
  const std::span<const std::uint16_t> pool = record.uploadPixels();
  for (const RecordEntry &entry : record.entries()) {
    if (const auto *upload = std::get_if<VramUpload>(&entry)) {
      const gpu::RecordRect rect{upload->x, upload->y, upload->x + upload->width, upload->y + upload->height};
      const auto count = static_cast<std::size_t>(upload->width) * static_cast<std::size_t>(upload->height);
      const std::span<const std::uint16_t> pixels =
          pool.subspan(upload->pixelOffset, std::min(count, pool.size() - upload->pixelOffset));
      const std::uint64_t hash = uploadHash(upload->width, upload->height, pixels);
      end(rect);
      landed({.rect = rect,
              .hash = hash,
              .written = {},
              .pixels = {pixels.begin(), pixels.end()},
              .matches = {},
              .copied = {},
              .copiedRect = {}});
      lucent::debug("tex", "upload {:016X} ({},{} {}x{})", hash, rect.x0, rect.y0, upload->width, upload->height);
    } else if (const auto *primitive = std::get_if<DrawPrimitive>(&entry)) {
      // Only uploads with art are checked against draws; a draw over any other changes no replacement.
      if (!live_.empty() || !matched_.empty()) {
        const gpu::RecordRect drawn = gpu::drawBounds(*primitive);
        bool wrote = false;
        for (const Live &live : live_) {
          Upload &upload = uploads_[live.upload];
          if (gpu::rectsOverlap(upload.rect, drawn)) {
            upload.written.add(drawn);
            wrote = true;
          }
        }
        for (const PackArt::Landed &landed : matched_) {
          wrote = wrote || gpu::rectsOverlap(landed.shown, drawn);
        }
        if (wrote) {
          for (Upload &upload : uploads_) {
            if ((upload.matches || upload.copied) && gpu::rectsOverlap(upload.rect, drawn)) {
              upload.written.add(drawn);
            }
          }
          relink();
        }
      }
    } else if (const auto *copy = std::get_if<VramCopy>(&entry); copy != nullptr && gpu::entryWrittenRect(entry)) {
      copyWithin(*copy);
      if (!entries_.empty() || packs_.used()) {
        relink();
      }
    } else if (const std::optional<gpu::RecordRect> written = gpu::entryWrittenRect(entry)) {
      end(*written);
      if (!entries_.empty() || packs_.used()) {
        relink();
      }
    }
  }
}

std::optional<TextureReplacements::Upload> TextureReplacements::upload(std::uint64_t hash) const {
  const auto found = std::ranges::find(uploads_, hash, &Upload::hash);
  return found == uploads_.end() ? std::nullopt : std::optional(*found);
}

namespace {

// The texels a texture window leaves of 0..255 in one direction, when they are one run: `mask` and `offset` are the raw
// GP0(E2) fields. psx-spx: texcoord = (texcoord AND NOT(mask * 8)) OR ((offset AND mask) * 8).
std::optional<std::pair<int, int>> windowRun(int mask, int offset) {
  const int size = mask == 0 ? kPageTexels : (mask & -mask) * 8;
  const int first = (offset & mask) * 8;
  return kPageTexels - (mask * 8) == size || mask == 0 ? std::optional(std::pair(first, first + size)) : std::nullopt;
}

} // namespace

std::optional<TextureReplacements::Stamp>
TextureReplacements::findInPacks(const DrawPrimitive &primitive,
                                 const gpu::RecordRect &page,
                                 const gpu::RecordRect &texels,
                                 std::span<const std::uint16_t> clutPool) const {
  const int texMode = primitive.state.texMode;
  std::span<const std::uint16_t> clut;
  if (texMode < 2) {
    if (primitive.clutOffset == kNoClut) {
      return std::nullopt;
    }
    clut = clutPool.subspan(primitive.clutOffset, texMode == 0 ? 16u : 256u);
  }
  const bool repeats = primitive.state.windowMaskX != 0 || primitive.state.windowMaskY != 0;
  const std::optional<PackArt::Place> place = packs_.find(matched_,
                                                          {.page = page,
                                                           .texels = texels,
                                                           .texMode = texMode,
                                                           .blends = primitive.semiTransparent,
                                                           .repeats = repeats,
                                                           .clut = clut});
  if (!place) {
    return std::nullopt;
  }
  return Stamp{.texelX = place->texelX,
               .texelY = place->texelY,
               .atlasX = place->atlas.x0,
               .atlasY = place->atlas.y0,
               .width = place->width,
               .height = place->height,
               .scale = place->scale,
               .fromPack = true};
}

std::optional<TextureReplacements::Stamp>
TextureReplacements::find(const DrawPrimitive &primitive, std::span<const std::uint16_t> clutPool, float moment) const {
  const RecordDrawState &state = primitive.state;
  if (lost_ || (live_.empty() && matched_.empty()) || !primitive.textured || state.texMode > 2) {
    return std::nullopt;
  }
  gpu::RecordRect box = gpu::texelBox(primitive);
  const bool windowed = state.windowMaskX != 0 || state.windowMaskY != 0;
  if (windowed) {
    const auto across = windowRun(state.windowMaskX, state.windowOffsetX);
    const auto down = windowRun(state.windowMaskY, state.windowOffsetY);
    if (!across || !down) {
      return std::nullopt;
    }
    if (state.windowMaskX != 0) {
      box.x0 = across->first;
      box.x1 = across->second;
    }
    if (state.windowMaskY != 0) {
      box.y0 = down->first;
      box.y1 = down->second;
    }
  }
  if (box.x0 < 0 || box.y0 < 0 || box.x1 > kPageTexels || box.y1 > kPageTexels) {
    return std::nullopt;
  }
  const int per = texelsPerHalfword(state.texMode);
  const gpu::RecordRect page{
      state.texPageX * per, state.texPageY, state.texPageX * per + kPageTexels, state.texPageY + kPageTexels};
  const gpu::RecordRect texels{page.x0 + box.x0, page.y0 + box.y0, page.x0 + box.x1, page.y0 + box.y1};
  const gpu::RecordRect halfwords{texels.x0 / per, texels.y0, (texels.x1 + per - 1) / per, texels.y1};
  std::optional<std::uint64_t> clut;
  for (const Live &live : live_) {
    const Art &art = entries_[live.entry].art;
    const gpu::RecordRect &atlas = entries_[live.entry].atlas;
    if (windowed || atlas.x0 == atlas.x1 || art.texMode != state.texMode || texels.x0 < live.texels.x0 ||
        texels.x1 > live.texels.x1 || texels.y0 < live.texels.y0 || texels.y1 > live.texels.y1 ||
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
                 .atlasX = atlas.x0 + (phase * art.width),
                 .atlasY = atlas.y0,
                 .width = live.texels.x1 - live.texels.x0,
                 .height = live.texels.y1 - live.texels.y0,
                 .scale = art.scale,
                 .indexed = art.indexed,
                 .semiTransparent = art.semiTransparent};
  }
  return matched_.empty() ? std::nullopt : findInPacks(primitive, page, texels, clutPool);
}

bool TextureReplacements::sameKey(const Art &a, const Art &b) {
  return a.upload == b.upload && a.texMode == b.texMode && a.clut == b.clut && a.indexed == b.indexed;
}

void TextureReplacements::add(Art art) {
  if (art.scale < 1 || art.phases < 1 || art.x < 0 || art.y < 0 || art.width < art.scale || art.height < art.scale ||
      art.width % art.scale != 0 || art.height % art.scale != 0 || art.width * art.phases > space_.most().width ||
      art.height > space_.most().height ||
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

} // namespace psx::present
