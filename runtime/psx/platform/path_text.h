// path_text.h — a path as UTF-8 text with "/" between its parts, and back, the same on every system.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace psx::platform {

inline std::string pathText(const std::filesystem::path &path) {
  const std::u8string text = path.generic_u8string();
  return {text.begin(), text.end()};
}

inline std::filesystem::path pathOf(std::string_view text) {
  return {std::u8string(text.begin(), text.end())};
}

} // namespace psx::platform
