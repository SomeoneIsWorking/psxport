// texture_pack.h — TexturePack: a pack of texture images made for an emulator, as present::PackArt uses it (plan 0319).
//
// DuckStation (its wiki, "Texture Replacement"; the hashes found from its dumps of testprog/guest/textures.c):
//   texupload-<mode>-<texels>-<palette>-<WxH>-<x>-<y>-<wxh>-P<first>-<last>.png
// mode P4, P8 or C16, with ST before it for draws that blend; the XXH3 of the upload's whole pixels and of the
// palette's entries <first> to <last>, in hex; the upload's size in halfwords; the part shown, in texels. C16 has no
// palette fields. `config.yaml` beside `replacements` may name one image for several of them (Aliases). Beetle PSX HW:
// <texels>-<palette>.png, the CRC-32 of the upload's whole pixels and of the whole palette, 0 for a direct upload; the
// mode shows in the image's size.
#pragma once

#include "pack_art.h"
#include "pack_files.h"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace psx::mods {

class TexturePack {
public:
  enum class Format : std::uint8_t { None, DuckStation, BeetlePsxHw };
  // Lists the pack at `path`. A pack that cannot be read, or holds nothing known, has no images and says why.
  explicit TexturePack(std::filesystem::path path);

  [[nodiscard]] const std::filesystem::path &path() const {
    return path_;
  }
  // Its file name, or the folder above one with a name every pack uses.
  [[nodiscard]] std::string name() const;
  [[nodiscard]] Format format() const {
    return format_;
  }
  [[nodiscard]] std::span<const present::PackImage> images() const {
    return images_;
  }
  // Files named for a way of matching that is not supported: page textures and whole pictures.
  [[nodiscard]] std::size_t unsupported() const {
    return unsupported_;
  }
  // The game its folders name, such as SLUS-01040; empty when they name none.
  [[nodiscard]] const std::string &serial() const {
    return serial_;
  }
  // Why it holds nothing, in the player's words; empty when it holds images.
  [[nodiscard]] const std::string &problem() const {
    return problem_;
  }
  [[nodiscard]] std::optional<present::PackPixels> read(std::size_t image) const;

private:
  void take(std::string_view name, std::size_t file);
  void readAliases(std::size_t config);

  std::filesystem::path path_;
  std::shared_ptr<const PackFiles> files_;
  Format format_ = Format::None;
  std::vector<present::PackImage> images_;
  std::vector<std::size_t> file_; // the file of each image
  std::size_t unsupported_ = 0;
  std::string serial_;
  std::string problem_;
};

// The letters and digits of a serial, so SLUS_010.40 and SLUS-01040 are one.
std::string plainSerial(std::string_view serial);

// Several packs as one source, the first one's images first.
class TexturePacks final : public present::PackSource {
public:
  explicit TexturePacks(std::vector<TexturePack> packs);
  [[nodiscard]] std::span<const TexturePack> packs() const {
    return packs_;
  }
  [[nodiscard]] std::span<const present::PackImage> images() const override {
    return images_;
  }
  [[nodiscard]] std::optional<present::PackPixels> read(std::size_t image) const override;

private:
  std::vector<TexturePack> packs_;
  std::vector<present::PackImage> images_;
};

} // namespace psx::mods
