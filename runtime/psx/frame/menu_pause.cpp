#include "menu_pause.h"

#include "config.h"
#include "game.h"

namespace psx::frame {

bool MenuPause::holds(const Game &game) {
  if (!game.rml_overlay.openedByPlayer()) {
    open_ = false;
    return false;
  }
  const std::uint32_t settings = psx::config::settings_generation();
  if (!open_ || settings != settings_) {
    steps_ = kStepsToShow;
  }
  open_ = true;
  settings_ = settings;
  if (steps_ > 0) {
    --steps_;
    return false;
  }
  if (game.bugReport.pending()) {
    return false; // a report is taken from the next frame shown
  }
  return true;
}

} // namespace psx::frame
