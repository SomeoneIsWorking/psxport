#include "quick_save.h"

#include "core.h"
#include "fs_util.h"
#include "game.h"
#include "game_runtime.h"
#include "machine_state.h"
#include "watchdog.h"

#include <lucent/log.h>

#include <system_error>

namespace psx::state {
namespace {

bool cardFileOpen(const Memcard &card) {
  for (int fd = 0; fd < Memcard::kFdMax; ++fd) {
    if (const McFd *entry = card.descriptorAt(fd); entry != nullptr && entry->used != 0) {
      return true;
    }
  }
  return false;
}

} // namespace

QuickSave::Request QuickSave::requestFor(std::string_view action) {
  if (action == kQuickSaveAction) {
    return Request::Save;
  }
  if (action == kQuickLoadAction) {
    return Request::Load;
  }
  if (action == "quick_load_older") {
    return Request::LoadOlder;
  }
  return action == "quick_load_undo" ? Request::Undo : Request::None;
}

std::filesystem::path QuickSave::pathOf(Request request) const {
  const std::filesystem::path card = game_.memcard.path();
  const char *suffix = request == Request::Undo ? ".before-load.state" : ".quick.state";
  if (request == Request::LoadOlder) {
    suffix = ".quick.1.state";
  }
  return card.parent_path() / (card.stem().string() + suffix);
}

void QuickSave::request(Request request) {
  pending_ = request;
  waitedFields_ = 0;
  endedMovie_ = false;
}

bool QuickSave::saveReady(Core &core) const {
  return !game_.fmv.presenting() && game_.runtime.quickSaveReady(core);
}

bool QuickSave::leavingMovie(Core &core) {
  if (game_.fmv.presenting()) {
    game_.fmv.requestSkip();
    endedMovie_ = true;
    return true;
  }
  return endedMovie_ && !game_.runtime.quickLoadReady(core);
}

void QuickSave::readActions() {
  const bool saveDown = game_.pad.actionDown(kQuickSaveAction);
  const bool loadDown = game_.pad.actionDown(kQuickLoadAction);
  if (!game_.rml_overlay.holdsInput()) {
    if (saveDown && !saveWasDown_) {
      request(Request::Save);
    } else if (loadDown && !loadWasDown_) {
      request(Request::Load);
    }
  }
  saveWasDown_ = saveDown;
  loadWasDown_ = loadDown;
}

void QuickSave::atFieldBoundary(Core &core) {
  if (!game_.runtime.quickSaves()) {
    return;
  }
  readActions();
  if (pending_ == Request::None) {
    return;
  }
  // Neither side of a load may stand in the middle of a card write.
  if (cardFileOpen(game_.memcard) && ++waitedFields_ < kWaitFields) {
    return;
  }
  game_.memcard.init(); // the paths are the card's, known once it is opened
  // Nothing to load ends no movie.
  if (pending_ != Request::Save && Fs::exists(pathOf(pending_).string()) && leavingMovie(core) &&
      ++waitedFields_ < kWaitFields) {
    return;
  }
  const Request request = pending_;
  pending_ = Request::None;
  const bool saves = request == Request::Save;
  if (cardFileOpen(game_.memcard) || !(saves ? saveReady(core) : game_.runtime.quickLoadReady(core))) {
    game_.rml_overlay.showNotice(saves ? "Can't quick save here" : "Can't quick load here");
    return;
  }
  if (saves) {
    save(core);
  } else {
    load(core, request);
  }
}

void QuickSave::save(Core &core) {
  game_.memcard.init(); // the paths are the card's, known once it is opened
  const std::filesystem::path newest = pathOf(Request::Load);
  const std::filesystem::path fresh = newest.string() + ".new";
  std::string error;
  std::error_code moved;
  if (saveToFile(core, fresh.string(), error)) {
    const psx::platform::DiskWait wait;
    std::filesystem::rename(newest, pathOf(Request::LoadOlder), moved); // there is none before the first
    std::filesystem::rename(fresh, newest, moved);
    error = moved ? moved.message() : std::string();
  }
  if (!error.empty()) {
    lucent::error("state", "the quick save was not written: {}", error);
    game_.rml_overlay.showNotice("The quick save could not be written");
    return;
  }
  game_.rml_overlay.showNotice("Quick saved");
}

void QuickSave::load(Core &core, Request request) {
  game_.memcard.init();
  std::string error;
  const auto wanted = Fs::readFile(pathOf(request).string(), error);
  if (!wanted) {
    game_.rml_overlay.showNotice(request == Request::Load        ? "There is no quick save yet"
                                 : request == Request::LoadOlder ? "There is no older quick save"
                                                                 : "There is no quick load to undo");
    return;
  }
  const bool resumes = saveReady(core);
  MachineState state(game_);
  if (!state.fitsMods(*wanted, error)) {
    lucent::warn("state", "quick load refused: {}", error);
    game_.rml_overlay.showNotice(error);
    return;
  }
  const auto before = state.capture(error);
  if (!before) {
    lucent::error("state", "quick load: the moment before it could not be kept: {}", error);
    game_.rml_overlay.showNotice("Can't quick load here");
    return;
  }
  if (!state.restore(*wanted, error, MachineState::Card::Keep)) {
    lucent::error("state", "quick load refused: {}", error);
    std::string back;
    if (!state.restore(*before, back, MachineState::Card::Keep)) {
      lucent::error("state", "quick load: going back failed too: {}", back);
    }
    game_.rml_overlay.showNotice("This quick save can't be loaded in this version");
    return;
  }
  lucent::info("state", "quick load of {}", pathOf(request).string());
  keepUndo(resumes ? std::span<const std::uint8_t>(*before) : std::span<const std::uint8_t>());
  game_.rml_overlay.showNotice("Quick loaded");
}

void QuickSave::keepUndo(std::span<const std::uint8_t> before) {
  const std::filesystem::path path = pathOf(Request::Undo);
  std::string error;
  if (before.empty()) {
    std::error_code gone;
    std::filesystem::remove(path, gone);
  } else if (!Fs::writeFile(path.string(), before.data(), before.size(), error)) {
    lucent::warn("state", "the moment before the quick load was not kept: {}", error);
  }
}

} // namespace psx::state
