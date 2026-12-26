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
  // A request waits this many fields for the game to finish with its card file, a load also for a movie to end.
  static constexpr int kWaitFields = 180;

  [[nodiscard]] std::filesystem::path pathOf(Request request) const;
  void readActions();
  // Whether a state saved now resumes; not while the host's movie player runs, which is in no state.
  [[nodiscard]] bool saveReady(Core &core) const;
  // A load ends the host's movie first, by the way out a skip takes. True while the game is still leaving it.
  [[nodiscard]] bool leavingMovie(Core &core);
  void save(Core &core);
  void load(Core &core, Request request);
  // The moment before a load, or empty when a state of it would not resume: then there is nothing to undo.
  void keepUndo(std::span<const std::uint8_t> before);

  Game &game_;
  Request pending_ = Request::None;
  int waitedFields_ = 0;
  bool endedMovie_ = false;
  bool saveWasDown_ = false;
  bool loadWasDown_ = false;
};

} // namespace psx::state
