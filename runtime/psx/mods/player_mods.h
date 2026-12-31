// player_mods.h — PlayerMods: the mods in the player's mods folder and what the ones that are on change (plan 0329).
//
// `<user data>/mods` holds them, each a folder or a .zip with a mod.json; `mods.txt` there keeps their order, the
// first one winning, and which are off. Pictures, the port's texts, letters and values change while the game runs. A
// mod that changes files of the disc is on or off whole from the start of a session: what it changed is in the machine.
#pragma once

#include "changed_code.h"
#include "disc_edits.h"
#include "outline_text.h"
#include "player_mod.h"

#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class Game;
namespace setup_ui {
class SystemDialog;
}

namespace psx::mods {

class PlayerMods {
public:
  // The menu lists this many.
  static constexpr std::size_t kShown = 24;

  struct Entry {
    std::shared_ptr<const PlayerMod> mod;
    bool on = false;
    bool applied = false;    // its disc changes are in this session
    std::uint32_t stamp = 0; // of those changes
    bool renewed = false;    // another copy of it was put in the folder since
    std::string problem;     // why it is not used though it is on
    std::vector<std::string> notes;

    // Its pictures, texts, letters and values count now.
    [[nodiscard]] bool counts() const {
      return problem.empty() && (mod->changesDisc() ? applied : on);
    }
    // It is on or off only from the next start of the game.
    [[nodiscard]] bool waits() const {
      return mod->changesDisc() && problem.empty() && (on != applied || (renewed && on));
    }
  };

  explicit PlayerMods(Game &game);
  ~PlayerMods();
  PlayerMods(const PlayerMods &) = delete;
  PlayerMods &operator=(const PlayerMods &) = delete;

  // Reads the folder and lays the disc changes of the mods that are on over the disc: once a session, after its disc
  // is open and before its executable is read.
  void start();
  // Follows an answered file window; while the menu is open.
  void sync();

  [[nodiscard]] std::span<const Entry> entries() const {
    return entries_;
  }
  void flip(std::size_t entry);
  // The next mod of the list wins over the others, as `dir` counts.
  void putFirst(int dir);
  // Any mod waits for a start of the game.
  [[nodiscard]] bool waits() const;
  // Copies the .zip or folder at `path` into the mods folder and turns it on.
  void add(const std::filesystem::path &path);
  void ask();
  void openFolder();
  // Why the last request did nothing, for the player; empty when it did.
  [[nodiscard]] const std::string &trouble() const {
    return trouble_;
  }

  // The port's own text `original` as the mods have it, in the game font's bytes.
  [[nodiscard]] std::string_view text(std::string_view original) const;
  // The value `name` a title lets mods set, within its range; `usual` when none sets it.
  [[nodiscard]] double value(std::string_view name, double usual, double least, double most) const;
  // A title's fonts as the mods have them, until the next call.
  [[nodiscard]] std::span<const present::OutlineFont> fonts(std::span<const present::OutlineFont> title) const;

  // Puts the mods' changes into `bytes`, the file `path` as the player's disc has it.
  void editFile(std::string_view path, std::vector<std::uint8_t> &bytes);
  // The file `path` with its bytes from `fileAt` at guest address `base`, for the natives a title leaves out.
  [[nodiscard]] ChangedCode changedCode(std::string_view path, std::uint32_t fileAt, std::uint32_t base);

  // Where the player's mods lie.
  [[nodiscard]] std::optional<std::filesystem::path> folder() const;
  [[nodiscard]] bool hasVoices() const;
  // The .wav a mod has for the clip `name` (VoiceClips).
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> voice(std::string_view name) const;

  // The mods whose disc changes are in this session, one a line: what a saved state was made with.
  [[nodiscard]] std::string inMachine() const;
  // The mods that count, for a bug report; empty for none.
  [[nodiscard]] std::string described() const;

private:
  void list();
  void layOver();
  void save() const;
  // The mods that count changed: the pictures follow.
  void changed();

  Game &game_;
  std::vector<Entry> entries_;
  std::shared_ptr<DiscEdits> edits_;
  std::unique_ptr<setup_ui::SystemDialog> asked_;
  std::string trouble_;

  struct Fonts {
    std::vector<present::OutlineFont> fonts;
    std::vector<std::vector<present::OutlineGlyph>> glyphs;
    std::deque<std::u32string> words;
    std::deque<std::string> faces;
  };
  mutable std::unique_ptr<Fonts> fonts_; // what fonts() last answered
};

} // namespace psx::mods
