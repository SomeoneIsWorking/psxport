#include "escape_key.h"

#include "game.h"
#include "game_runtime.h"
#include "host_input.h"

#include <lucent/log.h>

namespace psx::input {

std::uint16_t EscapeKey::apply(Game &game, const HostInput &host, std::uint16_t mask) {
  Core &core = game.core;
  auto down = static_cast<std::uint16_t>(~mask);
  if (game.fmv.presenting() || core.runtime.skippable(core)) {
    return static_cast<std::uint16_t>(~skip(game, host, down));
  }
  if (skipping_) {
    skipping_ = false;
    pressTurns_ = 0;
    game.rml_overlay.hideSkipPrompt();
  }

  if ((down & kButtonCross) != 0 && core.runtime.waitsForStart(core)) {
    down |= kButtonStart;
  }
  if (asked_) {
    asked_ = false;
    const EscapeStep step = core.runtime.escapeStep(core);
    if (step.kind == EscapeStep::Kind::PortMenu) {
      game.rml_overlay.openByPlayer();
    } else {
      button_ = step.button;
      pressTurns_ = kPressTurns;
      pauseTurns_ = step.kind == EscapeStep::Kind::Pause ? kPauseTurns : 0;
    }
  }
  if (pressTurns_ > 0) {
    --pressTurns_;
    down |= button_;
  }
  if (pauseTurns_ > 0) {
    --pauseTurns_;
    if (core.runtime.escapeStep(core).kind != EscapeStep::Kind::Pause) {
      pauseTurns_ = 0;
    } else if (pauseTurns_ == 0) {
      lucent::info("input", "the game does not pause here; Esc opens the port's menu");
      game.rml_overlay.openByPlayer();
    }
  }
  return static_cast<std::uint16_t>(~down);
}

std::uint16_t EscapeKey::skip(Game &game, const HostInput &host, std::uint16_t down) {
  constexpr std::uint32_t kSkipButtons = kButtonStart | kButtonCross | kButtonCircle;
  const bool held = host.skipKeyDown() || (down & kSkipButtons) != 0;
  if (!skipping_) {
    skipping_ = true;
    released_ = false;
    asked_ = false;
    pressTurns_ = 0;
    pauseTurns_ = 0;
    promptEnds_ = game.timing.displayField() + kPromptFields;
    game.rml_overlay.showSkipPrompt();
  } else if (game.timing.displayField() >= promptEnds_) {
    game.rml_overlay.hideSkipPrompt();
  }
  released_ = released_ || !held;
  if (asked_) {
    asked_ = false;
    pressTurns_ = kPressTurns;
  }
  if ((released_ && held) || pressTurns_ > 0) {
    down |= game.core.runtime.skipButton(game.core);
  }
  if (pressTurns_ > 0) {
    --pressTurns_;
  }
  return down;
}

} // namespace psx::input
