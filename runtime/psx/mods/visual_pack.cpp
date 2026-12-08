#include "visual_pack.h"

#include "fs_util.h"
#include "image_writer.h"
#include "number_text.h"

#include <lucent/json.h>
#include <lucent/log.h>

#include <algorithm>
#include <system_error>

namespace psx::mods {
namespace {

std::optional<int> texModeOfBits(std::int64_t bits) {
  switch (bits) {
  case 4:
    return 0;
  case 8:
    return 1;
  case 15:
    return 2;
  default:
    return std::nullopt;
  }
}

std::optional<std::uint64_t> hashAt(const lucent::json::Value &entry, std::string_view key) {
  const lucent::json::Value *value = entry.find(key);
  return value != nullptr && value->string() != nullptr ? config::parseUnsigned64(*value->string(), 16) : std::nullopt;
}

std::optional<std::string> textAt(const lucent::json::Value &entry, std::string_view key) {
  const lucent::json::Value *value = entry.find(key);
  return value != nullptr && value->string() != nullptr ? std::optional<std::string>(*value->string()) : std::nullopt;
}

const lucent::json::Array *arrayAt(const lucent::json::Value &root, std::string_view key) {
  const lucent::json::Value *value = root.find(key);
  return value != nullptr ? value->array() : nullptr;
}

} // namespace

void VisualPack::sync(bool enabled,
                      const std::optional<std::filesystem::path> &userData,
                      present::TextureReplacements &art) {
  if (enabled == enabled_) {
    return;
  }
  enabled_ = enabled;
  for (const present::TextureReplacements::Art &key : art_) {
    art.remove(key);
  }
  art_.clear();
  models_.erase(std::remove_if(models_.begin(),
                               models_.end(),
                               [](const Model &model) {
                                 return !model.imported;
                               }),
                models_.end());
  ++generation_;
  if (enabled && userData) {
    load(*userData / "mods", art);
  }
}

void VisualPack::load(const std::filesystem::path &mods, present::TextureReplacements &art) {
  std::error_code error;
  std::vector<std::filesystem::path> packs;
  for (const std::filesystem::directory_entry &entry : std::filesystem::directory_iterator(mods, error)) {
    if (entry.is_directory(error) && Fs::exists((entry.path() / "pack.json").string())) {
      packs.push_back(entry.path());
    }
  }
  // Packs load in name order; a later pack's art or model for the same key wins.
  std::sort(packs.begin(), packs.end());
  for (const std::filesystem::path &pack : packs) {
    loadPack(pack, art);
  }
  lucent::info("mods", "visual packs: {} from {}, {} art, {} models", packs.size(), mods.string(), art_.size(),
               models_.size());
}

void VisualPack::loadPack(const std::filesystem::path &pack, present::TextureReplacements &art) {
  std::string error;
  const std::optional<std::vector<std::uint8_t>> text = Fs::readFile((pack / "pack.json").string(), error);
  std::optional<lucent::json::Value> root;
  if (text) {
    root = lucent::json::parse(std::string_view(reinterpret_cast<const char *>(text->data()), text->size()), error);
  }
  if (!root) {
    lucent::warn("mods", "visual pack {}: pack.json: {}", pack.string(), error);
    return;
  }
  if (const lucent::json::Array *textures = arrayAt(*root, "textures")) {
    for (const lucent::json::Value &entry : *textures) {
      const std::optional<std::uint64_t> upload = hashAt(entry, "upload");
      const lucent::json::Value *bits = entry.find("bits");
      const lucent::json::Value *scale = entry.find("scale");
      const lucent::json::Value *indexed = entry.find("indexed");
      const std::optional<std::string> file = textAt(entry, "file");
      const std::optional<int> texMode = bits != nullptr && bits->integer() ? texModeOfBits(*bits->integer()) : std::nullopt;
      const bool isIndexed = indexed != nullptr && indexed->boolean() != nullptr && *indexed->boolean();
      if (!upload || !texMode || scale == nullptr || !scale->integer() || *scale->integer() <= 0 || !file ||
          (isIndexed && *texMode == 2)) {
        lucent::warn("mods", "visual pack {}: a texture entry needs upload, bits, scale and file", pack.string());
        continue;
      }
      std::optional<debug::RgbaImage> image = debug::readImageRgba((pack / *file).string().c_str());
      if (!image) {
        lucent::warn("mods", "visual pack {}: cannot read {}", pack.string(), *file);
        continue;
      }
      present::TextureReplacements::Art piece{.upload = *upload,
                                              .texMode = *texMode,
                                              .clut = std::nullopt,
                                              .indexed = isIndexed,
                                              .scale = static_cast<int>(*scale->integer()),
                                              .width = image->width,
                                              .height = image->height,
                                              .rgba = std::move(image->rgba)};
      present::TextureReplacements::Art key = piece;
      key.rgba.clear();
      art.add(std::move(piece));
      art_.push_back(std::move(key));
    }
  }
  if (const lucent::json::Array *models = arrayAt(*root, "models")) {
    for (const lucent::json::Value &entry : *models) {
      const std::optional<std::string> slot = textAt(entry, "slot");
      const std::optional<std::uint64_t> source = hashAt(entry, "source");
      const std::optional<std::string> file = textAt(entry, "file");
      if (!slot || !source || !file) {
        lucent::warn("mods", "visual pack {}: a model entry needs slot, source and file", pack.string());
        continue;
      }
      const std::optional<std::vector<std::uint8_t>> bytes = Fs::readFile((pack / *file).string(), error);
      std::optional<ModelMesh> mesh = bytes ? readGlb(*bytes, error) : std::nullopt;
      if (!mesh) {
        lucent::warn("mods", "visual pack {}: {}: {}", pack.string(), *file, error);
        continue;
      }
      models_.erase(std::remove_if(models_.begin(),
                                   models_.end(),
                                   [&](const Model &model) {
                                     return model.slot == *slot && model.source == *source;
                                   }),
                    models_.end());
      models_.push_back({*slot, *source, std::move(*mesh), false});
    }
  }
}

const ModelMesh *VisualPack::model(std::string_view slot, std::uint64_t source) const {
  for (const Model &model : models_) {
    if (model.slot == slot && model.source == source) {
      return &model.mesh;
    }
  }
  return nullptr;
}

void VisualPack::importModel(std::string slot, std::uint64_t source, ModelMesh mesh) {
  models_.erase(std::remove_if(models_.begin(),
                               models_.end(),
                               [&](const Model &model) {
                                 return model.slot == slot && model.source == source;
                               }),
                models_.end());
  models_.push_back({std::move(slot), source, std::move(mesh), true});
  ++generation_;
}

} // namespace psx::mods
