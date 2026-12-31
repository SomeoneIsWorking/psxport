// player_mod.h — PlayerMod: one mod as its author made it, a folder or a .zip with a mod.json (plan 0329,
// docs/making-mods.md).
//
//   mod.json       {"name", "version", "authors", "credits", "about", "game", "needs", "values"}
//   texts.json     {"port": {"<the port's text>": "<new>"}, "game": {"<file on the disc>": {"<its text>": "<new>"}}}
//   letters.json   {"font": "<file>" or "disc", "words": "<file>", "cells": {"<the game's letter>": "<new letter>"}}
//   disc/<file on the disc>.edit   what `--make-mod` found changed in it (FileEdits)
//   voices/<the clip's name>....wav   a sound in place of a clip streamed from the disc (VoiceClips)
//   any picture named as texture packs name them (TexturePack)
//
// A mod comes from a stranger: it holds data only, nothing in it is run, and every size and place in it is checked.
#pragma once

#include "disc_edits.h"
#include "pack_files.h"

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace psx::mods {

class PlayerMod {
public:
  // A cell of a bitmap font by the letter it shows, and the letter a mod shows there.
  using Cells = std::vector<std::pair<char32_t, char32_t>>;
  struct Letters {
    bool disc = false; // the disc's own pictures of the letters, not outlines of the port's
    std::string font;  // a name OutlineText knows (addFace); empty for the title's
    std::string words; // of lettering such as a title menu's
    Cells cells;
  };
  using Texts = std::vector<std::pair<std::string, std::string>>; // the original and the new, one byte a letter

  static constexpr std::string_view kManifest = "mod.json";
  // Whether `path` holds a mod.json, in it or in its one folder.
  static bool isOne(const std::filesystem::path &path);

  // Reads everything but the disc changes. One that cannot be used has a problem() for the player.
  explicit PlayerMod(std::filesystem::path path);

  [[nodiscard]] const std::filesystem::path &path() const {
    return path_;
  }
  // Its folder's or .zip's name: what the player's list knows it by.
  [[nodiscard]] std::string id() const;
  // "Name 1.2".
  [[nodiscard]] std::string title() const;
  [[nodiscard]] const std::string &name() const {
    return name_;
  }
  [[nodiscard]] const std::string &about() const {
    return about_;
  }
  [[nodiscard]] const std::string &authors() const {
    return authors_;
  }
  [[nodiscard]] const std::string &credits() const {
    return credits_;
  }
  [[nodiscard]] const std::string &problem() const {
    return problem_;
  }
  // Why it cannot be used with the title `serial` or `slug` in a port of `version` ("v1.2.3..."); empty when it can.
  [[nodiscard]] std::string misfit(std::string_view serial, std::string_view slug, std::string_view version) const;

  // It changes files of the disc, which takes a start of the game.
  [[nodiscard]] bool changesDisc() const {
    return !edited_.empty() || !gameTexts_.empty();
  }
  // Its changes to the disc's files, its texts for the game found in them. Lines about texts that were left out go to
  // `notes`. Null with `problem` when a file of it is damaged.
  std::optional<std::vector<DiscEdits::Change>>
  discChanges(psx::cd::Disc &disc, std::vector<std::string> &notes, std::string &problem) const;

  [[nodiscard]] const Texts &portTexts() const {
    return portTexts_;
  }
  [[nodiscard]] const Letters &letters() const {
    return letters_;
  }
  [[nodiscard]] std::optional<double> value(std::string_view name) const;
  [[nodiscard]] bool hasVoices() const {
    return !voices_.empty();
  }
  // Its .wav for the clip `name`; null when it has none.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> voice(std::string_view name) const;
  // Whether it brings pictures (TexturePack).
  [[nodiscard]] bool pictures() const {
    return pictures_;
  }

private:
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> file(std::string_view name) const;
  bool readManifest();
  bool readTexts();
  bool readLetters();
  // `text` in the bytes the game's font draws it from; null when a letter of it has none.
  [[nodiscard]] std::optional<std::string> encoded(std::string_view text) const;
  void listFiles();

  std::filesystem::path path_;
  std::shared_ptr<const PackFiles> files_;
  std::string prefix_; // of its files' names in the pack
  std::string name_;
  std::string version_;
  std::string about_;
  std::string authors_;
  std::string credits_;
  std::string needs_;
  std::string problem_;
  std::vector<std::string> games_;
  std::map<std::string, double, std::less<>> values_;
  Texts portTexts_;
  std::map<std::string, Texts> gameTexts_; // by DiscEdits::key
  Letters letters_;
  std::vector<std::pair<std::string, std::size_t>> edited_; // DiscEdits::key and the file in files_
  std::map<std::string, std::size_t, std::less<>> voices_; // by the clip's name, the file in files_
  bool pictures_ = false;
};

} // namespace psx::mods
