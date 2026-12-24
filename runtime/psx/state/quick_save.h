// quick_save.h - class psx::state::QuickSave: the player's quick save and quick load (plan 0288).
//
// A quick save is a whole machine state beside the card image: the newest and the one before it. It is apart from the
// game's own saves: loading one leaves the memory card as it is. The moment before a load is kept, and Undo goes back
// to it. Requests come from the key map's actions or the menu and are served at the next field boundary.
#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

class Core;
class Game;

namespace psx::state {

inline constexpr const char *kQuickSaveAction = "quick_save";
inline constexpr const char *kQuickLoadAction = "quick_load";

class QuickSave {
public:
  enum class Request { None, Save, Load, LoadOlder, Undo };

  explicit QuickSave(Game &game) : game_(game) {}

  // The menu row's request for `action`, None when the row is not one of these.
  static Request requestFor(std::string_view action);
  void request(Request request);
  void atFieldBoundary(Core &core);

private:
  // A save waits this many fields for the game to finish with its card file.
  static constexpr int kCardWaitFields = 180;

  [[nodiscard]] std::filesystem::path pathOf(Request request) const;
  void readActions();
  void save(Core &core);
  void load(Core &core, Request request);
  // The moment before a load, or empty when a state of it would not resume: then there is nothing to undo.
  void keepUndo(std::span<const std::uint8_t> before);

  Game &game_;
  Request pending_ = Request::None;
  int waitedFields_ = 0;
  bool saveWasDown_ = false;
  bool loadWasDown_ = false;
};

} // namespace psx::state
