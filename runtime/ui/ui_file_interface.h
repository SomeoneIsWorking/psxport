// ui_file_interface.h — psx::ui::UiFileInterface: every file RmlUi asks for, from a mounted menu skin or from disk.
//
//   embed/<skin>/<file>       the skin's own file (MenuSkin)
//   embed/framework/<file>    the framework's assets/rml/<file>, reached from a skin's document as ../framework/<file>
//   anything else             a path on disk
#pragma once

#include "menu_skin.h"
#include "ui_assets.h"

#include <RmlUi/Core/FileInterface.h>

#include <optional>
#include <string>
#include <vector>

namespace psx::ui {

class UiFileInterface final : public Rml::FileInterface {
public:
  UiFileInterface();

  // `skin` outlives RmlUi. Mounting it again changes nothing; false when it is mounted already.
  bool mount(const MenuSkin &skin);
  static std::string pathOf(const MenuSkin &skin, std::string_view file);

  Rml::FileHandle Open(const Rml::String &path) override;
  void Close(Rml::FileHandle file) override;
  std::size_t Read(void *buffer, std::size_t size, Rml::FileHandle file) override;
  bool Seek(Rml::FileHandle file, long offset, int origin) override;
  std::size_t Tell(Rml::FileHandle file) override;

private:
  struct OpenFile;

  std::optional<std::span<const std::byte>> embedded(std::string_view path) const;

  AssetSet framework_;
  std::vector<const MenuSkin *> skins_;
};

} // namespace psx::ui
