// pack_files.h — PackFiles: the files of a texture pack, read where they lie: a folder's or a .zip's (plan 0319).
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace psx::mods {

class PackFiles {
public:
  virtual ~PackFiles() = default;
  // Lists `pack`; null with `error` in the player's words when it is neither a folder nor a .zip that can be read.
  static std::shared_ptr<const PackFiles> open(const std::filesystem::path &pack, std::string &error);
  // Every file's path in the pack, "/"-separated.
  [[nodiscard]] std::span<const std::string> names() const {
    return names_;
  }
  // The whole file; from any thread.
  [[nodiscard]] virtual std::optional<std::vector<std::uint8_t>> read(std::size_t file, std::string &error) const = 0;

protected:
  std::vector<std::string> names_;
};

} // namespace psx::mods
