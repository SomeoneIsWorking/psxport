// open_folder.h — a folder shown in the system's file manager.
#pragma once

#include <filesystem>

namespace psx::platform {

// False when the system did not open it.
bool openFolder(const std::filesystem::path &folder);

} // namespace psx::platform
