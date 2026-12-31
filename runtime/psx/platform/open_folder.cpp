#include "open_folder.h"

#include "path_text.h"

#include <SDL3/SDL_misc.h>
#include <lucent/log.h>

#include <cctype>
#include <string>
#include <string_view>

namespace psx::platform {

bool openFolder(const std::filesystem::path &folder) {
  std::string url = "file://";
  const std::string path = pathText(folder);
  if (!path.starts_with('/')) {
    url += '/';
  }
  for (const unsigned char letter : path) {
    if (std::isalnum(letter) != 0 ||
        std::string_view("/:-_.~").find(static_cast<char>(letter)) != std::string_view::npos) {
      url += static_cast<char>(letter);
    } else {
      url += lucent::format("%{:02X}", static_cast<unsigned>(letter));
    }
  }
  return SDL_OpenURL(url.c_str());
}

} // namespace psx::platform
