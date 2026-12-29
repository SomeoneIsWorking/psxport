#include "texture_verbs.h"

#include "core.h"
#include "game.h"
#include "gpu_device.h"
#include "image_writer.h"
#include "number_text.h"
#include "render_state.h"
#include "texture_replacements.h"
#include "vram_pixel.h"

#include <SDL3/SDL_events.h>
#include <lucent/log.h>

#include <optional>
#include <string>
#include <vector>

namespace psx::debug {
namespace {

using present::TextureReplacements;

std::optional<int> texModeOf(std::string_view bits) {
  if (bits == "4") {
    return 0;
  }
  if (bits == "8") {
    return 1;
  }
  if (bits == "15") {
    return 2;
  }
  return std::nullopt;
}

// The CLUT named at words `at` and `at + 1`, none when they are absent.
std::optional<gpu::VramPoint> clutAt(const CommandArgs &args, std::size_t at) {
  const std::optional<std::uint32_t> x = args.number(at);
  const std::optional<std::uint32_t> y = args.number(at + 1);
  if (!x || !y) {
    return std::nullopt;
  }
  return gpu::VramPoint{static_cast<int>(*x), static_cast<int>(*y)};
}

std::vector<std::uint16_t> clutEntries(std::span<const std::uint16_t> vram, gpu::VramPoint clut, int texMode) {
  std::vector<std::uint16_t> entries(gpu::clutEntryCount(static_cast<gpu::TexDepth>(texMode)));
  for (std::size_t i = 0; i < entries.size(); ++i) {
    entries[i] = gpu::vramHalfWord(vram, {clut.x + static_cast<int>(i), clut.y});
  }
  return entries;
}

void list(const DebugCommands::Call &call) {
  const TextureReplacements &replacements = call.core.game->textureReplacements;
  call.reply(lucent::format("{} live upload(s)", replacements.uploads().size()));
  for (const TextureReplacements::Upload &upload : replacements.uploads()) {
    std::string written;
    for (const gpu::RecordRect &part : upload.written.rects()) {
      written += lucent::format(" ({},{})-({},{})", part.x0, part.y0, part.x1, part.y1);
    }
    call.reply(lucent::format("{:016X} ({},{} {}x{}){}{}",
                              upload.hash,
                              upload.rect.x0,
                              upload.rect.y0,
                              upload.rect.x1 - upload.rect.x0,
                              upload.rect.y1 - upload.rect.y0,
                              written.empty() ? "" : " written since:",
                              written));
  }
}

void exportUpload(const DebugCommands::Call &call, const TextureReplacements::Upload &upload, int texMode) {
  const bool indexed = call.args.word(5) == "indexed";
  const std::optional<gpu::VramPoint> clut = clutAt(call.args, 5);
  if (texMode < 2 && !clut && !indexed) {
    call.reply("tex export: an indexed mode needs clutX clutY, or indexed");
    return;
  }
  if (texMode == 2 && indexed) {
    call.reply("tex export: 15-bit texels have no CLUT index");
    return;
  }
  const std::span<const std::uint16_t> vram = call.core.gpuDevice().vram().all();
  const int per = TextureReplacements::texelsPerHalfword(texMode);
  const int width = (upload.rect.x1 - upload.rect.x0) * per;
  const int height = upload.rect.y1 - upload.rect.y0;
  const gpu::TexPage page{upload.rect.x0, upload.rect.y0, 0, static_cast<gpu::TexDepth>(texMode)};
  std::vector<std::uint8_t> rgba(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);
  for (int v = 0; v < height; ++v) {
    for (int u = 0; u < width; ++u) {
      std::uint8_t *out = rgba.data() + (static_cast<std::size_t>(v) * width + u) * 4u;
      if (indexed) {
        const auto index = static_cast<std::uint8_t>(gpu::fetchIndex(
            [vram](gpu::VramPoint at) {
              return gpu::vramHalfWord(vram, at);
            },
            page,
            u,
            v));
        out[0] = index;
        out[1] = index;
        out[2] = index;
        out[3] = 255;
        continue;
      }
      const std::uint16_t texel = gpu::sampleTexel(vram, page, clut.value_or(gpu::VramPoint{}), u, v);
      const gpu::VramPixel pixel = gpu::decodeVramPixel(texel);
      out[0] = static_cast<std::uint8_t>(gpu::scale5to8(pixel.red));
      out[1] = static_cast<std::uint8_t>(gpu::scale5to8(pixel.green));
      out[2] = static_cast<std::uint8_t>(gpu::scale5to8(pixel.blue));
      out[3] = texel == 0 ? 0 : 255;
    }
  }
  const std::string path = call.args.text(4);
  call.reply(writeImageRgba(path.c_str(), rgba, width, height)
                 ? lucent::format("tex export {:016X} -> {} ({}x{} texels)", upload.hash, path, width, height)
                 : lucent::format("tex export: cannot write {}", path));
}

void importArt(const DebugCommands::Call &call, const TextureReplacements::Upload &upload, int texMode) {
  const std::optional<std::uint32_t> scale = call.args.number(4);
  if (!scale || *scale == 0) {
    call.reply("tex import: scale must be a positive number");
    return;
  }
  const std::string path = call.args.text(5);
  std::optional<RgbaImage> image = readImageRgba(path.c_str());
  if (!image) {
    call.reply(lucent::format("tex import: cannot read {}", path));
    return;
  }
  const int per = TextureReplacements::texelsPerHalfword(texMode);
  const int width = (upload.rect.x1 - upload.rect.x0) * per * static_cast<int>(*scale);
  const int height = (upload.rect.y1 - upload.rect.y0) * static_cast<int>(*scale);
  if (image->width != width || image->height != height) {
    call.reply(lucent::format("tex import: {} is {}x{}; this upload at scale {} needs {}x{}",
                              path,
                              image->width,
                              image->height,
                              *scale,
                              width,
                              height));
    return;
  }
  const bool indexed = call.args.word(6) == "indexed";
  if (texMode == 2 && indexed) {
    call.reply("tex import: 15-bit texels have no CLUT index");
    return;
  }
  std::optional<std::uint64_t> clut;
  if (const std::optional<gpu::VramPoint> at = clutAt(call.args, 6); at && texMode < 2) {
    clut = TextureReplacements::clutHash(clutEntries(call.core.gpuDevice().vram().all(), *at, texMode));
  }
  // The planner reads the replacements on the render thread.
  call.core.game->render().settle();
  call.core.game->textureReplacements.add({.upload = upload.hash,
                                           .texMode = texMode,
                                           .clut = clut,
                                           .indexed = indexed,
                                           .scale = static_cast<int>(*scale),
                                           .width = width,
                                           .height = height,
                                           .rgba = std::move(image->rgba)});
  call.reply(lucent::format("tex import {:016X} <- {} (x{}{})",
                            upload.hash,
                            path,
                            *scale,
                            indexed ? ", indexed"
                            : clut  ? ", one CLUT"
                                    : ""));
}

} // namespace

void TextureVerbs::run(const DebugCommands::Call &call) {
  const std::string_view what = call.args.word(1);
  if (what == "packs") {
    call.reply(lucent::format("HD textures: {}", call.core.game->hdTextures.value()));
    for (const std::string &line : call.core.game->hdTextures.lines()) {
      call.reply(line);
    }
    return;
  }
  if (what == "drop") {
    static std::string dropped; // SDL reads it when the event is taken
    dropped = call.args.rest(2);
    SDL_Event event = {};
    event.type = SDL_EVENT_DROP_FILE;
    event.drop.data = dropped.c_str();
    SDL_PushEvent(&event);
    call.reply(lucent::format("dropped {} on the window", dropped));
    return;
  }
  if (what == "list") {
    list(call);
    return;
  }
  const std::optional<std::uint64_t> hash = config::parseUnsigned64(call.args.word(2), 16);
  const std::optional<int> texMode = texModeOf(call.args.word(3));
  if ((what != "export" && what != "import") || !hash || !texMode) {
    call.reply(lucent::format("usage: {}", kUsage));
    return;
  }
  const std::optional<TextureReplacements::Upload> upload = call.core.game->textureReplacements.upload(*hash);
  if (!upload) {
    call.reply(lucent::format("tex {}: no live upload {:016X} (tex list)", what, *hash));
    return;
  }
  if (what == "export") {
    exportUpload(call, *upload, *texMode);
  } else {
    importArt(call, *upload, *texMode);
  }
}

} // namespace psx::debug
