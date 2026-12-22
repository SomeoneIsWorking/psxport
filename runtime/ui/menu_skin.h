// menu_skin.h — psx::ui::MenuSkin: a title's own overlay menu (plan 0237): its document, styles, fonts and pictures,
// built into the product by psxport_add_menu_skin() (cmake/menu_skin.cmake).
//
// The document decides layout and grouping; what a row does stays the framework's (menu_document.h says which rows,
// pages and hosts a document may author). MenuDocument reports a setting or action the document leaves out.
#pragma once

#include <cstddef>
#include <span>
#include <string_view>

namespace psx::ui {

struct EmbeddedFile {
  std::string_view name; // relative to the skin's folder, '/' between folders
  std::span<const std::byte> bytes;
};

struct MenuSkin {
  std::string_view name; // unique in the process; the skin's files are read as embed/<name>/<file>
  std::span<const EmbeddedFile> files;
};

// The document every skin holds. Its other files are found through it, except the fonts, which are every .ttf and .otf.
inline constexpr std::string_view kSkinDocument = "menu.rml";

} // namespace psx::ui
