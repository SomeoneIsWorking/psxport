// hd_textures.h — HdTextures: the texture packs the player chose, and what the menu says about them (plan 0319).
//
// The packs are used where they lie. `<user data>/hd-textures/packs.txt` lists the chosen ones, one path a line, the
// first one winning; a pack put into that folder itself is found too, after them. Mods::visualPacks turns them on.
#pragma once

#include "texture_pack.h"

#include <cstdint>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class Game;
namespace setup_ui {
class SystemDialog;
}

namespace psx::mods {

class HdTextures {
public:
  explicit HdTextures(Game &game);
  ~HdTextures();

  // Follows the setting, a finished search and an answered file window: at commit, and while the menu is open.
  void sync();
  // A frame of the game was sealed.
  void frame() {
    ++frames_;
  }
  // The mods' own pictures, whatever the setting: they win over the chosen packs, the first one's first.
  void useMods(std::vector<std::filesystem::path> mods);
  // Puts the pack at `path` first and turns the packs on.
  void add(const std::filesystem::path &path);
  // Forgets the chosen packs; those in the folder stay.
  void forgetChosen();
  [[nodiscard]] bool anyChosen() const {
    return !chosen_.empty();
  }
  // Asks for a pack in the system's own window.
  void ask(bool folder);
  void openFolder();

  // The setting's value: Off, On, or that there is nothing to turn on.
  [[nodiscard]] std::string value() const;
  // What was found, one line each.
  [[nodiscard]] std::vector<std::string> lines() const;

private:
  void search();
  void save() const;
  [[nodiscard]] std::optional<std::filesystem::path> folder() const;
  void describe(const TexturePack &pack, std::vector<std::string> &out) const;

  Game &game_;
  bool listed_ = false; // chosen_ was read from its file
  bool on_ = false;
  std::vector<std::filesystem::path> mods_;
  std::vector<std::filesystem::path> chosen_;
  std::shared_ptr<const TexturePacks> packs_;
  std::future<std::shared_ptr<const TexturePacks>> searching_;
  bool again_ = false;       // a pack came while a search ran
  std::uint64_t frames_ = 0; // since the packs came into use
  std::unique_ptr<setup_ui::SystemDialog> asked_;
  std::string trouble_; // why the last request did nothing
};

} // namespace psx::mods
