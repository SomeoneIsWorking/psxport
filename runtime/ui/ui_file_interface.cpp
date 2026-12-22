#include "ui_file_interface.h"

#include <lucent/log.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>

namespace psx::ui {
namespace {

constexpr std::string_view kEmbedRoot = "embed/";
constexpr std::string_view kFrameworkMount = "framework";

struct CloseFile {
  void operator()(std::FILE *file) const {
    std::fclose(file);
  }
};

} // namespace

struct UiFileInterface::OpenFile {
  std::unique_ptr<std::FILE, CloseFile> disk; // null for an embedded file
  std::span<const std::byte> bytes;
  std::size_t at = 0;
};

UiFileInterface::UiFileInterface() {
  framework_.open();
}

bool UiFileInterface::mount(const MenuSkin &skin) {
  if (std::ranges::find(skins_, &skin) != skins_.end()) {
    return false;
  }
  if (skin.name == kFrameworkMount || std::ranges::any_of(skins_, [&skin](const MenuSkin *held) {
        return held->name == skin.name;
      })) {
    lucent::error("rmlui", "two menu skins are named {}; the second one's files are not reachable", skin.name);
  }
  skins_.push_back(&skin);
  return true;
}

std::string UiFileInterface::pathOf(const MenuSkin &skin, std::string_view file) {
  return std::string(kEmbedRoot) + std::string(skin.name) + "/" + std::string(file);
}

std::optional<std::span<const std::byte>> UiFileInterface::embedded(std::string_view path) const {
  const std::size_t slash = path.find('/');
  if (slash == std::string_view::npos) {
    return std::nullopt;
  }
  for (const MenuSkin *skin : skins_) {
    if (skin->name != path.substr(0, slash)) {
      continue;
    }
    for (const EmbeddedFile &file : skin->files) {
      if (file.name == path.substr(slash + 1)) {
        return file.bytes;
      }
    }
  }
  return std::nullopt;
}

Rml::FileHandle UiFileInterface::Open(const Rml::String &path) {
  auto file = std::make_unique<OpenFile>();
  std::string disk = path;
  if (std::string_view inside = path; inside.starts_with(kEmbedRoot)) {
    inside.remove_prefix(kEmbedRoot.size());
    if (inside.starts_with(kFrameworkMount) && inside.substr(kFrameworkMount.size()).starts_with('/')) {
      disk = framework_.resolve(std::string(inside.substr(kFrameworkMount.size() + 1)).c_str());
    } else {
      const std::optional<std::span<const std::byte>> bytes = embedded(inside);
      if (!bytes) {
        lucent::error("rmlui", "no menu skin holds {}", path);
        return {};
      }
      file->bytes = *bytes;
      return reinterpret_cast<Rml::FileHandle>(file.release());
    }
  }
  file->disk.reset(std::fopen(disk.c_str(), "rb"));
  return file->disk ? reinterpret_cast<Rml::FileHandle>(file.release()) : Rml::FileHandle{};
}

void UiFileInterface::Close(Rml::FileHandle handle) {
  delete reinterpret_cast<OpenFile *>(handle);
}

std::size_t UiFileInterface::Read(void *buffer, std::size_t size, Rml::FileHandle handle) {
  OpenFile &file = *reinterpret_cast<OpenFile *>(handle);
  if (file.disk) {
    return std::fread(buffer, 1, size, file.disk.get());
  }
  const std::size_t count = std::min(size, file.bytes.size() - file.at);
  std::memcpy(buffer, file.bytes.data() + file.at, count);
  file.at += count;
  return count;
}

bool UiFileInterface::Seek(Rml::FileHandle handle, long offset, int origin) {
  OpenFile &file = *reinterpret_cast<OpenFile *>(handle);
  if (file.disk) {
    return std::fseek(file.disk.get(), offset, origin) == 0;
  }
  const long base = origin == SEEK_CUR   ? static_cast<long>(file.at)
                    : origin == SEEK_END ? static_cast<long>(file.bytes.size())
                                         : 0L;
  if (base + offset < 0 || base + offset > static_cast<long>(file.bytes.size())) {
    return false;
  }
  file.at = static_cast<std::size_t>(base + offset);
  return true;
}

std::size_t UiFileInterface::Tell(Rml::FileHandle handle) {
  const OpenFile &file = *reinterpret_cast<OpenFile *>(handle);
  return file.disk ? static_cast<std::size_t>(std::ftell(file.disk.get())) : file.at;
}

} // namespace psx::ui
