#pragma once

#include "first_run_page.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

namespace psx::game {
class GameRuntime;
}

namespace psx::host {

// One title's executable and disc. What a selection means: serial plus file identity, never the label.
struct TitleIdentity {
  std::string_view displayName;
  std::string_view serial;
  std::string_view slug; // directory under the provisioning root: <root>/<slug>/[<revision>/]<serial>
  std::size_t fileSize = 0;
  std::string_view sha256;
  // PS-X EXE header cross-check.
  std::uint32_t entry = 0;
  std::uint32_t globalPointer = 0;
  std::uint32_t textAddress = 0;
  std::uint32_t textSize = 0;
  std::uint32_t stackAddress = 0;
  std::uint32_t stackOffset = 0;
  // The title's own disc-image key, read before PSXPORT_DISC; null leaves only the generic keys.
  const char *discEnvVar = nullptr;
  // The boot executable's ISO9660 path on the disc, "/"-separated: SCUS_942.28, TEKKEN3/SLUS_004.02.
  std::string_view discExecutablePath;
  // The disc a player needs, in the words that tell it from the game's other revisions; may be empty.
  std::string_view discName;
  // CRC32 of the disc's raw data track (2352-byte sectors) in hex, for the player to compare; may be empty.
  std::string_view discCrc32;
  // A later revision of the title before it in the catalog, with the same slug and serial and code of its own; empty
  // for a title's first. The revisions share the disc key, the settings and the saves, and are one title to the player.
  std::string_view revision;
  // The look of the screen that asks for the disc; null keeps setup-ui's own.
  const FirstRunPage *firstRunPage = nullptr;

  // Where the provisioned executable lives.
  std::filesystem::path defaultExecutable(const std::filesystem::path &provisioningRoot) const {
    return provisioningRoot / std::string(slug) / std::string(revision) / std::string(serial);
  }
};

// The revisions of the title at `index`, which stand next to each other in `titles`.
inline std::span<const TitleIdentity> revisionsAt(std::span<const TitleIdentity> titles, std::size_t index) {
  std::size_t first = index;
  while (first > 0 && titles[first - 1].slug == titles[index].slug) {
    --first;
  }
  std::size_t end = index + 1;
  while (end < titles.size() && titles[end].slug == titles[index].slug) {
    ++end;
  }
  return titles.subspan(first, end - first);
}

// What a multi-title product supplies. Index i is catalog entry i everywhere.
class TitleCatalog {
public:
  virtual ~TitleCatalog() = default;
  virtual std::string_view productName() const = 0; // the window title, picker heading and help name
  // Where `<slug>/<serial>` is provisioned; relative paths are from the working directory.
  virtual std::filesystem::path provisioningRoot() const = 0;
  virtual std::span<const TitleIdentity> titles() const = 0;
  // Installed before that title's Game exists.
  virtual psx::game::GameRuntime &runtime(std::size_t index) const = 0;
};

} // namespace psx::host
