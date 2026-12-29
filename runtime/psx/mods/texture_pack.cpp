#include "texture_pack.h"

#include "image_writer.h"
#include "number_text.h"
#include "path_text.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <unordered_map>
#include <utility>

namespace psx::mods {
namespace {

using present::PackImage;
using present::PackSource;

constexpr std::string_view kConfig = "config.yaml";

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), [](unsigned char letter) {
    return static_cast<char>(std::tolower(letter));
  });
  return out;
}

std::string_view lastPart(std::string_view path) {
  const std::size_t slash = path.rfind('/');
  return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

std::string_view folderOf(std::string_view path) {
  const std::size_t slash = path.rfind('/');
  return slash == std::string_view::npos ? std::string_view() : path.substr(0, slash);
}

std::vector<std::string_view> split(std::string_view text, char at) {
  std::vector<std::string_view> parts;
  for (std::size_t from = 0;;) {
    const std::size_t to = text.find(at, from);
    parts.push_back(text.substr(from, to == std::string_view::npos ? to : to - from));
    if (to == std::string_view::npos) {
      return parts;
    }
    from = to + 1;
  }
}

std::string_view trimmed(std::string_view text) {
  constexpr std::string_view kBlank = " \t\r\"'";
  const std::size_t first = text.find_first_not_of(kBlank);
  return first == std::string_view::npos ? std::string_view()
                                         : text.substr(first, text.find_last_not_of(kBlank) - first + 1);
}

std::optional<int> number(std::string_view text) {
  if (text.empty() || text.size() > 5 || !std::ranges::all_of(text, [](unsigned char digit) {
        return std::isdigit(digit) != 0;
      })) {
    return std::nullopt;
  }
  int value = 0;
  for (const char digit : text) {
    value = value * 10 + (digit - '0');
  }
  return value;
}

std::optional<std::uint64_t> hex(std::string_view text, std::size_t mostDigits) {
  return text.empty() || text.size() > mostDigits ||
                 !std::ranges::all_of(text,
                                      [](unsigned char digit) {
                                        return std::isxdigit(digit) != 0;
                                      })
             ? std::nullopt
             : config::parseUnsigned64(text, 16);
}

std::optional<std::pair<int, int>> size(std::string_view text) {
  const std::size_t by = text.find('x');
  if (by == std::string_view::npos) {
    return std::nullopt;
  }
  const std::optional<int> width = number(text.substr(0, by));
  const std::optional<int> height = number(text.substr(by + 1));
  return width && height && *width > 0 && *height > 0 ? std::optional(std::pair(*width, *height)) : std::nullopt;
}

std::optional<PackImage> duckStationImage(std::string_view id) {
  const std::vector<std::string_view> field = split(id, '-');
  if (field.size() < 7 || field[0] != "texupload") {
    return std::nullopt;
  }
  std::string_view mode = field[1];
  PackImage image{.hash = PackImage::Hash::Xxh3, .blends = mode.starts_with("ST")};
  mode.remove_prefix(*image.blends ? 2 : 0);
  constexpr std::array<std::string_view, 3> kModes{"P4", "P8", "C16"};
  const auto found = std::ranges::find(kModes, mode);
  if (found == kModes.end()) {
    return std::nullopt;
  }
  image.texMode = static_cast<int>(found - kModes.begin());
  const bool direct = *image.texMode == 2;
  const std::size_t at = direct ? 3 : 4;
  if (field.size() != (direct ? 7u : 10u)) {
    return std::nullopt;
  }
  const std::optional<std::uint64_t> texels = hex(field[2], 16);
  const std::optional<std::uint64_t> palette = direct ? std::optional<std::uint64_t>(0) : hex(field[3], 16);
  const auto upload = size(field[at]);
  const std::optional<int> x = number(field[at + 1]);
  const std::optional<int> y = number(field[at + 2]);
  const auto part = size(field[at + 3]);
  if (!texels || !palette || !upload || !x || !y || !part) {
    return std::nullopt;
  }
  if (!direct) {
    const std::optional<int> first = field[8].starts_with('P') ? number(field[8].substr(1)) : std::nullopt;
    const std::optional<int> last = number(field[9]);
    if (!first || !last || *first > *last || *last > (*image.texMode == 0 ? 15 : 255)) {
      return std::nullopt;
    }
    image.paletteFirst = *first;
    image.paletteLast = *last;
  }
  image.texels = *texels;
  image.palette = *palette;
  image.uploadWidth = upload->first;
  image.uploadHeight = upload->second;
  image.part = {*x, *y, *x + part->first, *y + part->second};
  return image;
}

std::optional<PackImage> beetleImage(std::string_view id) {
  const std::vector<std::string_view> field = split(id, '-');
  if (field.size() != 2) {
    return std::nullopt;
  }
  const std::optional<std::uint64_t> texels = hex(field[0], 8);
  const std::optional<std::uint64_t> palette = hex(field[1], 8);
  return texels && palette
             ? std::optional(PackImage{.texels = *texels, .palette = *palette, .texMode = {}, .blends = {}})
             : std::nullopt;
}

// AAAA-99999 or AAAA_999.99 anywhere in `text`.
std::string serialIn(std::string_view text) {
  for (std::size_t at = 0; at + 10 <= text.size(); ++at) {
    const bool letters = std::ranges::all_of(text.substr(at, 4), [](unsigned char letter) {
      return std::isupper(letter) != 0;
    });
    if (!letters || (text[at] != 'S' && text[at] != 'P') || (text[at + 4] != '-' && text[at + 4] != '_')) {
      continue;
    }
    std::string digits;
    for (std::size_t i = at + 5; i < text.size() && digits.size() < 5; ++i) {
      if (std::isdigit(static_cast<unsigned char>(text[i])) != 0) {
        digits += text[i];
      } else if (text[i] != '.') {
        break;
      }
    }
    if (digits.size() == 5) {
      return std::string(text.substr(at, 4)) + "-" + digits;
    }
  }
  return {};
}

} // namespace

std::string plainSerial(std::string_view serial) {
  std::string plain;
  std::ranges::copy_if(serial, std::back_inserter(plain), [](unsigned char letter) {
    return std::isalnum(letter) != 0;
  });
  return plain;
}

TexturePack::TexturePack(std::filesystem::path path) : path_(std::move(path)) {
  files_ = PackFiles::open(path_, problem_);
  if (!files_) {
    return;
  }
  const std::span<const std::string> names = files_->names();
  // A folder with replacements beside its dumps: the dumps are the game's own pictures.
  const bool sorted = std::ranges::any_of(names, [](const std::string &name) {
    return name.starts_with("replacements/") || name.find("/replacements/") != std::string::npos;
  });
  std::optional<std::size_t> config;
  for (std::size_t file = 0; file < names.size(); ++file) {
    const std::string &name = names[file];
    if (lastPart(name) == kConfig) {
      config = file;
    }
    if (!sorted || (!name.starts_with("dumps/") && name.find("/dumps/") == std::string::npos)) {
      take(name, file);
    }
  }
  if (config) {
    readAliases(*config);
  }
  serial_ = serialIn(platform::pathText(path_));
  if (serial_.empty() && !names.empty()) {
    serial_ = serialIn(names.front());
  }
  if (images_.empty()) {
    problem_ = unsupported_ != 0 ? "Its pictures are named by whole pages or screens, which cannot be used yet."
               : names.empty()   ? "It is empty."
                                 : "It holds no pictures for DuckStation or Beetle PSX HW.";
  }
}

void TexturePack::take(std::string_view name, std::size_t file) {
  const std::string_view base = lastPart(name);
  const std::size_t dot = base.rfind('.');
  if (dot == std::string_view::npos) {
    return;
  }
  const std::string ending = lower(base.substr(dot));
  if (ending != ".png" && ending != ".jpg" && ending != ".jpeg" && ending != ".webp") {
    return;
  }
  const std::string_view id = base.substr(0, dot);
  std::optional<PackImage> image = duckStationImage(id);
  Format format = Format::DuckStation;
  if (!image && ending == ".png") {
    image = beetleImage(id);
    format = Format::BeetlePsxHw;
  }
  if (!image) {
    unsupported_ += id.starts_with("texpage-") || id.starts_with("vram-write-") ? 1 : 0;
    return;
  }
  if (format_ == Format::None) {
    format_ = format;
  }
  images_.push_back(*image);
  file_.push_back(file);
}

// The lines under `Aliases:`, each `<name>: <file>`, or `<name>: |` with the file on the next line.
void TexturePack::readAliases(std::size_t config) {
  std::string error;
  const std::optional<std::vector<std::uint8_t>> bytes = files_->read(config, error);
  if (!bytes) {
    lucent::warn("textures", "{}: {}: {}", platform::pathText(path_), files_->names()[config], error);
    return;
  }
  std::unordered_map<std::string_view, std::size_t> files;
  for (std::size_t file = 0; file < files_->names().size(); ++file) {
    files.emplace(files_->names()[file], file);
  }
  const std::string folder(folderOf(files_->names()[config]));
  const auto fileAt = [&](std::string_view target) -> std::optional<std::size_t> {
    const std::string base = folder.empty() ? std::string() : folder + "/";
    for (const std::string &path : {base + "replacements/" + std::string(target), base + std::string(target)}) {
      if (const auto found = files.find(path); found != files.end()) {
        return found->second;
      }
    }
    return std::nullopt;
  };
  bool listed = false;
  std::string_view waiting;
  std::size_t missing = 0;
  for (const std::string_view line :
       split(std::string_view(reinterpret_cast<const char *>(bytes->data()), bytes->size()), '\n')) {
    const std::string_view text = trimmed(line);
    if (text.empty() || text.starts_with('#')) {
      continue;
    }
    if (line.front() != ' ' && line.front() != '\t') {
      listed = text == "Aliases:";
      waiting = {};
      continue;
    }
    if (!listed) {
      continue;
    }
    std::string_view name = waiting;
    std::string_view target = text;
    if (name.empty()) {
      const std::size_t colon = text.find(':');
      name = trimmed(text.substr(0, colon));
      target = colon == std::string_view::npos ? std::string_view() : trimmed(text.substr(colon + 1));
      if (target.empty() || target.starts_with('|') || target.starts_with('>')) {
        waiting = name;
        continue;
      }
    }
    waiting = {};
    const std::optional<PackImage> image = duckStationImage(name);
    const std::optional<std::size_t> file = fileAt(target);
    if (image && file) {
      format_ = Format::DuckStation;
      images_.push_back(*image);
      file_.push_back(*file);
    } else {
      ++missing;
    }
  }
  if (missing != 0) {
    lucent::warn("textures", "{}: {} alias(es) name no known texture or no file", platform::pathText(path_), missing);
  }
}

std::string TexturePack::name() const {
  std::filesystem::path at = path_;
  if (!at.has_filename()) {
    at = at.parent_path();
  }
  if (const std::string own = lower(platform::pathText(at.filename())); own == "replacements" || own == "dumps") {
    at = at.parent_path();
  }
  return platform::pathText(at.filename());
}

std::optional<present::PackPixels> TexturePack::read(std::size_t image) const {
  const std::string &name = files_->names()[file_[image]];
  std::string error;
  const std::optional<std::vector<std::uint8_t>> bytes = files_->read(file_[image], error);
  std::optional<debug::RgbaImage> picture = bytes ? debug::decodeImageRgba(*bytes, error) : std::nullopt;
  if (!picture) {
    lucent::warn("textures", "{}: {}: {}", platform::pathText(path_), name, error);
    return std::nullopt;
  }
  // Both emulators save a texel that blends with an alpha between nothing and solid. An image for draws that do not
  // blend says nothing of it.
  const bool saysBlend = images_[image].blends.value_or(true);
  constexpr std::uint8_t kNearlySolid = 250;
  for (std::size_t at = 3; at < picture->rgba.size(); at += 4) {
    std::uint8_t &alpha = picture->rgba[at];
    if (saysBlend) {
      alpha = alpha == 0 ? PackSource::kClear : alpha >= kNearlySolid ? PackSource::kSolid : PackSource::kBlends;
    } else {
      alpha = alpha < 128 ? PackSource::kClear : PackSource::kAsGuest;
    }
  }
  return present::PackPixels{picture->width, picture->height, std::move(picture->rgba)};
}

TexturePacks::TexturePacks(std::vector<TexturePack> packs) : packs_(std::move(packs)) {
  for (const TexturePack &pack : packs_) {
    images_.insert(images_.end(), pack.images().begin(), pack.images().end());
  }
}

std::optional<present::PackPixels> TexturePacks::read(std::size_t image) const {
  for (const TexturePack &pack : packs_) {
    if (image < pack.images().size()) {
      return pack.read(image);
    }
    image -= pack.images().size();
  }
  return std::nullopt;
}

} // namespace psx::mods
